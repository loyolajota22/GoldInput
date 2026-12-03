/* Gold Input converter (GoldHEN BIN payload, PS4 13.52): a USB keyboard and mouse plugged into the
 * PS4 become a DualShock 4 for the whole system, PS button included.
 *
 *   - USB: libSceUsbd (libusb 1.0) takes each boot keyboard / boot mouse interface from the system
 *     (DetachKernelDriver + ClaimInterface) and reads it on its own thread. Sony devices (054c) are
 *     never touched. Mice are read in report protocol through their HID report descriptor (16-bit
 *     X/Y); keyboards are switched to the boot protocol (8-byte reports). v00.05: a rescan thread
 *     takes keyboards and mice plugged in (or back in) later, and cleans up the ones unplugged.
 *   - Pad: scePadVirtualDeviceAddDevice (type 0) + sceMbusBindDeviceWithUserId (signed-in user),
 *     fed with scePadVirtualDeviceInsertData every 4 ms. Games read it while it's the user's only
 *     controller, so real controllers are turned off (sceHidControlDisconnectDevice) at start and
 *     on Alt+Delete: pad-type ids that answer a battery query, which virtual pads don't.
 *   - Settings and bindings: /data/goldinput/config.ini, re-read every second (see DEFAULTS below).
 *   - Hotkeys: Ctrl+Alt+End stops (gives the devices back, removes the pad); Alt+PageUp /
 *     Alt+PageDown change dpi by 50 (saved); Alt+Delete turns real controllers off.
 *   - The app (v00.06): /data/goldinput/status every second (version, time, pad, devices, ...; removed
 *     on stop); /data/goldinput/command polled 4 times a second: stop, turnoff, capture (the next new
 *     key or mouse button goes to /data/goldinput/captured by name instead of the pad, 20 s at most).
 *
 * Log: /data/goldinput/goldinput.log (start-up, devices, errors). /data/goldinput/debug.on adds stats every 30 s.
 * Note: the SDK links payloads at 0 and a raw BIN gets no relocations, so there are no pointer
 * tables in initialized data here (names are fixed-size char arrays).
 */
#include "ps4.h"

#define GI_VERSION "00.10"

#define TICK_US 4000      /* pad data 250 times a second */
#define NO_DEVICE_STOP_S 120 /* no keyboard and no mouse for this long: stop */
#define CONFIG_PATH "/data/goldinput/config.ini"



#define USBD_TIMEOUT 0x80240007 /* libusb's -7 in sce numbering: an empty read */

typedef struct {
  int32_t slot;
  uint8_t type;
  uint8_t reserved[15];
} VPadParam;

typedef struct {
  uint32_t buttons;       /* 0x00 */
  uint8_t lx, ly, rx, ry; /* 0x04 */
  uint8_t l2, r2;         /* 0x08 */
  uint8_t pad0[2];
  float orientation[4]; /* 0x0c */
  float accel[3];       /* 0x1c */
  float gyro[3];        /* 0x28 */
  uint8_t touch_num;    /* 0x34 */
  uint8_t touch_res[3];
  uint32_t touch_res1;
  struct {
    uint16_t x, y;
    uint8_t id;
    uint8_t res[3];
  } touch[2];
  uint8_t connected; /* 0x4c */
  uint8_t pad1[3];
  uint64_t timestamp;
  uint8_t rest[0x28];
} VPadData;

/* ---- system calls, resolved at start ---- */
static int (*p_padInit)(void);
static int (*p_vdAdd)(const VPadParam *param, int32_t *handle);
static int (*p_vdInsert)(int32_t handle, const VPadData *data);
static int (*p_vdDelete)(int32_t handle);
static int (*p_mbusInit)(void);
static int (*p_mbusBind)(uint64_t device, int32_t user);
static int (*p_usLoginList)(int32_t list[4]);
static int (*p_usbInit)(void);
static ssize_t (*p_getList)(libusb_device ***list);
static void (*p_freeList)(libusb_device **list, int unref);
static int (*p_devDesc)(libusb_device *dev, libusb_device_descriptor *d);
static int (*p_activeCfg)(libusb_device *dev, struct libusb_config_descriptor **cfg);
static void (*p_freeCfg)(struct libusb_config_descriptor *cfg);
static uint8_t (*p_bus)(libusb_device *dev);
static uint8_t (*p_addr)(libusb_device *dev);
static int (*p_open)(libusb_device *dev, libusb_device_handle **h);
static void (*p_close)(libusb_device_handle *h);
static int (*p_kdDetach)(libusb_device_handle *h, int iface);
static int (*p_kdAttach)(libusb_device_handle *h, int iface);
static int (*p_claim)(libusb_device_handle *h, int iface);
static int (*p_release)(libusb_device_handle *h, int iface);
static int (*p_control)(libusb_device_handle *h, uint8_t type, uint8_t req, uint16_t val, uint16_t idx,
                        unsigned char *data, uint16_t len, unsigned int timeout);
static int (*p_interrupt)(libusb_device_handle *h, unsigned char ep, unsigned char *data, int len,
                          int *got, unsigned int timeout);
/* libSceHidControl (13.52, /dev/hid ioctls): info 0x80104801 -> 0x40 bytes, battery 0x8010480c
 * -> 8 bytes, name 0x8010484b -> 0x202 bytes, disconnect 0x80044807 */
static int (*p_hidInit)(void);
static int (*p_hidInfo)(int device, void *out);
static int (*p_hidBattery)(int device, void *out);
static int (*p_hidName)(int device, char *out);
static int (*p_hidDisconnect)(int device);

/* ---- log ---- */
static int g_log = -1;
static int g_debug = 0;

#define LOG(...)                                                    \
  do {                                                              \
    char _b[384];                                                   \
    int _n = snprintf_s(_b, sizeof(_b), __VA_ARGS__);               \
    if (_n > 0) {                                                   \
      if (_n > (int)sizeof(_b) - 1) _n = (int)sizeof(_b) - 1;       \
      syscall(601, 7, _b, 0);                                       \
      if (g_log >= 0) write(g_log, _b, _n);                         \
    }                                                               \
  } while (0)

static int same_name(const char *a, const char *b) {
  while (*a && *a == *b) a++, b++;
  return *a == *b;
}

static int find_loaded(const char *name) {
  int ids[256];
  int count = 0;
  if (getLoadedModules(ids, 256, &count) != 0) return -1;
  for (int i = 0; i < count && i < 256; i++) {
    struct moduleInfo mi;
    uint8_t *p = (uint8_t *)&mi;
    for (unsigned j = 0; j < sizeof(mi); j++) p[j] = 0;
    if (getModuleInfo(ids[i], &mi) != 0) continue;
    mi.name[31] = 0;
    if (same_name(mi.name, name)) return ids[i];
  }
  return -1;
}

/* a bare name isn't found from GoldHEN's payload host (ScePartyDaemon): use the full path */
static int load_module(const char *name) {
  int mod = find_loaded(name);
  if (mod >= 0) return mod;
  char path[96];
  snprintf_s(path, sizeof(path), "/system/common/lib/%s", name);
  mod = sceKernelLoadStartModule(path, 0, NULL, 0, NULL, NULL);
  if (mod < 0) LOG("load %s -> 0x%x\n", path, mod);
  return mod;
}

static uint64_t now_us(void) { return sceKernelGetProcessTime(); }

static float fsqrt(float v) {
  float r;
  __asm__("sqrtss %1, %0" : "=x"(r) : "x"(v));
  return r;
}

static void zero(void *p, unsigned n) {
  uint8_t *b = (uint8_t *)p;
  for (unsigned i = 0; i < n; i++) b[i] = 0;
}

/* ---- the settings format (shared with the app) ---- */
#define GI_SNPRINTF snprintf_s
#define GI_SETTINGS_LOG LOG
#include "goldinput_settings.h"

static Settings g_set;

static void log_settings(const char *what) {
  LOG("%s: %d cm per turn at %d DPI, vertical %d%%, carry %d ms, smoothing %d ms, dead zone %d%%%s, "
      "top speed %d deg/s, wheel %d ms, turn off %d, rescan %d s\n",
      what, g_set.v[S_CM360], g_set.v[S_MOUSEDPI], g_set.v[S_VERTICAL], g_set.v[S_CARRY], g_set.v[S_SMOOTH],
      g_set.v[S_DEADZONE], g_set.v[S_SQUARE] ? " (square)" : "", (int)gi_top_rate(&g_set), g_set.v[S_WHEEL],
      g_set.v[S_TURNOFF], g_set.v[S_RESCAN]);
}

/* ---- the settings file ---- */
static char *g_cfgBuf;       /* mmap'd 16 KB: [0, 8K) the file, [8K, 16K) scratch */
static uint64_t g_cfgHash = 0;

static void write_settings(const Settings *s) {
  char *text = g_cfgBuf + 8192;
  int n = format_settings(s, text, 8192);
  if (n <= 0) return;
  int fd = open(CONFIG_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return;
  write(fd, text, n);
  close(fd);
  g_cfgHash = text_hash(text); /* our own write isn't a change to reload */
}

/* re-reads the file: 1 when it changed and was applied */
static int reload_settings(int first) {
  int fd = open(CONFIG_PATH, O_RDONLY, 0);
  if (fd < 0) {
    if (first) {
      default_settings(&g_set);
      write_settings(&g_set);
      LOG("config: none, wrote the defaults\n");
    }
    return 0;
  }
  int n = (int)read(fd, g_cfgBuf, 8191);
  close(fd);
  if (n < 0) n = 0;
  g_cfgBuf[n] = 0;
  uint64_t h = text_hash(g_cfgBuf);
  if (!first && h == g_cfgHash) return 0;
  g_cfgHash = h;
  Settings s;
  default_settings(&s);
  uint64_t seen = parse_settings(g_cfgBuf, &s, 1);
  uint64_t all = GI_ALL_SEEN;
  g_set = s;
  if ((seen & all) != all) { /* an older file: add what's missing, keep what's there */
    write_settings(&g_set);
    LOG("config: added the missing settings\n");
  }
  return 1;
}

/* ---- HID report descriptor: where a mouse puts X, Y, wheel and buttons ---- */
typedef struct {
  int ok, id, off, size, sgn;
} Field;

typedef struct {
  int uses_ids;
  Field x, y, wheel, btn[8];
} MouseFmt;

static int parse_mouse(const uint8_t *d, int n, MouseFmt *m) {
  zero(m, sizeof(*m));
  uint32_t page = 0, usages[16], umin = 0, umax = 0;
  int nus = 0, range = 0, rsize = 0, rcount = 0, rid = 0;
  int32_t lmin = 0;
  int offs[16];
  for (int i = 0; i < 16; i++) offs[i] = 0;
  int i = 0;
  while (i < n) {
    uint8_t p = d[i++];
    if (p == 0xfe) { /* long item */
      if (i >= n) break;
      i += 2 + d[i];
      continue;
    }
    int sz = p & 3;
    if (sz == 3) sz = 4;
    if (i + sz > n) break;
    uint32_t v = 0;
    for (int k = 0; k < sz; k++) v |= (uint32_t)d[i + k] << (8 * k);
    int32_t sv = sz == 1 ? (int8_t)v : sz == 2 ? (int16_t)v : (int32_t)v;
    i += sz;
    int type = (p >> 2) & 3, tag = p >> 4;
    if (type == 1) { /* global */
      if (tag == 0) page = v;
      else if (tag == 1) lmin = sv;
      else if (tag == 7) rsize = (int)v;
      else if (tag == 8) {
        rid = (int)v;
        m->uses_ids = 1;
      } else if (tag == 9) rcount = (int)v;
    } else if (type == 2) { /* local */
      uint32_t u = sz == 4 ? v : (page << 16) | v;
      if (tag == 0 && nus < 16) usages[nus++] = u;
      else if (tag == 1) {
        umin = u;
        range = 1;
      } else if (tag == 2) {
        umax = u;
        range = 1;
      }
    } else if (type == 0) { /* main */
      if (tag == 8) { /* input */
        int *off = &offs[rid & 15];
        for (int k = 0; k < rcount; k++) {
          uint32_t u = 0;
          if (!(v & 1)) { /* not a constant (padding) */
            if (nus) u = usages[k < nus ? k : nus - 1];
            else if (range && umin + (uint32_t)k <= umax) u = umin + (uint32_t)k;
          }
          Field f = {1, rid, *off, rsize, lmin < 0};
          if (u == 0x00010030 && !m->x.ok) m->x = f;
          else if (u == 0x00010031 && !m->y.ok) m->y = f;
          else if (u == 0x00010038 && !m->wheel.ok) m->wheel = f;
          else if ((u >> 16) == 9 && (u & 0xffff) >= 1 && (u & 0xffff) <= 8 && !m->btn[(u & 0xffff) - 1].ok)
            m->btn[(u & 0xffff) - 1] = f;
          *off += rsize;
        }
      }
      nus = 0;
      range = 0;
      umin = umax = 0;
    }
  }
  return m->x.ok && m->y.ok && m->x.id == m->y.id && m->x.size <= 32 && m->y.size <= 32;
}

static int32_t get_field(const uint8_t *data, int len, const Field *f) {
  if (!f->ok || f->size <= 0 || f->size > 32) return 0;
  uint32_t v = 0;
  for (int k = 0; k < f->size; k++) {
    int b = f->off + k;
    if ((b >> 3) >= len) break;
    if (data[b >> 3] & (1 << (b & 7))) v |= 1u << k;
  }
  if (f->sgn && f->size < 32 && (v & (1u << (f->size - 1)))) v |= ~0u << f->size;
  return (int32_t)v;
}

/* ---- USB devices: slots shared by the rescan thread (writes), readers and the output loop ---- */
#define MAX_DEV 8
enum { KIND_KEYBOARD = 1, KIND_MOUSE = 2 };
enum { SLOT_FREE = 0, SLOT_RUNNING = 1, SLOT_DEAD = 2 };

typedef struct {
  volatile int state;
  libusb_device_handle *h;
  uint8_t bus, addr;
  int iface, kind, boot, detached, claimed, started;
  uint8_t ep;
  uint16_t mps, vid, pid;
  MouseFmt fmt;
  ScePthread th;
  volatile uint64_t keys;    /* keyboard: the last boot report */
  volatile uint32_t buttons; /* mouse */
  volatile uint32_t reports, errors;
  volatile int quit; /* its reader stops: the interface goes back to the system */
} Dev;

static Dev g_dev[MAX_DEV];
static volatile int g_stop = 0;
static volatile int g_mouseGiven = 0; /* the mouse is left to a game that reads it itself */
static char g_mouseGame[16];          /* which one ("" for mouse_to_game=1) */
static volatile int32_t g_mdx = 0, g_mdy = 0, g_wheel = 0;
static uint32_t g_failed[16]; /* bus<<16|addr<<8|iface that couldn't be claimed: not retried */
static int g_nfailed = 0;

static void *usb_thread(void *arg) {
  Dev *dv = (Dev *)arg;
  uint8_t buf[64];
  int fails = 0;
  while (!g_stop && !dv->quit) {
    int got = 0;
    int r = p_interrupt(dv->h, dv->ep, buf, dv->mps, &got, 50);
    if (r == 0 && got > 0) {
      fails = 0;
      dv->reports++;
      if (dv->kind == KIND_KEYBOARD) {
        if (got >= 8) {
          uint64_t k = 0;
          for (int i = 0; i < 8; i++) k |= (uint64_t)buf[i] << (8 * i);
          dv->keys = k;
        }
      } else if (dv->boot) {
        if (got >= 3) {
          dv->buttons = buf[0];
          __sync_fetch_and_add(&g_mdx, (int8_t)buf[1]);
          __sync_fetch_and_add(&g_mdy, (int8_t)buf[2]);
          if (got >= 4) __sync_fetch_and_add(&g_wheel, (int8_t)buf[3]);
        }
      } else {
        const uint8_t *data = buf;
        int len = got;
        if (dv->fmt.uses_ids) {
          if (buf[0] != (uint8_t)dv->fmt.x.id) continue; /* another report (e.g. extra keys) */
          data++;
          len--;
        }
        uint32_t b = 0;
        for (int i = 0; i < 8; i++)
          if (dv->fmt.btn[i].ok && dv->fmt.btn[i].id == dv->fmt.x.id && get_field(data, len, &dv->fmt.btn[i]))
            b |= 1u << i;
        dv->buttons = b;
        __sync_fetch_and_add(&g_mdx, get_field(data, len, &dv->fmt.x));
        __sync_fetch_and_add(&g_mdy, get_field(data, len, &dv->fmt.y));
        if (dv->fmt.wheel.ok && dv->fmt.wheel.id == dv->fmt.x.id)
          __sync_fetch_and_add(&g_wheel, get_field(data, len, &dv->fmt.wheel));
      }
    } else if (r != 0 && (uint32_t)r != USBD_TIMEOUT && r != LIBUSB_ERROR_TIMEOUT) {
      dv->errors++;
      if (dv->errors <= 3) LOG("%04x:%04x iface %d: read -> 0x%x\n", dv->vid, dv->pid, dv->iface, r);
      if (++fails >= 50) { /* unplugged */
        LOG("%04x:%04x iface %d: gone\n", dv->vid, dv->pid, dv->iface);
        break;
      }
      sceKernelUsleep(20000);
    }
  }
  dv->buttons = 0;
  dv->keys = 0;
  __sync_synchronize();
  dv->state = SLOT_DEAD;
  return NULL;
}

/* is this handle used by another live slot? */
static int handle_shared(const Dev *me) {
  for (int i = 0; i < MAX_DEV; i++)
    if (&g_dev[i] != me && g_dev[i].state != SLOT_FREE && g_dev[i].h == me->h) return 1;
  return 0;
}

/* give one slot's interface back to the system and free it (its reader has stopped) */
static void free_slot(Dev *dv) {
  if (dv->started) scePthreadJoin(dv->th, NULL);
  if (dv->claimed) p_release(dv->h, dv->iface);
  if (dv->detached) p_kdAttach(dv->h, dv->iface);
  if (!handle_shared(dv)) p_close(dv->h);
  __sync_synchronize();
  dv->state = SLOT_FREE;
}

/* take every boot keyboard / boot mouse interface not taken yet; returns how many it took */
static int scan_devices(int quiet) {
  for (int i = 0; i < MAX_DEV; i++) /* clean up what was unplugged */
    if (g_dev[i].state == SLOT_DEAD) free_slot(&g_dev[i]);
  libusb_device **list = NULL;
  ssize_t n = p_getList(&list);
  if (n <= 0 || !list) return 0;
  /* forget failed interfaces whose device is gone (a replug gets a new address) */
  for (int f = 0; f < g_nfailed;) {
    int present = 0;
    for (ssize_t i = 0; i < n && !present; i++)
      present = ((uint32_t)p_bus(list[i]) << 16 | (uint32_t)p_addr(list[i]) << 8) == (g_failed[f] & ~0xffu);
    if (!present) g_failed[f] = g_failed[--g_nfailed];
    else f++;
  }
  int took = 0;
  for (ssize_t i = 0; i < n; i++) {
    libusb_device *dev = list[i];
    libusb_device_descriptor dd;
    zero(&dd, sizeof(dd));
    if (p_devDesc(dev, &dd) != 0 || dd.idVendor == 0x054c) continue; /* never a DualShock 4 */
    uint8_t bus = p_bus(dev), addr = p_addr(dev);
    struct libusb_config_descriptor *cfg = NULL;
    if (p_activeCfg(dev, &cfg) != 0 || !cfg) continue;
    for (int k = 0; k < cfg->bNumInterfaces; k++) {
      const struct libusb_interface *itf = &cfg->interface[k];
      if (itf->num_altsetting < 1) continue;
      const struct libusb_interface_descriptor *id = &itf->altsetting[0];
      if (id->bInterfaceClass != LIBUSB_CLASS_HID || id->bInterfaceSubClass != 1) continue;
      int kind = id->bInterfaceProtocol == 1 ? KIND_KEYBOARD : id->bInterfaceProtocol == 2 ? KIND_MOUSE : 0;
      if (!kind) continue;
      if (kind == KIND_MOUSE && g_mouseGiven) continue; /* a game reads it itself */
      uint8_t ep = 0;
      uint16_t mps = 0;
      for (int e = 0; e < id->bNumEndpoints; e++) {
        const struct libusb_endpoint_descriptor *ed = &id->endpoint[e];
        if ((ed->bEndpointAddress & 0x80) && (ed->bmAttributes & 3) == 3) {
          ep = ed->bEndpointAddress;
          mps = ed->wMaxPacketSize;
          break;
        }
      }
      if (!ep) continue;
      uint32_t key = (uint32_t)bus << 16 | (uint32_t)addr << 8 | id->bInterfaceNumber;
      int known = 0, slot = -1;
      libusb_device_handle *h = NULL;
      for (int s = 0; s < MAX_DEV; s++) {
        Dev *o = &g_dev[s];
        if (o->state == SLOT_FREE) {
          if (slot < 0) slot = s;
          continue;
        }
        if (o->bus == bus && o->addr == addr) {
          h = o->h; /* another interface of this device: share its handle */
          if (o->iface == id->bInterfaceNumber) known = 1;
        }
      }
      for (int f = 0; f < g_nfailed && !known; f++) known = g_failed[f] == key;
      if (known || slot < 0) continue;
      int opened = 0;
      if (!h) {
        int ro = p_open(dev, &h);
        if (ro != 0) {
          LOG("%04x:%04x: open -> 0x%x\n", dd.idVendor, dd.idProduct, ro);
          if (g_nfailed < 16) g_failed[g_nfailed++] = key;
          continue;
        }
        opened = 1;
      }
      Dev *dv = &g_dev[slot];
      MouseFmt fmt;
      zero(&fmt, sizeof(fmt));
      int kd = p_kdDetach(h, id->bInterfaceNumber);
      int cl = p_claim(h, id->bInterfaceNumber);
      if (cl != 0) {
        LOG("%04x:%04x iface %d: claim -> 0x%x (detach 0x%x)\n", dd.idVendor, dd.idProduct, id->bInterfaceNumber,
            cl, kd);
        if (kd == 0) p_kdAttach(h, id->bInterfaceNumber);
        if (opened) p_close(h);
        if (g_nfailed < 16) g_failed[g_nfailed++] = key;
        continue;
      }
      int boot = 0;
      if (kind == KIND_KEYBOARD) {
        int rp = p_control(h, 0x21, 0x0b, 0, id->bInterfaceNumber, NULL, 0, 500); /* SET_PROTOCOL boot */
        boot = 1;
        LOG("keyboard %04x:%04x iface %d ep 0x%02x (boot protocol 0x%x)\n", dd.idVendor, dd.idProduct,
            id->bInterfaceNumber, ep, rp);
      } else {
        uint8_t rd[512];
        int rl = p_control(h, 0x81, 6, 0x2200, id->bInterfaceNumber, rd, sizeof(rd), 1000);
        if (rl > 0 && parse_mouse(rd, rl, &fmt)) {
          LOG("mouse %04x:%04x iface %d ep 0x%02x: report id %d, X %d bits at %d, Y %d bits at %d, wheel %s\n",
              dd.idVendor, dd.idProduct, id->bInterfaceNumber, ep, fmt.uses_ids ? fmt.x.id : -1, fmt.x.size,
              fmt.x.off, fmt.y.size, fmt.y.off, fmt.wheel.ok ? "yes" : "no");
        } else {
          int rp = p_control(h, 0x21, 0x0b, 0, id->bInterfaceNumber, NULL, 0, 500);
          boot = 1;
          LOG("mouse %04x:%04x iface %d ep 0x%02x: descriptor %d bytes not understood, boot protocol 0x%x\n",
              dd.idVendor, dd.idProduct, id->bInterfaceNumber, ep, rl, rp);
        }
      }
      zero(dv, sizeof(*dv));
      dv->h = h;
      dv->bus = bus;
      dv->addr = addr;
      dv->iface = id->bInterfaceNumber;
      dv->kind = kind;
      dv->boot = boot;
      dv->detached = kd == 0;
      dv->claimed = 1;
      dv->ep = ep;
      dv->mps = mps > 64 ? 64 : mps;
      dv->vid = dd.idVendor;
      dv->pid = dd.idProduct;
      dv->fmt = fmt;
      dv->quit = 0;
      __sync_synchronize();
      dv->state = SLOT_RUNNING; /* the output loop may read it from now on */
      char name[16];
      snprintf_s(name, sizeof(name), "gi-usb%d", slot);
      if (scePthreadCreate(&dv->th, NULL, usb_thread, dv, name) == 0) {
        dv->started = 1;
        took++;
        if (!quiet)
          printf_notification("Gold Input: %s connected (%04x:%04x).", kind == KIND_KEYBOARD ? "keyboard" : "mouse",
                              dd.idVendor, dd.idProduct);
      } else {
        dv->state = SLOT_DEAD;
        free_slot(dv);
      }
    }
    p_freeCfg(cfg);
  }
  p_freeList(list, 1);
  return took;
}

/* ---- games that read the mouse themselves (Terraria): which one runs ---- */
static int (*p_appInfo)(int pid, void *info);

/* writes the title of a running game listed in game_mouse to out; 0 when none */
static int listed_game_running(char *out) {
  out[0] = 0;
  if (!p_appInfo || !g_set.ngames) return 0;
  int mib[3] = {CTL_KERN, KERN_PROC, KERN_PROC_ALL};
  size_t len = 0;
  if (sysctl(mib, 3, NULL, &len, NULL, 0) == -1 || len == 0) return 0;
  len += 8192;
  char *dump = (char *)malloc(len);
  if (!dump) return 0;
  int found = 0;
  if (sysctl(mib, 3, dump, &len, NULL, 0) != -1) {
    int size = *(int *)dump;
    for (size_t off = 0; size > 0 && off + (size_t)size <= len && !found; off += (size_t)size) {
      struct kinfo_proc *kp = (struct kinfo_proc *)(dump + off);
      if (!same_name(kp->name, "eboot.bin")) continue;
      uint8_t info[0x100];
      zero(info, sizeof(info));
      if (p_appInfo(kp->pid, info) != 0) continue;
      /* the title ID: four capitals and five digits, wherever this firmware puts it */
      for (int i = 0; i + 9 <= (int)sizeof(info) && !found; i++) {
        int ok = 1;
        for (int k = 0; k < 9 && ok; k++)
          ok = k < 4 ? (info[i + k] >= 'A' && info[i + k] <= 'Z') : (info[i + k] >= '0' && info[i + k] <= '9');
        if (!ok) continue;
        char t[10];
        for (int k = 0; k < 9; k++) t[k] = (char)info[i + k];
        t[9] = 0;
        for (int g = 0; g < g_set.ngames; g++)
          if (same_name(t, g_set.games[g])) {
            for (int k = 0; k < 10; k++) out[k] = t[k];
            found = 1;
          }
        break; /* the first title-shaped run is the title */
      }
    }
  }
  free(dump);
  return found;
}

static const char *game_name(const char *title) {
  if (same_name(title, "CUSA00740") || same_name(title, "CUSA00737")) return "Terraria";
  return title;
}

/* gives the mice back to the system (their readers stop first) */
static void give_mice(void) {
  for (int i = 0; i < MAX_DEV; i++)
    if (g_dev[i].state != SLOT_FREE && g_dev[i].kind == KIND_MOUSE) g_dev[i].quit = 1;
  for (int i = 0; i < MAX_DEV; i++)
    if (g_dev[i].state != SLOT_FREE && g_dev[i].kind == KIND_MOUSE) free_slot(&g_dev[i]);
}

static void *rescan_thread(void *arg) {
  UNUSED(arg);
  uint64_t last = now_us(), lastGame = 0;
  while (!g_stop) {
    sceKernelUsleep(100000);
    if (now_us() - lastGame >= 2000000ull) { /* a game that reads the mouse itself: let it have it */
      lastGame = now_us();
      char title[16];
      int game = listed_game_running(title);
      int want = g_set.v[S_MOUSE2GAME] || game;
      if (want && !g_mouseGiven) {
        g_mouseGiven = 1;
        for (int k = 0; k < 16; k++) g_mouseGame[k] = game ? title[k] : 0;
        give_mice();
        LOG("mouse left to %s\n", game ? title : "the games (mouse_to_game=1)");
        if (game)
          printf_notification("Gold Input: %s reads the mouse itself, so the mouse is its own now. The keyboard stays a controller.",
                              game_name(title));
        else
          printf_notification("Gold Input: the mouse is left to the game (Alt+M takes it back).");
      } else if (!want && g_mouseGiven) {
        g_mouseGiven = 0;
        g_mouseGame[0] = 0;
        int n = scan_devices(1);
        LOG("mouse back to the converter (%d taken)\n", n);
        printf_notification("Gold Input: the mouse moves the right stick again.");
      }
    }
    int every = g_set.v[S_RESCAN];
    if (every <= 0 || now_us() - last < (uint64_t)every * 1000000ull) continue;
    last = now_us();
    scan_devices(0);
  }
  return NULL;
}

static int count_kind(int kind) {
  int n = 0;
  for (int i = 0; i < MAX_DEV; i++) n += g_dev[i].state == SLOT_RUNNING && g_dev[i].kind == kind;
  return n;
}

/* ---- real controllers: pad-type device ids (counter << 16 | 3 << 8 | slot) that answer a battery
 *      query; the virtual pads don't (klog: GetBatteryState 0x803b0003 for 0x?0301) ---- */
static int turn_off_controllers(uint32_t ours) {
  if (!p_hidInfo) return 0;
  int off = 0;
  for (uint32_t c = 1; c < 0x800; c++) {
    for (uint32_t s = 0; s < 8; s++) {
      uint32_t id = c << 16 | 0x300 | s;
      if (id == ours) continue;
      uint8_t info[0x40];
      if (p_hidInfo((int)id, info) != 0) continue;
      uint8_t bat[16];
      zero(bat, sizeof(bat));
      int rb = p_hidBattery((int)id, bat);
      char name[0x210];
      name[0] = 0;
      p_hidName((int)id, name);
      name[0x100] = 0;
      LOG("device 0x%x: battery 0x%x (%02x %02x), name \"%s\"\n", id, rb, bat[0], bat[1], name);
      if (rb != 0) continue; /* virtual or not a controller */
      int rd = p_hidDisconnect((int)id);
      LOG("  turned off -> 0x%x\n", rd);
      if (rd == 0) off++;
    }
  }
  return off;
}

/* ---- the controller ---- */
static void neutral(VPadData *d) {
  zero(d, sizeof(*d));
  d->lx = d->ly = d->rx = d->ry = 0x80;
  d->orientation[3] = 1.0f;
  d->accel[1] = 1.0f;
  d->connected = 1;
}

static uint8_t stick_byte(float v) { /* -1..1 -> 0..255 */
  int b = 128 + (int)(v * 127.5f);
  return (uint8_t)(b < 0 ? 0 : b > 255 ? 255 : b);
}

/* the turn test's step (0: not running) */
enum { TT_OFF, TT_READY, TT_DEADZONE, TT_SHAPE, TT_LEVEL, TT_TURNING, TT_TIMING };
static int g_tt = TT_OFF;


static void turn_test_start(void) {
  if (g_tt) return;
  g_tt = TT_READY;
  LOG("turn test: start\n");
  printf_notification("Gold Input turn test: in the game, look at something easy to spot, then press Space.\n"
                      "Esc stops it. Set the game's own stick sensitivity first.");
}

typedef struct {
  uint8_t bits[32];
  uint32_t mouse; /* mouse buttons */
  int wheelUp, wheelDown;
} Inputs;

static void read_inputs(Inputs *in) {
  zero(in, sizeof(*in));
  for (int i = 0; i < MAX_DEV; i++) {
    if (g_dev[i].state != SLOT_RUNNING) continue;
    if (g_dev[i].kind == KIND_MOUSE) {
      in->mouse |= g_dev[i].buttons;
      continue;
    }
    uint64_t r = g_dev[i].keys;
    uint8_t mods = (uint8_t)r;
    for (int b = 0; b < 8; b++)
      if (mods & (1 << b)) in->bits[(0xe0 + b) >> 3] |= 1 << ((0xe0 + b) & 7);
    for (int j = 2; j < 8; j++) {
      uint8_t u = (uint8_t)(r >> (8 * j));
      if (u >= 4) in->bits[u >> 3] |= 1 << (u & 7); /* 1-3 are error codes */
    }
  }
}

static int key_down(const Inputs *in, int u) { return (in->bits[u >> 3] >> (u & 7)) & 1; }

static int input_down(const Inputs *in, int code) {
  if (code <= 0) return 0;
  if (code < 0x100) return key_down(in, code);
  if (code <= 0x104) return (in->mouse >> (code - C_MOUSE1)) & 1;
  if (code >= C_MOUSE6 && code <= C_MOUSE6 + 2) return (in->mouse >> (5 + code - C_MOUSE6)) & 1;
  if (code == C_WHEELUP) return in->wheelUp;
  if (code == C_WHEELDOWN) return in->wheelDown;
  if (code == C_CTRL) return key_down(in, 0xe0) || key_down(in, 0xe4);
  if (code == C_SHIFT) return key_down(in, 0xe1) || key_down(in, 0xe5);
  if (code == C_ALT) return key_down(in, 0xe2) || key_down(in, 0xe6);
  if (code == C_GUI) return key_down(in, 0xe3) || key_down(in, 0xe7);
  return 0;
}

static int target_on(const Inputs *in, int t) {
  for (int i = 0; i < MAX_BIND && g_set.bind[t][i]; i++)
    if (input_down(in, g_set.bind[t][i])) return 1;
  return 0;
}

/* ---- the app's view (v00.06): status every second, a command file polled 4 times a second ---- */
#define STATUS_PATH "/data/goldinput/status"
#define COMMAND_PATH "/data/goldinput/command"
#define CAPTURED_PATH "/data/goldinput/captured"
#define CAPTURE_US 20000000ull /* a capture waits this long for a key */

static uint64_t wall_seconds(void) {
  SceKernelTimeval tv;
  zero(&tv, sizeof(tv));
  sceKernelGettimeofday(&tv);
  return (uint64_t)tv.tv_sec;
}

/* whole or not at all: the app may read it at any moment */
static void write_text_file(const char *path, const char *text, int n) {
  char tmp[64];
  snprintf_s(tmp, sizeof(tmp), "%s.tmp", path);
  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return;
  write(fd, text, n);
  close(fd);
  rename(tmp, path);
}

static void write_status(uint32_t pad, int32_t user, int turnedOff, int capturing) {
  char buf[1024];
  int n = snprintf_s(buf, sizeof(buf),
                     "version=%s\ntime=%lu\npad=0x%x\nuser=0x%08x\ncontrollers_off=%d\ncm_per_360=%d\ncapturing=%d\n"
                     "turn_test=%d\nmouse_given=%d\nmouse_game=%s\n",
                     GI_VERSION, (unsigned long)wall_seconds(), pad, (uint32_t)user, turnedOff, g_set.v[S_CM360],
                     capturing, g_tt, g_mouseGiven, g_mouseGame);
  for (int i = 0; i < MAX_DEV && n > 0 && n < (int)sizeof(buf) - 80; i++) {
    Dev *dv = &g_dev[i];
    if (dv->state == SLOT_FREE) continue;
    int m = snprintf_s(buf + n, sizeof(buf) - n, "device=%s %04x:%04x %d %s\n",
                       dv->kind == KIND_KEYBOARD ? "keyboard" : "mouse", dv->vid, dv->pid, dv->iface,
                       dv->state == SLOT_RUNNING ? "running" : "gone");
    if (m > 0) n += m;
  }
  if (n > 0) write_text_file(STATUS_PATH, buf, n);
}

/* the app's request, if any ("stop", "turnoff", "capture"); the file is removed */
static int read_command(char *out, int size) {
  int fd = open(COMMAND_PATH, O_RDONLY, 0);
  if (fd < 0) return 0;
  int n = (int)read(fd, out, size - 1);
  close(fd);
  unlink(COMMAND_PATH);
  if (n <= 0) return 0;
  out[n] = 0;
  for (int i = 0; i < n; i++)
    if (out[i] == '\n' || out[i] == '\r' || out[i] == ' ') {
      out[i] = 0;
      break;
    }
  return 1;
}

/* the first input down in `now` that wasn't in `before`; 0 when none */
static int first_new_input(const Inputs *now, const Inputs *before) {
  for (int u = 4; u <= 0xe7; u++)
    if (key_down(now, u) && !key_down(before, u)) return u;
  for (int b = 0; b < 8; b++)
    if (((now->mouse >> b) & 1) && !((before->mouse >> b) & 1)) return b < 5 ? C_MOUSE1 + b : C_MOUSE6 + b - 5;
  if (now->wheelUp && !before->wheelUp) return C_WHEELUP;
  if (now->wheelDown && !before->wheelDown) return C_WHEELDOWN;
  return 0;
}

/* ---- the tester stream: UDP to the app on this console ---- */
typedef struct {
  uint8_t len, family;
  uint16_t port;
  uint32_t addr;
  uint8_t zero[8];
} NetAddr;
static int (*p_netSocket)(const char *name, int family, int type, int proto);
static int (*p_netSendto)(int s, const void *msg, unsigned int len, int flags, const NetAddr *to, unsigned int tolen);
static int (*p_netClose)(int s);
static int g_tsock = -1;
static uint32_t g_tseq = 0;
static int32_t g_tmx = 0, g_tmy = 0; /* raw counts since the last packet */

static int tester_open(void) {
  if (g_tsock >= 0) return 1;
  if (!p_netSocket) {
    int net = load_module("libSceNet.sprx");
    if (net < 0) return 0;
    getFunctionAddressByName(net, "sceNetSocket", &p_netSocket);
    getFunctionAddressByName(net, "sceNetSendto", &p_netSendto);
    getFunctionAddressByName(net, "sceNetSocketClose", &p_netClose);
    if (!p_netSocket || !p_netSendto || !p_netClose) {
      LOG("tester: sceNet calls didn't resolve\n");
      p_netSocket = NULL;
      return 0;
    }
  }
  g_tsock = p_netSocket("gi-tester", 2 /* AF_INET */, 2 /* SOCK_DGRAM */, 0);
  LOG("tester: socket -> 0x%x\n", g_tsock);
  return g_tsock >= 0;
}

static void tester_send(const Inputs *in, const VPadData *d, int capturing, int touch) {
  GiTesterPacket p;
  zero(&p, sizeof(p));
  p.magic = GI_TESTER_MAGIC;
  p.seq = ++g_tseq;
  for (int i = 0; i < 32; i++) p.keys[i] = in->bits[i];
  p.mouse = in->mouse;
  p.wheelUp = (uint8_t)in->wheelUp;
  p.wheelDown = (uint8_t)in->wheelDown;
  p.capturing = (uint8_t)capturing;
  p.touch = (uint8_t)touch;
  p.buttons = d->buttons;
  p.lx = d->lx;
  p.ly = d->ly;
  p.rx = d->rx;
  p.ry = d->ry;
  p.l2 = d->l2;
  p.r2 = d->r2;
  p.mx = g_tmx;
  p.my = g_tmy;
  g_tmx = g_tmy = 0;
  NetAddr to;
  zero(&to, sizeof(to));
  to.len = sizeof(to);
  to.family = 2;
  to.port = (uint16_t)((GI_TESTER_PORT >> 8) | ((GI_TESTER_PORT & 0xff) << 8));
  to.addr = 0x0100007fu; /* 127.0.0.1 */
  int r = p_netSendto(g_tsock, &p, sizeof(p), 0, &to, sizeof(to));
  static int errors = 0;
  if (r < 0 && errors++ < 3) LOG("tester: send -> 0x%x\n", r);
}

int _main(struct thread *td) {
  UNUSED(td);
  int had = 0; /* devices were taken: say they're given back */
  initKernel();
  initLibc();
  initPthread();
  initSysUtil();

  mkdir("/data/goldinput", 0777);
  g_log = open("/data/goldinput/goldinput.log", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  g_debug = file_exists("/data/goldinput/debug.on");
  LOG("Gold Input %s: start\n", GI_VERSION);
  unlink(COMMAND_PATH); /* a request left from an earlier run isn't for this one */

  g_cfgBuf = mmap(NULL, 16384, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
  if (g_cfgBuf == (void *)-1 || !g_cfgBuf) {
    printf_notification("Gold Input: out of memory.");
    goto out_log;
  }
  reload_settings(1);
  log_settings("settings");

  getFunctionAddressByName(libKernelHandle, "sceKernelGetAppInfo", &p_appInfo);
  if (!p_appInfo) LOG("sceKernelGetAppInfo didn't resolve: game_mouse is off\n");
  int pad = load_module("libScePad.sprx");
  int mbus = load_module("libSceMbus.sprx");
  int us = load_module("libSceUserService.sprx");
  int usb = load_module("libSceUsbd.sprx");
  if (pad < 0 || mbus < 0 || us < 0 || usb < 0) {
    printf_notification("Gold Input: a system library didn't load.\nLog: /data/goldinput/goldinput.log");
    goto out_log;
  }
  getFunctionAddressByName(pad, "scePadInit", &p_padInit);
  getFunctionAddressByName(pad, "scePadVirtualDeviceAddDevice", &p_vdAdd);
  getFunctionAddressByName(pad, "scePadVirtualDeviceInsertData", &p_vdInsert);
  getFunctionAddressByName(pad, "scePadVirtualDeviceDeleteDevice", &p_vdDelete);
  getFunctionAddressByName(mbus, "sceMbusInit", &p_mbusInit);
  getFunctionAddressByName(mbus, "sceMbusBindDeviceWithUserId", &p_mbusBind);
  getFunctionAddressByName(us, "sceUserServiceGetLoginUserIdList", &p_usLoginList);
  getFunctionAddressByName(usb, "sceUsbdInit", &p_usbInit);
  getFunctionAddressByName(usb, "sceUsbdGetDeviceList", &p_getList);
  getFunctionAddressByName(usb, "sceUsbdFreeDeviceList", &p_freeList);
  getFunctionAddressByName(usb, "sceUsbdGetDeviceDescriptor", &p_devDesc);
  getFunctionAddressByName(usb, "sceUsbdGetActiveConfigDescriptor", &p_activeCfg);
  getFunctionAddressByName(usb, "sceUsbdFreeConfigDescriptor", &p_freeCfg);
  getFunctionAddressByName(usb, "sceUsbdGetBusNumber", &p_bus);
  getFunctionAddressByName(usb, "sceUsbdGetDeviceAddress", &p_addr);
  getFunctionAddressByName(usb, "sceUsbdOpen", &p_open);
  getFunctionAddressByName(usb, "sceUsbdClose", &p_close);
  getFunctionAddressByName(usb, "sceUsbdDetachKernelDriver", &p_kdDetach);
  getFunctionAddressByName(usb, "sceUsbdAttachKernelDriver", &p_kdAttach);
  getFunctionAddressByName(usb, "sceUsbdClaimInterface", &p_claim);
  getFunctionAddressByName(usb, "sceUsbdReleaseInterface", &p_release);
  getFunctionAddressByName(usb, "sceUsbdControlTransfer", &p_control);
  getFunctionAddressByName(usb, "sceUsbdInterruptTransfer", &p_interrupt);
  int hid = load_module("libSceHidControl.sprx");
  if (hid >= 0) {
    getFunctionAddressByName(hid, "sceHidControlInit", &p_hidInit);
    getFunctionAddressByName(hid, "sceHidControlGetDeviceInfo", &p_hidInfo);
    getFunctionAddressByName(hid, "sceHidControlGetBatteryState", &p_hidBattery);
    getFunctionAddressByName(hid, "sceHidControlGetDeviceName", &p_hidName);
    getFunctionAddressByName(hid, "sceHidControlDisconnectDevice", &p_hidDisconnect);
  }
  if (!p_hidInit || !p_hidInfo || !p_hidBattery || !p_hidName || !p_hidDisconnect) {
    /* optional: without it the controller has to be turned off by hand */
    LOG("libSceHidControl 0x%x: can't turn controllers off\n", hid);
    p_hidInfo = NULL;
  } else {
    /* its calls answer 0x803b1002 until it's initialized, so "already initialized" is fine too */
    LOG("sceHidControlInit -> 0x%x\n", p_hidInit());
  }
  if (!p_padInit || !p_vdAdd || !p_vdInsert || !p_vdDelete || !p_mbusInit || !p_mbusBind || !p_usLoginList ||
      !p_usbInit || !p_getList || !p_freeList || !p_devDesc || !p_activeCfg || !p_freeCfg || !p_bus || !p_addr ||
      !p_open || !p_close || !p_kdDetach || !p_kdAttach || !p_claim || !p_release || !p_control || !p_interrupt) {
    LOG("a system call didn't resolve\n");
    printf_notification("Gold Input: a system call is missing on this firmware.");
    goto out_log;
  }

  int32_t users[4] = {-1, -1, -1, -1};
  int r = p_usLoginList(users);
  int32_t user = users[0];
  LOG("login list -> 0x%x: user 0x%08x\n", r, user);
  if (r != 0 || user == -1) {
    printf_notification("Gold Input: nobody is signed in.");
    goto out_log;
  }

  r = p_usbInit();
  LOG("sceUsbdInit -> 0x%x\n", r);
  scan_devices(1);
  int nkb = count_kind(KIND_KEYBOARD), nmouse = count_kind(KIND_MOUSE);
  if (!nkb && !nmouse) {
    printf_notification("Gold Input: no USB keyboard or mouse it could take.\n(Already running?) Log: /data/goldinput/goldinput.log");
    goto out_devices;
  }

  /* the controller */
  p_padInit();
  VPadParam prm;
  zero(&prm, sizeof(prm));
  int32_t handle[2] = {-1, -1};
  r = p_vdAdd(&prm, handle); /* slot 0, type 0: a plain DualShock 4 */
  int32_t h = handle[0];
  LOG("virtual pad -> 0x%x, device 0x%x\n", r, h);
  if (r != 0) {
    printf_notification("Gold Input: the virtual controller failed (0x%08x).", r);
    goto out_devices;
  }
  VPadData d;
  neutral(&d);
  p_vdInsert(h, &d);
  sceKernelUsleep(300000);
  p_mbusInit();
  r = p_mbusBind((uint64_t)(uint32_t)h, user);
  LOG("assigned to 0x%08x -> 0x%x\n", user, r);

  int turnedOff = g_set.v[S_TURNOFF] ? turn_off_controllers((uint32_t)h) : 0;
  LOG("controllers turned off: %d\n", turnedOff);

  ScePthread rescanTh;
  int rescanStarted = scePthreadCreate(&rescanTh, NULL, rescan_thread, NULL, "gi-rescan") == 0;

  printf_notification("Gold Input %s on: %d keyboard, %d mouse, %d cm per turn. %d controller(s) turned off.\n"
                      "Alt+T: turn test. Ctrl+Alt+End stops it.",
                      GI_VERSION, nkb, nmouse, g_set.v[S_CM360], turnedOff);
  write_status((uint32_t)h, user, turnedOff, 0);

  int hotkeys = 0, capturing = 0;
  GiStick stick; /* the right stick: degrees owed to the view */
  zero(&stick, sizeof(stick));
  uint64_t lastMove = 0, nextFrame = 0;
  int32_t frameX = 0, frameY = 0; /* mouse counts since the stick last changed */
  uint8_t heldRX = 0x80, heldRY = 0x80;
  int ttLevel = 0, ttDone = 0;
  float ttDz = 0, ttPush[4], ttRate[4];
  int ttSquare = 0;
  uint64_t ttStart = 0;
  uint64_t wheelUpUntil = 0, wheelDownUntil = 0, lastStats = now_us(), lastConfig = now_us();
  uint64_t lastDevice = now_us(), lastStatus = now_us(), lastCommand = 0, captureUntil = 0;
  uint64_t testerUntil = 0, lastTester = 0;
  Inputs prevIn;
  zero(&prevIn, sizeof(prevIn));
  for (;;) {
    uint64_t t = now_us();
    if (t - lastCommand >= 250000ull) { /* the app's requests */
      lastCommand = t;
      char cmd[32];
      if (read_command(cmd, sizeof(cmd))) {
        LOG("command from the app: %s\n", cmd);
        if (same_name(cmd, "stop")) break;
        if (same_name(cmd, "turnoff")) {
          int n = turn_off_controllers((uint32_t)h);
          turnedOff += n;
          printf_notification("Gold Input: %d controller(s) turned off.", n);
        }
        if (same_name(cmd, "capture")) {
          unlink(CAPTURED_PATH);
          capturing = 1;
          captureUntil = t + CAPTURE_US;
        }
        if (same_name(cmd, "turntest")) turn_test_start();
        if (same_name(cmd, "tester")) { /* the app's Tester is open: stream for 3 s more */
          if (!testerUntil) LOG("tester: on\n");
          testerUntil = tester_open() ? t + 3000000ull : 0;
        }
        lastStatus = 0; /* say so at once */
      }
    }
    if (t - lastStatus >= 1000000ull) {
      lastStatus = t;
      write_status((uint32_t)h, user, turnedOff, capturing);
    }
    if (t - lastConfig >= 1000000ull) { /* config.ini edited (e.g. over FTP): apply it now */
      lastConfig = t;
      if (reload_settings(0)) {
        log_settings("settings reloaded");
        printf_notification("Gold Input: settings reloaded, %d cm of mouse per full turn", g_set.v[S_CM360]);
      }
    }

    Inputs in;
    read_inputs(&in);
    int ctrl = input_down(&in, C_CTRL), alt = input_down(&in, C_ALT);
    if (ctrl && alt && key_down(&in, K_END)) {
      LOG("Ctrl+Alt+End: stopping\n");
      break;
    }
    if (count_kind(KIND_KEYBOARD) + count_kind(KIND_MOUSE)) lastDevice = t;
    else if (t - lastDevice >= NO_DEVICE_STOP_S * 1000000ull) {
      LOG("no keyboard or mouse for %d s: stopping\n", NO_DEVICE_STOP_S);
      break;
    }

    if (testerUntil && t >= testerUntil) {
      LOG("tester: off\n");
      testerUntil = 0;
    }
    int sendTester = testerUntil && t - lastTester >= 16000ull;
    if (sendTester) lastTester = t;

    int32_t wheel = __sync_lock_test_and_set(&g_wheel, 0);
    if (wheel > 0) wheelUpUntil = t + (uint64_t)g_set.v[S_WHEEL] * 1000;
    if (wheel < 0) wheelDownUntil = t + (uint64_t)g_set.v[S_WHEEL] * 1000;
    in.wheelUp = t < wheelUpUntil;
    in.wheelDown = t < wheelDownUntil;

    /* the app's Rebind: the next new key or mouse button is the answer, not a pad press */
    if (capturing) {
      int code = first_new_input(&in, &prevIn);
      if (code || t >= captureUntil) {
        char nm[24], line[40];
        if (code) code_name(code, nm);
        else snprintf_s(nm, sizeof(nm), "timeout");
        int n = snprintf_s(line, sizeof(line), "%s\n", nm);
        if (n > 0) write_text_file(CAPTURED_PATH, line, n);
        LOG("captured for the app: %s\n", nm);
        capturing = 0;
        lastStatus = 0;
      }
      prevIn = in;
      neutral(&d);
      g_tmx += __sync_lock_test_and_set(&g_mdx, 0);
      g_tmy += __sync_lock_test_and_set(&g_mdy, 0);
      zero(&stick, sizeof(stick));
      heldRX = heldRY = 0x80;
      p_vdInsert(h, &d);
      if (sendTester) tester_send(&in, &d, 1, 0);
      sceKernelUsleep(TICK_US);
      continue;
    }
    /* the turn test (Alt+T or the app): measures the game's stick so the mouse can turn the view the
     * same angle for the same movement. Space marks, Escape stops; nothing else reaches the game. */
    if (g_tt) {
      int space = key_down(&in, 0x2c) && !key_down(&prevIn, 0x2c);
      int esc = key_down(&in, 0x29) && !key_down(&prevIn, 0x29);
      float level = ttLevel == 0 ? 1.0f : ttLevel == 1 ? 0.65f : ttLevel == 2 ? 0.4f : 0;
      float push = 0, pushY = 0;
      if (esc) {
        LOG("turn test: stopped\n");
        printf_notification("Gold Input: turn test stopped, nothing changed.");
        g_tt = TT_OFF;
      } else if (g_tt == TT_READY) {
        if (space) {
          g_tt = TT_DEADZONE;
          ttStart = t;
          printf_notification("Turn test 1/6: the view will start turning by itself, very slowly at first.\n"
                              "Press Space the moment it moves.");
        }
      } else if (g_tt == TT_DEADZONE) {
        push = (float)(t - ttStart) * 0.00000005f; /* 0.5 % per 100 ms */
        if (space) {
          ttDz = push - 0.01f; /* about a reaction time's worth */
          if (ttDz < 0) ttDz = 0;
          LOG("turn test: moves from %d%%\n", (int)(ttDz * 100 + 0.5f));
          ttLevel = 0;
          ttSquare = 0;
          push = 0;
          if (ttDz >= 0.03f) { /* a dead zone: is it round or per axis? */
            g_tt = TT_SHAPE;
            ttStart = t;
            printf_notification("Turn test 2/6: the same again, pushing diagonally this time.\n"
                                "Press Space the moment the view moves.");
          } else {
            g_tt = TT_LEVEL;
            printf_notification("Turn test 3/6: full push. Space starts the turning; then press Space as you\n"
                                "pass your spot, and again when you pass it the next time round.");
          }
        } else if (push > 0.9f) {
          LOG("turn test: no movement up to 90%%\n");
          printf_notification("Gold Input: turn test stopped, the view never moved.");
          g_tt = TT_OFF;
          push = 0;
        }
      } else if (g_tt == TT_SHAPE) {
        /* diagonally from a little inside the dead zone: round moves near it, per axis near 1.4 times it */
        float mag = ttDz * 0.8f + (float)(t - ttStart) * 0.00000005f;
        if (space || mag > 0.98f || mag > ttDz * 1.9f) {
          float ratio = (mag - 0.01f) / ttDz;
          ttSquare = !space || ratio > 1.2f;
          LOG("turn test: diagonally from %d%% (%d%% straight): %s dead zone\n", (int)(mag * 100 + 0.5f),
              (int)(ttDz * 100 + 0.5f), ttSquare ? "a per-axis" : "a round");
          g_tt = TT_LEVEL;
          printf_notification("Turn test 3/6: full push. Space starts the turning; then press Space as you\n"
                              "pass your spot, and again when you pass it the next time round.");
        } else {
          push = pushY = mag * 0.7071f;
        }
      } else if (g_tt == TT_LEVEL) {
        if (space) {
          g_tt = TT_TURNING;
          ttStart = t;
        }
      } else if (g_tt == TT_TURNING || g_tt == TT_TIMING) {
        push = ttLevel < 3 ? ttDz + level * (1 - ttDz) : ttDz + 0.02f; /* step 5: just past the dead zone */
        if (ttLevel == 3 && g_tt == TT_TURNING && t - ttStart > 30000000ull) {
          LOG("turn test: no movement just past the dead zone (no minimum speed)\n");
          ttDone = 1; /* the game starts from zero there: nothing to time */
          push = 0;
        } else if (space && g_tt == TT_TURNING) {
          g_tt = TT_TIMING;
          ttStart = t;
        } else if (space) {
          float secs = (float)(t - ttStart) / 1000000.0f;
          ttPush[ttLevel] = push;
          ttRate[ttLevel] = 360.0f / secs;
          LOG("turn test: push %d%%: a turn in %d ms\n", (int)(push * 100 + 0.5f), (int)(secs * 1000));
          push = 0;
          if (++ttLevel < 4) {
            g_tt = TT_LEVEL;
            if (ttLevel == 1)
              printf_notification("Turn test 4/6: the same at a medium push. Space starts it; Space as you pass\n"
                                  "your spot, and again the next time round.");
            else if (ttLevel == 2)
              printf_notification("Turn test 5/6: the same at a small push (slower). Space starts it; Space as\n"
                                  "you pass your spot, and again the next time round.");
            else
              printf_notification("Turn test 6/6: the smallest push. Space starts it. If the view doesn't move,\n"
                                  "just wait: this step ends by itself after 30 s.");
          } else {
            ttDone = 2; /* with the edge point */
          }
        } else if (t - ttStart > 120000000ull) {
          printf_notification("Gold Input: turn test stopped (2 minutes without a mark).");
          g_tt = TT_OFF;
          push = 0;
        }
      }
      if (ttDone) { /* smallest push first: the edge (when it moved), then 40, 65, 100 % of the range */
        int first = ttDone == 2 ? 3 : 2, rising = 1;
        for (int i = first; i > 0; i--) /* a bigger push must turn faster */
          if (ttRate[i - 1] <= ttRate[i] * 1.02f) rising = 0;
        if (!rising) {
          LOG("turn test: timings don't add up (a bigger push turned slower): nothing saved\n");
          printf_notification("Gold Input: the turn test's timings don't add up (a bigger push turned slower), so\n"
                              "nothing was saved. Run it again (Alt+T); a mark was probably early or late.");
        } else {
          int n = 0;
          for (int i = first; i >= 0; i--) {
            g_set.turnPct[n] = (uint16_t)(ttPush[i] * 100 + 0.5f);
            g_set.turnRate[n] = (uint16_t)(ttRate[i] + 0.5f);
            n++;
          }
          g_set.nturn = n;
          g_set.v[S_DEADZONE] = (int)(ttDz * 100 + 0.5f);
          g_set.v[S_SQUARE] = ttSquare;
          write_settings(&g_set);
          log_settings("turn test saved");
          printf_notification("Gold Input: turn test saved. Dead zone %d%% (%s), top speed %d degrees a second.",
                              g_set.v[S_DEADZONE], ttSquare ? "per axis" : "round", (int)gi_top_rate(&g_set));
        }
        ttDone = 0;
        g_tt = TT_OFF;
        push = 0;
      }
      neutral(&d);
      d.rx = stick_byte(push);
      d.ry = stick_byte(pushY);
      g_tmx += __sync_lock_test_and_set(&g_mdx, 0);
      g_tmy += __sync_lock_test_and_set(&g_mdy, 0);
      zero(&stick, sizeof(stick));
      frameX = frameY = 0;
      heldRX = heldRY = 0x80;
      p_vdInsert(h, &d);
      prevIn = in;
      sceKernelUsleep(TICK_US);
      continue;
    }
    prevIn = in;

    /* Alt+PageUp / Alt+PageDown: mouse speed; Alt+Delete: turn real controllers off now */
    int hk = alt ? (key_down(&in, K_PAGEUP) | key_down(&in, K_PAGEDOWN) << 1 | key_down(&in, K_DELETE) << 2 |
                    key_down(&in, 0x17 /* T */) << 3 | key_down(&in, 0x10 /* M */) << 4)
                 : 0;
    int pressed = hk & ~hotkeys;
    hotkeys = hk;
    if (pressed & 3) { /* PageUp: faster, less mouse per turn */
      int cm = g_set.v[S_CM360] + ((pressed & 1) ? -1 : 1);
      g_set.v[S_CM360] = cm < 1 ? 1 : cm > 300 ? 300 : cm;
      write_settings(&g_set);
      LOG("mouse: %d cm per full turn\n", g_set.v[S_CM360]);
      printf_notification("Gold Input: %d cm of mouse per full turn", g_set.v[S_CM360]);
    }
    if (pressed & 8) turn_test_start();
    if (pressed & 16) { /* the rescan thread hands the mouse over (or takes it back) within 2 s */
      g_set.v[S_MOUSE2GAME] = !g_set.v[S_MOUSE2GAME];
      write_settings(&g_set);
      LOG("Alt+M: mouse_to_game %d\n", g_set.v[S_MOUSE2GAME]);
    }
    if (pressed & 4) {
      int n = turn_off_controllers((uint32_t)h);
      LOG("Alt+Delete: %d controller(s) turned off\n", n);
      printf_notification("Gold Input: %d controller(s) turned off.", n);
    }

    neutral(&d);
    /* left stick */
    float lx = (float)(target_on(&in, T_SRIGHT) - target_on(&in, T_SLEFT));
    float ly = (float)(target_on(&in, T_SDOWN) - target_on(&in, T_SUP));
    if (lx != 0 && ly != 0) {
      lx *= 0.7071f;
      ly *= 0.7071f;
    }
    d.lx = stick_byte(lx);
    d.ly = stick_byte(ly);

    /* right stick, PC style: see gi_stick_frame. It changes once per game frame (game_fps): a shorter
     * step could fall between two of the game's reads and be lost, while the converter counts it as done. */
    int32_t rawx = __sync_lock_test_and_set(&g_mdx, 0), rawy = __sync_lock_test_and_set(&g_mdy, 0);
    g_tmx += rawx;
    g_tmy += rawy;
    frameX += rawx;
    frameY += rawy;
    if (rawx || rawy) lastMove = t;
    if (t >= nextFrame) {
      const uint64_t frame = 1000000ull / (uint64_t)g_set.v[S_FPS];
      nextFrame = t - nextFrame < frame ? nextFrame + frame : t + frame;
      gi_stick_frame(&g_set, &stick, (float)frameX, (float)frameY, (float)frame / 1000000.0f,
                      t - lastMove > 100000ull, &heldRX, &heldRY);
      frameX = frameY = 0;
    }
    d.rx = heldRX;
    d.ry = heldRY;

    /* buttons */
    uint32_t b = 0;
    for (int tg = 0; tg < T_COUNT; tg++)
      if (TARGETS[tg].bit && target_on(&in, tg)) b |= TARGETS[tg].bit;
    /* touch pad clicks with a finger on its left (select) / right (start) third or middle
     * (touchpad): PS2 Classics read the thirds as Select / Start and drop Options (DawnStation
     * overlay/menu.c remap_pad); PS4 games see a touch pad click. Touch pad 1920 x 942. */
    int tSel = target_on(&in, T_SELECT), tStart = target_on(&in, T_START), tMid = target_on(&in, T_TOUCHPAD);
    if (tSel || tStart || tMid) {
      b |= B_TOUCHPAD;
      int n = 0;
      uint16_t xs[3];
      if (tSel) xs[n++] = 160;
      if (tStart) xs[n++] = 1760;
      if (tMid && n < 2) xs[n++] = 960;
      if (n > 2) n = 2;
      d.touch_num = (uint8_t)n;
      for (int i = 0; i < n; i++) {
        d.touch[i].x = xs[i];
        d.touch[i].y = 470;
        d.touch[i].id = (uint8_t)i;
      }
    }
    d.buttons = b;
    if (b & B_L2) d.l2 = 0xff;
    if (b & B_R2) d.r2 = 0xff;

    int ri2 = p_vdInsert(h, &d);
    if (sendTester) tester_send(&in, &d, 0, tSel | tStart << 1 | tMid << 2);
    static int insertErrors = 0;
    if (ri2 != 0 && insertErrors++ < 3) LOG("InsertData -> 0x%x\n", ri2);

    if (g_debug && t - lastStats >= 30000000ull) {
      lastStats = t;
      for (int i = 0; i < MAX_DEV; i++)
        if (g_dev[i].state != SLOT_FREE)
          LOG("stats: %04x:%04x iface %d: %u reports, %u errors%s\n", g_dev[i].vid, g_dev[i].pid, g_dev[i].iface,
              g_dev[i].reports, g_dev[i].errors, g_dev[i].state == SLOT_DEAD ? " (gone)" : "");
    }
    sceKernelUsleep(TICK_US);
  }

  unlink(STATUS_PATH); /* the app now sees it stopped */
  if (g_tsock >= 0) p_netClose(g_tsock);
  g_stop = 1;
  if (rescanStarted) scePthreadJoin(rescanTh, NULL);
  r = p_vdDelete(h);
  LOG("virtual pad removed -> 0x%x\n", r);

out_devices:
  g_stop = 1;
  for (int i = 0; i < MAX_DEV; i++) /* readers stop within 50 ms; then give everything back */
    if (g_dev[i].state != SLOT_FREE) {
      free_slot(&g_dev[i]);
      had = 1;
    }
  if (had) {
    LOG("keyboard and mouse given back\n");
    printf_notification("Gold Input off: keyboard and mouse given back.");
  }

out_log:
  LOG("Gold Input: end\n");
  if (g_log >= 0) close(g_log);
  return 0;
}
