#pragma once
#include "poll_backoff.h"
static OrbisPthread kbm_thread;
static int kbm_stop=0,kbm_done=0;
// Notificacoes periodicas de diagnostico (ProCon 0.3 MOUSE packets=...). Troque para false para desligar.
static const bool kDiag=false;
// Teclado: true = le o teclado SO por GET_REPORT, na mesma thread que abriu o dispositivo (sem leitura por interrupcao).
// Motivo: a consulta feita por OUTRA thread falha com 0x80240004 (testado no The Forest e no Black Ops 2).
// Se o teclado parar de funcionar com true, volte para false (modo antigo, leitura por interrupcao).
static const bool kKbPollOnly=false;
// Thread separada de consulta do teclado (GET_REPORT falhou com 0x80240004 no teclado em todos os testes).
static const bool kKbThreadPoll=false;
// Tenta desanexar o driver do sistema da interface do teclado/mouse antes de reivindica-la (se o PS4 oferecer essa funcao).
static const bool kTryDetach=true;
// Teclado que so fala Report Protocol (subclasse HID 0, sem interface boot): le o descritor e decodifica por ele,
// igual ao mouse nao-boot. So e usado quando nenhum teclado boot e encontrado. false = desliga este caminho.
static const bool kKbReportProtocol=true;
static const int kMousePollMs=30;
static const int kKeyboardPollMs=100;

// --- Estado compartilhado do mouse ---
// A leitura USB do mouse pode ficar bloqueada enquanto o mouse esta parado (ele so envia pacote quando muda algo).
// Por isso quem publica o estado para o jogo e uma thread separada (mouse_ticker), que roda sempre,
// e a thread de leitura so atualiza este estado.
static int mouse_lock=0,mouse_online=0;
static MouseWindow shared_motion={};
static inline void mouse_enter() {while(__atomic_exchange_n(&mouse_lock,1,__ATOMIC_ACQUIRE))sceKernelUsleep(50);}
static inline void mouse_leave() {__atomic_store_n(&mouse_lock,0,__ATOMIC_RELEASE);}
static void mouse_reset(bool online) {
    mouse_enter();shared_motion={};mouse_leave();
    __atomic_store_n(&mouse_online,online?1:0,__ATOMIC_RELEASE);
}

// --- Estado compartilhado do teclado ---
// Igual ao mouse: a leitura USB pode ficar parada ou perder pacotes, entao o estado das teclas fica aqui
// e quem publica para o jogo e sempre o mouse_ticker (a cada ~2 ms).
static int kb_lock=0,kb_online=0;
static BootKeyboard shared_keys={};
static inline void kb_enter() {while(__atomic_exchange_n(&kb_lock,1,__ATOMIC_ACQUIRE))sceKernelUsleep(50);}
static inline void kb_leave() {__atomic_store_n(&kb_lock,0,__ATOMIC_RELEASE);}
static void kb_reset(bool online) {
    kb_enter();shared_keys={};kb_leave();
    __atomic_store_n(&kb_online,online?1:0,__ATOMIC_RELEASE);
}
static void debug_kbd(const char *src,const uint8_t *p,int n) {
    Text t={};t.add("ProCon KBD ");t.add(src);t.add(" n=");t.number((uint32_t)(n<0?0:n));t.add("\nraw:");
    for(int i=0;i<n && i<10;++i){t.add(" ");t.number(p[i]);}
    diag(t.data);
}

// Debug: mostra na tela pacotes do mouse quando os botoes mudam (ou pacotes invalidos). So com kDiag=true.
static void debug_packet(bool valid,unsigned buttons,const uint8_t *p,int n,bool polled) {
    Text t={};t.add("ProCon MOUSE ");t.add(polled?"GET ":"INT ");
    if(valid){t.add("btn=");t.number(buttons);} else t.add("BAD");
    t.add(" n=");t.number((uint32_t)(n<0?0:n));t.add("\nraw:");
    for(int i=0;i<n && i<10;++i){t.add(" ");t.number(p[i]);}
    diag(t.data);
}
static void debug_open(unsigned in_size,unsigned rep,bool described,int want) {
    Text t={};t.add("ProCon MOUSE open\nin_size=");t.number(in_size);t.add(" rep=");t.number(rep);
    t.add(" desc=");t.number(described?1u:0u);t.add(" want=");t.number((uint32_t)want);
    diag(t.data);
}
struct BootDevice {Device device;uint8_t protocol;bool claimed,switched,described;HidLayout mouse_layout;bool kbd_described;KbdLayout kbd_layout;};
// A consulta GET_REPORT deste mouse devolve so o corpo (8 bytes), sem o byte de ID (rep=9).
// Acrescenta o ID de volta para o decodificador aceitar o pacote.
static int fix_report(uint8_t *p,int got,int want,const HidLayout &l) {
    if(l.ids && got>0 && got==want-1 && want<=64) {
        for(int i=got;i>0;--i) p[i]=p[i-1];
        p[0]=(uint8_t)l.id;
        return want;
    }
    return got;
}
// CORRECAO (mouse): antes existia aqui uma thread propria (mouse_button_poller) que fazia GET_REPORT no MESMO
// handle/interface que a thread boot_reader usava para a leitura por interrupcao e para o seu proprio GET_REPORT.
// Transferencias simultaneas de duas threads no mesmo dispositivo falhavam (0x80240004) e o mouse nao funcionava.
// Agora TODA a E/S USB do mouse acontece na thread boot_reader (uma so), e a consulta usa PollBackoff (poll_backoff.h).
// --- Thread que consulta o estado do teclado (GET_REPORT) ---
// O canal de controle nao depende dos pacotes de interrupcao, que podem ser perdidos ou lidos por outro (sistema/jogo).
// So aplica o estado quando ele MUDA em relacao a consulta anterior; se o teclado responder sempre igual, nao atrapalha.
static volatile int kb_poll_run=0;
static OrbisPthread kb_poll_thread;
static BootDevice kb_dev={};
static uint32_t kb_poll_ok=0,kb_poll_bad=0,kb_poll_changes=0;
static void *keyboard_poller(void*) {
    unsigned fails=0,logged=0;uint8_t last[8]={};
    while(__atomic_load_n(&kb_poll_run,__ATOMIC_ACQUIRE)) {
        uint8_t p[64]={};
        int got=p_sceUsbdControlTransfer(kb_dev.device.handle,0xa1,1,0x0100,kb_dev.device.iface,p,8,20);
        if(got==8) {
            __atomic_add_fetch(&kb_poll_ok,1,__ATOMIC_RELAXED);fails=0;
            bool changed=false;
            for(int i=0;i<8;++i)if(p[i]!=last[i])changed=true;
            if(changed) {
                for(int i=0;i<8;++i)last[i]=p[i];
                __atomic_add_fetch(&kb_poll_changes,1,__ATOMIC_RELAXED);
                BootKeyboard k={};
                if(decode_keyboard(p,8,k)){kb_enter();shared_keys=k;kb_leave();}
                if(kDiag && logged<20){++logged;debug_kbd("GET",p,8);}
            }
        } else {
            __atomic_add_fetch(&kb_poll_bad,1,__ATOMIC_RELAXED);
            if(++fails==5 && kDiag){Text t={};t.add("ProCon KBD poll fails\nerr=");t.hex((uint32_t)got);diag(t.data);}
        }
        sceKernelUsleep(8000);
    }
    return 0;
}
static void kb_poll_stop() {
    if(!__atomic_load_n(&kb_poll_run,__ATOMIC_ACQUIRE))return;
    __atomic_store_n(&kb_poll_run,0,__ATOMIC_RELEASE);
    sceKernelUsleep(60000);
}
// which: 0 = teclado, 1 = mouse (cada um para a sua propria thread de consulta)
static void close_boot(BootDevice &b,unsigned which) {
    if(!which)kb_poll_stop();
    if(b.device.handle) {
        if(b.switched)p_sceUsbdControlTransfer(b.device.handle,0x21,0x0b,b.protocol,b.device.iface,0,0,500);
        if(b.claimed)p_sceUsbdReleaseInterface(b.device.handle,b.device.iface);
        p_sceUsbdClose(b.device.handle);
    }
    b={};
}
// Mostra se o sistema tem um driver ativo na interface e, se kTryDetach, tenta desanexa-lo. Uma vez por tipo (teclado/mouse).
static void kdrv_probe(BootDevice &b,unsigned which) {
    static unsigned done=0;
    if(done&(1u<<which))return;
    done|=1u<<which;
    int active=-999,det=-999;
    if(p_kdrv_active)active=p_kdrv_active(b.device.handle,b.device.iface);
    if(kTryDetach && p_kdrv_detach && active>0)det=p_kdrv_detach(b.device.handle,b.device.iface); // teclado e mouse: desanexa o driver do sistema (antes so o teclado)
    if(kDiag) {
        Text t={};t.add("ProCon ");t.add(which?"MOUSE":"KBD");t.add(" kdrv\nfn=");
        t.number((p_kdrv_active?1u:0u)+(p_kdrv_detach?2u:0u));
        t.add(" active=");t.hex((uint32_t)active);t.add(" detach=");t.hex((uint32_t)det);
        diag(t.data);
    }
}
// Diagnostico: mostra (ate 10) interfaces HID do barramento USB: VID/PID, interface, subclasse, protocolo e endpoint.
static void list_hid_once() {
    static int done=0;
    if(!kDiag || __atomic_exchange_n(&done,1,__ATOMIC_ACQ_REL))return;
    libusb_device **list=0;int count=p_sceUsbdGetDeviceList(&list);
    if(count<0)return;
    unsigned shown=0;
    for(int i=0;i<count && shown<10;++i) {
        libusb_device_descriptor desc={};
        if(p_sceUsbdGetDeviceDescriptor(list[i],&desc)<0)continue;
        libusb_config_descriptor *cfg=0;
        if(p_sceUsbdGetActiveConfigDescriptor(list[i],&cfg)<0 || !cfg)continue;
        for(int j=0;j<cfg->bNumInterfaces && shown<10;++j) {
            const libusb_interface &it=cfg->interface[j];
            for(int k=0;k<it.num_altsetting && shown<10;++k) {
                const libusb_interface_descriptor &a=it.altsetting[k];
                if(a.bAlternateSetting || a.bInterfaceClass!=3)continue;
                unsigned in=0;
                for(int e=0;e<a.bNumEndpoints;++e) {
                    const libusb_endpoint_descriptor &ep=a.endpoint[e];
                    if((ep.bmAttributes&3)==3 && (ep.bEndpointAddress&0x80)){in=ep.bEndpointAddress;break;}
                }
                Text t={};t.add("ProCon HID ");t.number(++shown);
                t.add("\nVID=");t.hex(desc.idVendor);t.add(" PID=");t.hex(desc.idProduct);
                t.add("\niface=");t.number(a.bInterfaceNumber);t.add(" sub=");t.number(a.bInterfaceSubClass);
                t.add(" proto=");t.number(a.bInterfaceProtocol);t.add(" ep=");t.number(in);
                diag(t.data);
            }
        }
        p_sceUsbdFreeConfigDescriptor(cfg);
    }
    if(list)p_sceUsbdFreeDeviceList(list);
}
static bool open_boot(BootDevice &b,Driver kind) {
    BootStats &stats=boot_stats[kind==BOOT_MOUSE?1:0];
    list_hid_once();
    // Teclado: primeiro tenta um dispositivo que NAO seja tambem um mouse; se nao achar, usa o primeiro teclado que existir.
    bool found=false;
    if(kind==BOOT_KEYBOARD)found=find_device(b.device,kind,true);
    if(!found)found=find_device(b.device,kind);
    // Teclado Report Protocol (subclasse 0, sem interface boot): so tenta se NENHUM teclado boot foi achado,
    // entao teclados que ja funcionam em Boot Protocol nunca sao afetados por este caminho.
    if(!found && kind==BOOT_KEYBOARD && kKbReportProtocol) {
        found=find_device(b.device,kind,true,true);
        if(!found)found=find_device(b.device,kind,false,true);
    }
    if(!found)return false;
    kdrv_probe(b,kind==BOOT_MOUSE?1u:0u);
    int r=p_sceUsbdClaimInterface(b.device.handle,b.device.iface);
    if(r){stats.stage=2;stats.error=r;error("Claim keyboard/mouse interface",r);close_boot(b,kind==BOOT_MOUSE?1u:0u);return false;}
    b.claimed=true;
    // Mouse HID "nao-boot" (subclasse 0) nao aceita GET/SET_PROTOCOL: ja esta em report protocol.
    if(b.device.nonboot){b.protocol=1;r=1;}
    else r=p_sceUsbdControlTransfer(b.device.handle,0xa1,3,0,b.device.iface,&b.protocol,1,500);
    if(r!=1 || b.protocol>1){stats.stage=3;stats.error=r;error("Read HID protocol",r);close_boot(b,kind==BOOT_MOUSE?1u:0u);return false;}
    if(kind==BOOT_MOUSE) {
        uint8_t descriptor[1024]={};
        int length=p_sceUsbdControlTransfer(b.device.handle,0x81,6,0x2200,b.device.iface,descriptor,sizeof(descriptor),500);
        b.described=length>0 && length<=1024 && parse_hid(descriptor,(size_t)length,b.mouse_layout,true);
        if(b.device.nonboot && !b.described){stats.stage=3;stats.error=-1005;error("Mouse report descriptor",-1005);close_boot(b,1u);return false;}
    }
    if(kind==BOOT_KEYBOARD && b.device.nonboot) {
        uint8_t descriptor[1024]={};
        int length=p_sceUsbdControlTransfer(b.device.handle,0x81,6,0x2200,b.device.iface,descriptor,sizeof(descriptor),500);
        b.kbd_described=length>0 && length<=1024 && parse_keyboard_hid(descriptor,(size_t)length,b.kbd_layout);
        if(!b.kbd_described){stats.stage=3;stats.error=-1006;error("Keyboard report descriptor",-1006);close_boot(b,0u);return false;}
    }
    if(!b.device.nonboot) {
        r=p_sceUsbdControlTransfer(b.device.handle,0x21,0x0b,(kind==BOOT_MOUSE && b.described)?1:0,b.device.iface,0,0,500);
        if(r){stats.stage=4;stats.error=r;error("Select HID boot protocol",r);close_boot(b,kind==BOOT_MOUSE?1u:0u);return false;}
        b.switched=true;
    }
    p_sceUsbdControlTransfer(b.device.handle,0x21,0x0a,4<<8,b.device.iface,0,0,100);
    stats.stage=5;stats.error=0;return true;
}
static int reader_done[3]={};
static OrbisPthread reader_threads[3];
static bool stop_input() {
    return __atomic_load_n(&kbm_stop,__ATOMIC_ACQUIRE) || __atomic_load_n(&disabled,__ATOMIC_ACQUIRE);
}
// Zera a saida: teclado publica neutro direto; mouse zera o estado compartilhado (o ticker publica).
static void reset_output(unsigned index,Snapshot &output) {
    (void)output;
    if(index)mouse_reset(false);
    else kb_reset(false);
}
static void *boot_reader(void *argument) {
    unsigned index=(unsigned)(uintptr_t)argument;
    Driver kind=index?BOOT_MOUSE:BOOT_KEYBOARD;
    BootDevice device={};BootKeyboard keys={};MouseWindow motion={};
    BootStats &stats=boot_stats[index];Snapshot &output=index?mouse_input:keyboard_input;
    uint64_t retry=0,last_valid=0,last_control=0,last_loop=0,max_gap=0;
    PollBackoff backoff={},kb_backoff={};
    int last_poll_btn=0;
    KbSync kb_sync={};
    uint64_t next_status=sceKernelGetProcessTime()+(index?25000000:15000000);
    unsigned summaries=0,dbg=0,rep=0,kdbg=0,kpoll_fail=0;bool kb_poll_mode=kKbPollOnly;uint8_t last_buttons=0xff,last_raw[8]={};int want=0;
    while(!stop_input()) {
        uint64_t now=sceKernelGetProcessTime();
        if(!device.device.handle && now>=retry) {
            keys={};motion={};reset_output(index,output);
            bool opened=open_boot(device,kind);
            if(opened && !index) {
                kb_dev=device;kb_poll_mode=kKbPollOnly && !device.kbd_described;kpoll_fail=0;
                kb_backoff={};
                kb_sync={};
                __atomic_store_n(&kb_online,1,__ATOMIC_RELEASE);
                if(!kKbPollOnly && kKbThreadPoll && !device.kbd_described) {
                    __atomic_store_n(&kb_poll_run,1,__ATOMIC_RELEASE);
                    scePthreadCreate(&kb_poll_thread,0,keyboard_poller,0,"procon-kbd-poll");
                }
                if(kDiag){Text t={};t.add("ProCon KBD open\nin_size=");t.number((unsigned)device.device.in_size);diag(t.data);}
            }
            if(opened && index) {
                __atomic_store_n(&mouse_online,1,__ATOMIC_RELEASE);
                // Tamanho exato do relatorio do mouse: pede so isso ao USB, para o PS4 nao esperar encher o buffer.
                backoff={};last_poll_btn=0;
                rep=device.described?(device.mouse_layout.ids?1u:0u)+((unsigned)device.mouse_layout.bits+7u)/8u:0u;
                want=(int)device.device.in_size;
                if(rep>0 && (int)rep<want)want=(int)rep;
                if(kDiag)debug_open((unsigned)device.device.in_size,rep,device.described,want);
            }
            retry=sceKernelGetProcessTime()+2000000;
            last_valid=last_control=now;
        }
        bool kb_polling=(!index && kb_poll_mode);
        if(device.device.handle && kb_polling) {
            uint8_t packet[64]={};
            int got=p_sceUsbdControlTransfer(device.device.handle,0xa1,1,0x0100,device.device.iface,packet,8,20);
            now=sceKernelGetProcessTime();
            if(got==8) {
                kpoll_fail=0;
                if(decode_keyboard(packet,8,keys)) {
                    kb_enter();shared_keys=keys;kb_leave();
                    ++stats.valid;++stats.control;last_valid=now;
                    Mapped input=map_keyboard(keys);if(input.buttons || input.lx!=128 || input.ly!=128)++stats.actions;
                    if(kDiag && kdbg<20) {
                        bool diff=false;for(int i=0;i<8;++i)if(packet[i]!=last_raw[i])diff=true;
                        if(diff){++kdbg;for(int i=0;i<8;++i)last_raw[i]=packet[i];debug_kbd("GET",packet,8);}
                    }
                } else {++stats.invalid;keys={};kb_enter();shared_keys={};kb_leave();}
            } else {
                ++kpoll_fail;
                if(kpoll_fail==5 && kDiag){Text t={};t.add("ProCon KBD getrep fails\nerr=");t.hex((uint32_t)got);diag(t.data);}
                if(kpoll_fail>=25) {
                    kb_poll_mode=false;
                    if(kDiag){Text t={};t.add("ProCon KBD: back to interrupt mode");diag(t.data);}
                }
            }
            sceKernelUsleep(7000);
        }
        if(device.device.handle && !kb_polling) {
            uint8_t packet[64]={};int n=0;bool polled=false;
            int result=p_sceUsbdInterruptTransfer(device.device.handle,device.device.in,packet,(index&&want>0)?want:(int)device.device.in_size,&n,index?kMousePollMs:kKeyboardPollMs);
            now=sceKernelGetProcessTime();
            if(usb_timeout(result) && n==0) {
                ++stats.timeouts;
                // Teclado: o Interrupt IN e a fonte do estado (bordas apertou/soltou; o estado persiste ate o proximo
                // pacote). GET_REPORT so VERIFICA enquanto ha tecla apertada e so corrige depois de provar que e confiavel
                // (ver kb_sync_poll). Nunca passa pelo bloco comum de decodificacao abaixo (antes sobrescrevia o estado).
                if(!index && !device.kbd_described && now-last_valid>=150000 && backoff_due(kb_backoff,now)) {
                    BootKeyboard current={};
                    kb_enter();current=shared_keys;kb_leave();
                    if(!keyboard_empty(current)) {
                        int got=p_sceUsbdControlTransfer(
                            device.device.handle,0xa1,1,0x0100,
                            device.device.iface,packet,8,20
                        );
                        now=sceKernelGetProcessTime();
                        BootKeyboard fresh={};
                        if(got==8 && decode_keyboard(packet,8,fresh)) {
                            ++stats.control;
                            backoff_ok(kb_backoff,now);
                            bool differs=!keyboard_same(current,fresh);
                            if(kb_sync_poll(kb_sync,current,fresh)) {
                                kb_enter();shared_keys=fresh;kb_leave();
                                keys=fresh;
                            }
                            if(kDiag && differs && kdbg<20){++kdbg;debug_kbd(kb_sync.trusted?"GET":"GETX",packet,8);}
                        } else {
                            backoff_fail(kb_backoff,now);
                        }
                    }
                }
                // Mouse: pacotes que so mudam o botao podem nao chegar pela interrupcao com o mouse parado.
                // Pergunta o estado atual do mouse (GET_REPORT) a cada ~8 ms enquanto estiver parado.
                if(index && rep>0 && backoff_due(backoff,now)) {
                    int got=p_sceUsbdControlTransfer(device.device.handle,0xa1,1,0x0100|(device.mouse_layout.ids?(int)device.mouse_layout.id:0),device.device.iface,packet,(int)rep,20);
                    now=sceKernelGetProcessTime();
                    if(got>0){got=fix_report(packet,got,(int)rep,device.mouse_layout);n=got;result=0;polled=true;++stats.control;backoff_ok(backoff,now);}
                    else {backoff_fail(backoff,now);if(backoff.fails==0 && kDiag){Text t={};t.add("ProCon MOUSE GET_REPORT fails\nerr=");t.hex((uint32_t)got);diag(t.data);}}
                }
            }
            if(!result || (usb_timeout(result) && n>0)) {
                bool valid=false;
                if(n>=0 && n<=64) {
                    if(index) {
                        size_t step=(rep>0 && (size_t)n>rep)?(size_t)rep:(size_t)n;
                        for(size_t off=0;off<(size_t)n;off+=step) {
                            size_t len=(off+step<=(size_t)n)?step:(size_t)n-off;
                            BootMouse input={};
                            bool one=decode_mouse_compatible(device.mouse_layout,device.described,packet+off,len,input);
                            if(one && polled){input.x=0;input.y=0;}
                            if(one){mouse_enter();
                                // GET_REPORT pode devolver botoes velhos/zerados e soltar um botao que continua apertado.
                                // So aceita os botoes da consulta quando eles MUDAM em relacao a consulta anterior; senao mantem o da interrupcao.
                                if(polled){if((int)input.buttons==last_poll_btn)input.buttons=shared_motion.buttons;else last_poll_btn=(int)input.buttons;}
                                add_mouse(shared_motion,input);mouse_leave();valid=true;if(input.buttons || input.x || input.y)++stats.actions;}
                            if(kDiag && dbg<40 && (!one || input.buttons!=last_buttons)) {++dbg;if(one)last_buttons=input.buttons;debug_packet(one,input.buttons,packet+off,(int)len,polled);}
                        }
                    } else {
                        valid=device.kbd_described
                            ?decode_keyboard_report(device.kbd_layout,packet,(size_t)n,keys)
                            :decode_keyboard(packet,(size_t)n,keys);
                        if(valid){
                            kb_enter();shared_keys=keys;kb_leave();
                            kb_sync_edge(kb_sync);
                            Mapped input=map_keyboard(keys);if(input.buttons || input.lx!=128 || input.ly!=128)++stats.actions;
                            if(kDiag && kdbg<20) {
                                bool diff=false;for(int i=0;i<8 && i<n;++i)if(packet[i]!=last_raw[i])diff=true;
                                if(diff){++kdbg;for(int i=0;i<8;++i)last_raw[i]=(i<n)?packet[i]:0;debug_kbd("INT",packet,n);}
                            }
                        }
                    }
                }
                if(valid){++stats.valid;last_valid=now;notify_status(true);}
                else {
                    ++stats.invalid;
                }
            } else if(!usb_timeout(result)) {
                stats.stage=6;stats.error=result;
                error(index?"Mouse read":"Keyboard read",result);
                keys={};motion={};reset_output(index,output);close_boot(device,index);
            }
        }
        now=sceKernelGetProcessTime();
        if(device.device.handle) {
            if(index)__atomic_store_n(&mouse_online,1,__ATOMIC_RELEASE);
            else __atomic_store_n(&kb_online,1,__ATOMIC_RELEASE);
            if(last_loop && now-last_loop>max_gap)max_gap=now-last_loop;
            last_loop=now;
        } else {last_loop=0;reset_output(index,output);}
        if(kDiag && summaries<4 && now>=next_status) {
            Text t={};t.add("ProCon 0.3 ");t.add(index?"MOUSE":"KEYBOARD");
            t.add("\npackets=");t.number(stats.valid);t.add(" active=");t.number(stats.actions);
            t.add("\ngap_ms=");t.number((uint32_t)(max_gap/1000));t.add(" bad=");t.number(stats.invalid);
            t.add("\nerror=");t.hex((uint32_t)stats.error);t.add(" stage=");t.number((uint32_t)stats.stage);t.add(" cand=");t.number(stats.candidates);t.add(" timeouts=");t.number(stats.timeouts);diag(t.data);
            ++summaries;next_status=now+20000000;
        }
        sceKernelUsleep(device.device.handle?1000:10000);
    }
    reset_output(index,output);close_boot(device,index);
    __atomic_store_n(&reader_done[index],1,__ATOMIC_RELEASE);return 0;
}
// Unico escritor do snapshot do mouse. Roda sempre (a cada ~2 ms), mesmo com a leitura USB parada esperando pacote,
// entao o botao segurado continua valido e o analogico volta ao centro quando o mouse para.
static void *mouse_ticker(void*) {
    uint64_t next_kb=sceKernelGetProcessTime()+10000000;unsigned kbh=0;
    while(!stop_input()) {
        uint64_t now=sceKernelGetProcessTime();
        if(kDiag && kbh<3 && now>=next_kb && __atomic_load_n(&kb_poll_run,__ATOMIC_ACQUIRE)) {
            Text t={};t.add("ProCon KBD poll\nok=");t.number(__atomic_load_n(&kb_poll_ok,__ATOMIC_RELAXED));
            t.add(" fail=");t.number(__atomic_load_n(&kb_poll_bad,__ATOMIC_RELAXED));
            t.add(" chg=");t.number(__atomic_load_n(&kb_poll_changes,__ATOMIC_RELAXED));
            diag(t.data);++kbh;next_kb=now+7000000;
        }
        if(__atomic_load_n(&kb_online,__ATOMIC_ACQUIRE)) {
            kb_enter();Mapped km=map_keyboard(shared_keys);kb_leave();
            publish(keyboard_input,km,now);
        } else publish(keyboard_input,neutral_pad(),0);
        if(__atomic_load_n(&mouse_online,__ATOMIC_ACQUIRE)) {
            mouse_enter();Mapped m=sample_mouse(shared_motion,now);mouse_leave();
            publish(mouse_input,m,now);
        } else publish(mouse_input,neutral_pad(),0);
        sceKernelUsleep(2000);
    }
    publish(mouse_input,neutral_pad(),0);publish(keyboard_input,neutral_pad(),0);
    __atomic_store_n(&reader_done[2],1,__ATOMIC_RELEASE);return 0;
}
static void *keyboard_mouse_worker(void*) {
    notify("ProCon 0.3: Independent keyboard and mouse readers.");
    for(unsigned i=0;i<2;++i) {
        int result=scePthreadCreate(&reader_threads[i],0,boot_reader,(void*)(uintptr_t)i,i?"procon-mouse":"procon-keyboard");
        if(result){error("Start input reader",result);__atomic_store_n(&reader_done[i],1,__ATOMIC_RELEASE);}
    }
    int tick=scePthreadCreate(&reader_threads[2],0,mouse_ticker,0,"procon-mouse-tick");
    if(tick){error("Start mouse ticker",tick);__atomic_store_n(&reader_done[2],1,__ATOMIC_RELEASE);}
    while(!__atomic_load_n(&reader_done[0],__ATOMIC_ACQUIRE) || !__atomic_load_n(&reader_done[1],__ATOMIC_ACQUIRE) || !__atomic_load_n(&reader_done[2],__ATOMIC_ACQUIRE))sceKernelUsleep(10000);
    __atomic_store_n(&kbm_done,1,__ATOMIC_RELEASE);return 0;
}
