// Gold Input app (GINP00001): starts and stops the keyboard-and-mouse converter (goldinput.bin, sent to GoldHEN's
// BIN loader on this console), edits /data/goldinput/config.ini, and shows what the converter does.
//
// Screens (L1 / R1): Home, Bindings (+ Rebind), Mouse (+ the mouse check), Tester, Devices.
// The converter talks back through files in /data/goldinput (status every second; command; captured) and,
// while the Mouse or Tester screen is open, a UDP stream to 127.0.0.1:47831 (goldinput_settings.h).
#include "app.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <fcntl.h>
#include <initializer_list>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "gfx.h"

#ifndef GI_APP_VERSION
#define GI_APP_VERSION "00.10"
#endif
#define GI_VERSION GI_APP_VERSION
#define GI_SNPRINTF snprintf
#define GI_SETTINGS_LOG(...) ((void)0)
#include "../../common/goldinput_settings.h"

using namespace gfx;

namespace app {
namespace {

// ---- look ----
constexpr uint32_t BG = 0x0D1117, PANEL = 0x161B22, BORDER = 0x222A35, SIDEBAR = 0x0F1322, TEXT = 0xE8EDF2,
                   MUTED = 0x9AA7B4, SOFT = 0xB8C3CE, DIM = 0x7E8B98, ACCENT = 0xF5BE2D, ACCENT_HI = 0xFFD96A,
                   ON_ACCENT = 0x151A2B, BTN = 0x1F2630, BTN_LINE = 0x2E3947, CAP_LINE = 0x3A4656, CHIP_ON = 0x3A2F12,
                   AMBER = 0xE8864A, NAV_ON = 0x252433, RED = 0xF0656A;
constexpr uint32_t FACE_COL[5] = {0, 0x7EA3F0, 0xF0656A, 0x39C9A6, 0xE58BCF};  // cross circle triangle square
constexpr float MX = 412, MW = 1436;  // the main column

// pad bits
constexpr uint32_t P_UP = 0x10, P_RIGHT = 0x20, P_DOWN = 0x40, P_LEFT = 0x80, P_L2 = 0x100, P_R2 = 0x200, P_L1 = 0x400,
                   P_R1 = 0x800, P_TRI = 0x1000, P_CIRCLE = 0x2000, P_CROSS = 0x4000, P_SQUARE = 0x8000, P_OPTIONS = 0x8;

enum Screen { HOME, BINDINGS, MOUSE, TESTER, DEVICES, NSCREENS };
const char *SCREEN_NAME[NSCREENS] = {"Home", "Bindings", "Mouse", "Tester", "Devices"};

std::string g_app0, g_data;
std::string P(const char *p) { return g_data + p; }
const char *DIR = "/data/goldinput";

// ---- assets ----
Image imDs4Bind, imDs4Test, imCapBind, imCapTest, imNav[NSCREENS], imCardKb, imCardMouse, imCardPad, imLogo,
    imGlyph30[5], imGlyph56[5], imPlay, imStop, imRestart, imCheck;

// ---- time ----
double g_now = 0;

// ---- files ----
bool read_text(const std::string &path, std::string &out, size_t maxBytes = 1 << 20, bool tail = false) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    long start = 0;
    if (n > static_cast<long>(maxBytes)) {
        if (tail)
            start = n - static_cast<long>(maxBytes);
        n = static_cast<long>(maxBytes);
    }
    fseek(f, start, SEEK_SET);
    out.assign(n > 0 ? static_cast<size_t>(n) : 0, '\0');
    const size_t got = n > 0 ? fread(&out[0], 1, out.size(), f) : 0;
    out.resize(got);
    fclose(f);
    return true;
}

bool write_atomic(const std::string &path, const std::string &text) {
    const std::string tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f)
        return false;
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    fclose(f);
    if (!ok)
        return false;
    return rename(tmp.c_str(), path.c_str()) == 0;
}

// ---- toasts ----
struct Toast {
    std::string text;
    double until;
    bool warn;
};
std::vector<Toast> g_toasts;
void toast(const std::string &t, bool warn = false, double secs = 4) {
    g_toasts.push_back({t, g_now + secs, warn});
    if (g_toasts.size() > 3)
        g_toasts.erase(g_toasts.begin());
}

// ---- the converter's status ----
struct Dev {
    std::string kind;
    unsigned vid = 0, pid = 0;
    int iface = 0;
    bool running = false;
};
struct Status {
    bool present = false, running = false, capturing = false, mouseGiven = false;
    std::string version, mouseGame;
    unsigned pad = 0, user = 0;
    int off = 0, cm = 0, turnTest = 0;
    long long time = 0;
    std::vector<Dev> devs;
};
Status g_st;
double g_stRead = -100;
std::string g_stText;

void read_status() {
    std::string t;
    Status s;
    if (read_text(P("/data/goldinput/status"), t, 4096)) {
        s.present = true;
        size_t i = 0;
        while (i < t.size()) {
            size_t e = t.find('\n', i);
            if (e == std::string::npos)
                e = t.size();
            const std::string line = t.substr(i, e - i);
            i = e + 1;
            const size_t eq = line.find('=');
            if (eq == std::string::npos)
                continue;
            const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "version")
                s.version = v;
            else if (k == "time")
                s.time = atoll(v.c_str());
            else if (k == "pad")
                s.pad = static_cast<unsigned>(strtoul(v.c_str(), nullptr, 16));
            else if (k == "user")
                s.user = static_cast<unsigned>(strtoul(v.c_str(), nullptr, 16));
            else if (k == "controllers_off")
                s.off = atoi(v.c_str());
            else if (k == "cm_per_360")
                s.cm = atoi(v.c_str());
            else if (k == "capturing")
                s.capturing = atoi(v.c_str()) != 0;
            else if (k == "turn_test")
                s.turnTest = atoi(v.c_str());
            else if (k == "mouse_given")
                s.mouseGiven = atoi(v.c_str()) != 0;
            else if (k == "mouse_game")
                s.mouseGame = v;
            else if (k == "device") {
                Dev d;
                char kind[16] = {}, st[16] = {};
                if (sscanf(v.c_str(), "%15s %x:%x %d %15s", kind, &d.vid, &d.pid, &d.iface, st) >= 4) {
                    d.kind = kind;
                    d.running = strcmp(st, "running") == 0;
                    s.devs.push_back(d);
                }
            }
        }
        const long long wall = static_cast<long long>(time(nullptr));
        s.running = s.time > 0 && std::llabs(wall - s.time) <= 5;
    }
    g_stText = t;
    g_st = s;
}

const char *vendor(unsigned vid) {
    static const struct {
        unsigned vid;
        const char *name;
    } V[] = {{0x046d, "Logitech"},   {0x1532, "Razer"},       {0x045e, "Microsoft"}, {0x1b1c, "Corsair"},
             {0x1038, "SteelSeries"}, {0x0951, "HyperX"},     {0x03f0, "HP"},        {0x413c, "Dell"},
             {0x17ef, "Lenovo"},     {0x046a, "Cherry"},      {0x04d9, "Holtek"},    {0x258a, "Sino Wealth"},
             {0x093a, "PixArt"},     {0x18f8, "USB receiver"}, {0x0b05, "ASUS"},     {0x3434, "Keychron"},
             {0x05ac, "Apple"},      {0x24ae, "Rapoo"},       {0x04f2, "Chicony"},   {0x1ea7, "USB receiver"},
             {0x2ea8, "Glorious"},   {0x320f, "Glorious"},    {0x054c, "Sony"}};
    for (auto &v : V)
        if (v.vid == vid)
            return v.name;
    return "USB";
}

std::string game_title(const std::string &id) {
    if (id == "CUSA00740" || id == "CUSA00737")
        return "Terraria";
    return id.empty() ? std::string("the game") : id;
}

int count_devs(const char *kind) {
    int n = 0;
    for (auto &d : g_st.devs)
        if (d.running && d.kind == kind)
            n++;
    return n;
}

// ---- settings (config.ini) ----
Settings g_set;
uint64_t g_cfgHash = 0;
double g_saveAt = -1, g_cfgRead = -100;

void load_settings() {
    std::string t;
    default_settings(&g_set);
    if (read_text(P("/data/goldinput/config.ini"), t, 16384)) {
        parse_settings(t.c_str(), &g_set, 0);
        g_cfgHash = text_hash(t.c_str());
    } else {
        g_cfgHash = 0;
    }
}

void save_settings_now() {
    static char buf[16384];
    const int n = format_settings(&g_set, buf, sizeof(buf));
    if (n <= 0)
        return;
    mkdir(P(DIR).c_str(), 0777);
    if (write_atomic(P("/data/goldinput/config.ini"), std::string(buf, static_cast<size_t>(n))))
        g_cfgHash = text_hash(buf);
    else
        toast("Couldn't save /data/goldinput/config.ini", true);
}

void changed() { g_saveAt = g_now + 0.35; }  // saved a moment after the last change

void poll_settings() {
    if (g_saveAt > 0 && g_now >= g_saveAt) {
        g_saveAt = -1;
        save_settings_now();
    }
    if (g_saveAt < 0 && g_now - g_cfgRead >= 1.0) {  // edited elsewhere (the converter's hotkeys, FTP)
        g_cfgRead = g_now;
        std::string t;
        if (read_text(P("/data/goldinput/config.ini"), t, 16384) && text_hash(t.c_str()) != g_cfgHash)
            load_settings();
    }
}

// ---- commands to the converter ----
double g_cmdQuietUntil = 0;
void command(const char *c) {
    mkdir(P(DIR).c_str(), 0777);
    write_atomic(P("/data/goldinput/command"), std::string(c) + "\n");
    g_cmdQuietUntil = g_now + 0.6;  // the tester stream's renewals wait, so this one is read first
}

// ---- starting the converter: goldinput.bin to GoldHEN's BIN loader ----
double g_startingUntil = 0, g_stoppingUntil = 0;
bool g_restart = false;

bool send_payload() {
    std::string bin;
    if (!read_text(g_app0 + "goldinput.bin", bin, 1 << 20) || bin.size() < 1024) {
        toast("goldinput.bin is missing from the app", true);
        return false;
    }
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        toast("No socket for the BIN loader", true);
        return false;
    }
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(9090);
    a.sin_addr.s_addr = htonl(0x7f000001);
    if (connect(s, reinterpret_cast<sockaddr *>(&a), sizeof(a)) != 0) {
        close(s);
        toast("GoldHEN's BIN loader isn't answering on port 9090. Turn it on in GoldHEN's settings.", true, 7);
        return false;
    }
    size_t off = 0;
    while (off < bin.size()) {
        const ssize_t n = send(s, bin.data() + off, bin.size() - off, 0);
        if (n <= 0)
            break;
        off += static_cast<size_t>(n);
    }
    close(s);
    if (off < bin.size()) {
        toast("Sending the converter stopped half way", true);
        return false;
    }
    return true;
}

void start_converter() {
    if (send_payload()) {
        g_startingUntil = g_now + 10;
        toast("Starting the converter...");
    }
}

void stop_converter(bool restart) {
    command("stop");
    g_stoppingUntil = g_now + 5;
    g_restart = restart;
    if (!restart)
        toast("Stopping. Your DualShock 4 comes back with its PS button.", false, 6);
}

// ---- the tester stream ----
struct Sample {
    double t;
    float mx, my;
    uint8_t rx, ry;
};
int g_udp = -1;
GiTesterPacket g_pk{};
double g_pkAt = -100, g_testerAsked = -100;
std::deque<Sample> g_hist;
int g_lastNew = 0;  // the input pressed most recently (code)
double g_lastNewAt = -100;

void open_udp() {
    g_udp = socket(AF_INET, SOCK_DGRAM, 0);
    if (g_udp < 0)
        return;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(GI_TESTER_PORT);
    a.sin_addr.s_addr = htonl(0x7f000001);
    if (bind(g_udp, reinterpret_cast<sockaddr *>(&a), sizeof(a)) != 0) {
        close(g_udp);
        g_udp = -1;
        return;
    }
    fcntl(g_udp, F_SETFL, fcntl(g_udp, F_GETFL, 0) | O_NONBLOCK);
}

bool key_bit(const GiTesterPacket &p, int code) {
    if (code >= 4 && code < 256)
        return (p.keys[code >> 3] >> (code & 7)) & 1;
    if (code >= C_MOUSE1 && code <= C_MOUSE1 + 4)
        return (p.mouse >> (code - C_MOUSE1)) & 1;
    if (code >= C_MOUSE6 && code <= C_MOUSE6 + 2)
        return (p.mouse >> (5 + code - C_MOUSE6)) & 1;
    if (code == C_WHEELUP)
        return p.wheelUp;
    if (code == C_WHEELDOWN)
        return p.wheelDown;
    if (code == C_CTRL)
        return key_bit(p, 0xe0) || key_bit(p, 0xe4);
    if (code == C_SHIFT)
        return key_bit(p, 0xe1) || key_bit(p, 0xe5);
    if (code == C_ALT)
        return key_bit(p, 0xe2) || key_bit(p, 0xe6);
    if (code == C_GUI)
        return key_bit(p, 0xe3) || key_bit(p, 0xe7);
    return false;
}

void note_new_inputs(const GiTesterPacket &now, const GiTesterPacket &before) {
    for (int c = 4; c < 256; c++)
        if (key_bit(now, c) && !key_bit(before, c)) {
            g_lastNew = c;
            g_lastNewAt = g_now;
        }
    const int mice[] = {C_MOUSE1, C_MOUSE1 + 1, C_MOUSE1 + 2, C_MOUSE1 + 3, C_MOUSE1 + 4, C_MOUSE6, C_MOUSE6 + 1,
                        C_MOUSE6 + 2, C_WHEELUP, C_WHEELDOWN};
    for (int c : mice)
        if (key_bit(now, c) && !key_bit(before, c)) {
            g_lastNew = c;
            g_lastNewAt = g_now;
        }
}

bool poll_udp() {
    if (g_udp < 0)
        return false;
    bool any = false;
    GiTesterPacket p;
    for (int i = 0; i < 64; i++) {
        const ssize_t n = recv(g_udp, &p, sizeof(p), MSG_DONTWAIT);
        if (n != static_cast<ssize_t>(sizeof(p)))
            break;
        if (p.magic != GI_TESTER_MAGIC)
            continue;
        note_new_inputs(p, g_pk);
        g_pk = p;
        g_pkAt = g_now;
        g_hist.push_back({g_now, static_cast<float>(p.mx), static_cast<float>(p.my), p.rx, p.ry});
        any = true;
    }
    while (!g_hist.empty() && g_now - g_hist.front().t > 3.0)
        g_hist.pop_front();
    return any;
}

bool stream_live() { return g_now - g_pkAt < 0.6; }

// ---- input ----
uint32_t g_btn = 0, g_prev = 0;
double g_holdFrom[32], g_nextRep[32];
bool pressed(uint32_t b) { return (g_btn & b) && !(g_prev & b); }
bool released(uint32_t b) { return !(g_btn & b) && (g_prev & b); }
int bit_index(uint32_t b) {
    int i = 0;
    while (i < 31 && !(b & (1u << i)))
        i++;
    return i;
}
uint32_t g_repMask = 0, g_swallow = 0;
void compute_repeat() {
    g_repMask = 0;
    for (int i = 0; i < 32; i++) {
        const uint32_t b = 1u << i;
        if ((g_btn & b) && !(g_prev & b)) {
            g_holdFrom[i] = g_now;
            g_nextRep[i] = g_now + 0.38;
            g_repMask |= b;
        } else if ((g_btn & b) && g_now >= g_nextRep[i]) {
            g_nextRep[i] = g_now + 0.07;
            g_repMask |= b;
        }
    }
}
bool repeat(uint32_t b) { return (g_repMask & b) != 0; }
double held_for(uint32_t b) { return (g_btn & b) ? g_now - g_holdFrom[bit_index(b)] : 0; }

// ---- focus ----
struct Item {
    int id;
    float x, y, w, h;
    bool horiz;
};
std::vector<Item> g_items, g_prevItems;
int g_focus = -1;
bool g_register = true;   // false while a dialog covers the screen
int g_nav = 0;            // 1 up 2 down 3 left 4 right, this frame

bool item(int id, float x, float y, float w, float h, bool horiz = false) {
    if (!g_register)
        return false;
    g_items.push_back({id, x, y, w, h, horiz});
    return g_focus == id;
}
bool act(int id) { return g_register && g_focus == id && pressed(P_CROSS); }

void move_focus() {
    if (!g_nav)
        return;
    const Item *cur = nullptr;
    for (auto &it : g_prevItems)
        if (it.id == g_focus)
            cur = &it;
    if (!cur)
        return;
    if (cur->horiz && (g_nav == 3 || g_nav == 4))
        return;
    const float cx = cur->x + cur->w / 2, cy = cur->y + cur->h / 2;
    float best = 1e9f;
    int bestId = -1;
    for (auto &it : g_prevItems) {
        if (it.id == cur->id)
            continue;
        const float ix = it.x + it.w / 2, iy = it.y + it.h / 2;
        float along, across;
        if (g_nav == 1 || g_nav == 2) {
            along = g_nav == 1 ? cy - iy : iy - cy;
            const float ov = std::min(cur->x + cur->w, it.x + it.w) - std::max(cur->x, it.x);
            across = ov > 0 ? 0 : std::fabs(ix - cx);
        } else {
            along = g_nav == 3 ? cx - ix : ix - cx;
            const float ov = std::min(cur->y + cur->h, it.y + it.h) - std::max(cur->y, it.y);
            across = ov > 0 ? 0 : std::fabs(iy - cy);
        }
        if (along < 4)
            continue;
        const float score = along + across * 2.2f;
        if (score < best) {
            best = score;
            bestId = it.id;
        }
    }
    if (bestId >= 0)
        g_focus = bestId;
}

// ---- drawing helpers ----
void focus_ring(float x, float y, float w, float h, float r, uint32_t col = ACCENT) {
    rrect_line(x - 6, y - 6, w + 12, h + 12, r + 6, 3, C(col));
}

// a key cap: returns its width
float keycap(float x, float y, float h, const char *s, float size, bool on = false, bool none = false,
             Font f = MONO, float padx = 12) {
    const float w = text_w(f, size, s) + 2 * padx;
    const float r = std::min(10.0f, h * 0.25f);
    if (none) {
        rrect(x, y, w, h, r, C(PANEL));
        dashed(x, y, w, h, r, 1.2f, 4, 3, C(0x4A5768));
        text_at(f, size, x + w / 2, y + h / 2, s, C(0x8C98A6), CENTER);
        return w;
    }
    rrect(x, y, w, h, r, C(on ? ACCENT : CAP_LINE));
    rrect(x + 1, y + 1, w - 2, h - 4, std::max(0.0f, r - 1), C(on ? CHIP_ON : BTN));
    text_at(f, size, x + w / 2, y + (h - 2) / 2, s, C(TEXT), CENTER);
    return w;
}

bool button(int id, float x, float y, float w, float h, const char *label, bool primary, const Image *icon = nullptr,
            float size = 21) {
    const bool f = item(id, x, y, w, h);
    const float r = 16;
    if (primary) {
        rrect(x, y, w, h, r, C(ACCENT));
    } else {
        panel(x, y, w, h, r, f ? 0x26303C : BTN, BTN_LINE);
    }
    const uint32_t tc = primary ? ON_ACCENT : TEXT;
    float tw = text_w(BOLD, size, label);
    float tx = x + (w - tw) / 2;
    if (icon) {
        tx += 17;
        draw_tint(*icon, tx - 34, y + h / 2 - 12, C(tc));
    }
    text_at(BOLD, size, tx, y + h / 2, label, C(tc));
    if (f)
        focus_ring(x, y, w, h, r, primary ? TEXT : ACCENT);
    return act(id);
}

void pill(float xr, float cy, const char *s, uint32_t bg, uint32_t fg) {
    const float w = text_w(BOLD, 16, s) + 28;
    rrect(xr - w, cy - 16, w, 32, 16, C(bg));
    text_at(BOLD, 16, xr - w / 2, cy, s, C(fg), CENTER);
}

void face_symbol(int face, float cx, float cy, float r, Col c, float lw = 2.6f) {
    switch (face) {
    case 1:
        line(cx - r * 0.62f, cy - r * 0.62f, cx + r * 0.62f, cy + r * 0.62f, lw, c);
        line(cx + r * 0.62f, cy - r * 0.62f, cx - r * 0.62f, cy + r * 0.62f, lw, c);
        break;
    case 2:
        ring(cx, cy, r * 0.72f + lw / 2, lw, c);
        break;
    case 3: {
        const float ax = cx, ay = cy - r * 0.8f, bx = cx + r * 0.78f, by = cy + r * 0.55f, dx = cx - r * 0.78f;
        line(ax, ay, bx, by, lw, c);
        line(bx, by, dx, by, lw, c);
        line(dx, by, ax, ay, lw, c);
        break;
    }
    case 4:
        rrect_line(cx - r * 0.62f, cy - r * 0.62f, r * 1.24f, r * 1.24f, 1, lw, c);
        break;
    }
}

int face_of(int t) {
    switch (t) {
    case T_CROSS: return 1;
    case T_CIRCLE: return 2;
    case T_TRIANGLE: return 3;
    case T_SQUARE: return 4;
    }
    return 0;
}

void hint_glyph(float &x, float cy, int face, const char *label) {
    draw(imGlyph30[face], x, cy - 15);
    x = text_at(REG, 19, x + 42, cy, label, C(SOFT)) + 40;
}
void hint_keys(float &x, float cy, const char *k1, const char *k2, const char *label) {
    float w = keycap(x, cy - 15, 30, k1, 15, false, false, MONO, 9);
    x += w + 6;
    if (k2) {
        w = keycap(x, cy - 15, 30, k2, 15, false, false, MONO, 9);
        x += w + 6;
    }
    x = text_at(REG, 19, x + 6, cy, label, C(SOFT)) + 40;
}

// ---- names ----
const char *T_NAME[T_COUNT] = {"Cross", "Circle", "Triangle", "Square", "L1", "R1", "L2", "R2", "L3", "R3",
                               "D-pad up", "D-pad down", "D-pad left", "D-pad right", "Options", "Share", "PS",
                               "Touch pad", "Start", "Select", "Left stick up", "Left stick down", "Left stick left",
                               "Left stick right"};
const char *T_SHORT[T_COUNT] = {"X", "O", "Tri", "Sq", "L1", "R1", "L2", "R2", "L3", "R3", "Up", "Down", "Left",
                                "Right", "Opt", "Share", "PS", "Pad", "Start", "Sel", "LS", "LS", "LS", "LS"};
const int GROUP_T[2][4] = {{T_UP, T_DOWN, T_LEFT, T_RIGHT}, {T_SUP, T_SDOWN, T_SLEFT, T_SRIGHT}};
const char *GROUP_NAME[2] = {"D-pad", "Left stick"};
const char *DIR_NAME[4] = {"up", "down", "left", "right"};

std::string input_name(int code) {
    char nm[24];
    code_name(code, nm);
    std::string s = nm;
    if (code >= C_MOUSE1 && code <= C_MOUSE1 + 4)
        s = "Mouse " + std::to_string(code - C_MOUSE1 + 1);
    else if (code >= C_MOUSE6 && code <= C_MOUSE6 + 2)
        s = "Mouse " + std::to_string(code - C_MOUSE6 + 6);
    else if (code == C_WHEELUP)
        s = "Wheel up";
    else if (code == C_WHEELDOWN)
        s = "Wheel down";
    return s;
}

std::string binds_text(int t) {
    std::string s;
    for (int i = 0; i < MAX_BIND && g_set.bind[t][i]; i++) {
        if (i)
            s += " \xC2\xB7 ";
        s += input_name(g_set.bind[t][i]);
    }
    return s;
}

int nbinds(int t) {
    int n = 0;
    while (n < MAX_BIND && g_set.bind[t][n])
        n++;
    return n;
}

bool binds_only(int t, std::initializer_list<int> codes) {
    int n = nbinds(t);
    if (n == 0)
        return false;
    for (int i = 0; i < n; i++)
        if (std::find(codes.begin(), codes.end(), g_set.bind[t][i]) == codes.end())
            return false;
    return true;
}

std::string group_text(int g) {
    const int *ts = GROUP_T[g];
    if (g == 0 && g_set.bind[T_UP][0] == 0x52 && g_set.bind[T_DOWN][0] == 0x51 && g_set.bind[T_LEFT][0] == 0x50 &&
        g_set.bind[T_RIGHT][0] == 0x4f) {
        const bool wheel = binds_only(T_UP, {0x52, C_WHEELUP}) && nbinds(T_UP) == 2;
        return wheel ? "Arrows \xC2\xB7 Wheel" : "Arrows";
    }
    if (g == 1 && nbinds(T_SUP) == 1 && g_set.bind[T_SUP][0] == 0x1a && g_set.bind[T_SDOWN][0] == 0x16 &&
        g_set.bind[T_SLEFT][0] == 0x04 && g_set.bind[T_SRIGHT][0] == 0x07)
        return "W A S D";
    std::string s;
    const char *arrows[4] = {"\xE2\x86\x91", "\xE2\x86\x93", "\xE2\x86\x90", "\xE2\x86\x92"};
    for (int i = 0; i < 4; i++) {
        if (i)
            s += " ";
        s += arrows[i];
        s += g_set.bind[ts[i]][0] ? input_name(g_set.bind[ts[i]][0]) : "-";
    }
    return s;
}

// the targets an input drives
std::vector<int> targets_of(int code) {
    std::vector<int> out;
    for (int t = 0; t < T_COUNT; t++)
        for (int i = 0; i < MAX_BIND && g_set.bind[t][i]; i++) {
            const int b = g_set.bind[t][i];
            bool hit = b == code;
            if (!hit && code >= 0xe0 && code <= 0xe7) {
                const int side = (code - 0xe0) & 3;  // ctrl shift alt gui
                hit = b == C_CTRL + side;
            }
            if (hit) {
                out.push_back(t);
                break;
            }
        }
    return out;
}

// ---- the DualShock 4 picture: photo coordinates -> screen ----
struct Geo {
    float ox, oy, s;
    float X(float x) const { return ox + x * s; }
    float Y(float y) const { return oy + y * s; }
};
constexpr float CXP = 748.5f;
float mxp(float x) { return 2 * CXP - x; }

void ds4_art(const Geo &g, const Image &art, const Image &cap, float lx = 0, float ly = 0, float rx = 0, float ry = 0) {
    draw(art, g.X(-60), g.Y(230));
    const float off = 30;
    draw(cap, g.X(526 + lx * off) - cap.w / 2.0f, g.Y(764 + ly * off) - cap.h / 2.0f);
    draw(cap, g.X(971 + rx * off) - cap.w / 2.0f, g.Y(764 + ry * off) - cap.h / 2.0f);
}

// lights a control on the picture; strong: pressed (filled), else focused (a ring)
void ds4_light(const Geo &g, int t, bool strong, float lx = 0, float ly = 0, float rx = 0, float ry = 0) {
    const Col fillc = C(ACCENT, strong ? 150 : 0), line = C(strong ? TEXT : ACCENT);
    auto disc = [&](float x, float y, float r, uint32_t col) {
        if (strong) {
            circle(g.X(x), g.Y(y), r * g.s, C(col, 150));
            ring(g.X(x), g.Y(y), r * g.s + 1, 2.5f, C(TEXT, 200));
        } else {
            ring(g.X(x), g.Y(y), r * g.s + 7, 3, C(ACCENT));
        }
    };
    const float d = 1.5707963f;
    switch (t) {
    case T_CROSS: disc(1192, 672, 46, FACE_COL[1]); break;
    case T_CIRCLE: disc(1297, 566, 46, FACE_COL[2]); break;
    case T_TRIANGLE: disc(1192, 460, 46, FACE_COL[3]); break;
    case T_SQUARE: disc(1087, 566, 46, FACE_COL[4]); break;
    case T_UP:
    case T_RIGHT:
    case T_DOWN:
    case T_LEFT: {
        const float rot = t == T_UP ? 0 : t == T_RIGHT ? d : t == T_DOWN ? 2 * d : 3 * d;
        Path p;
        p.svg("M-28 -92 Q-28 -104 -16 -104 L16 -104 Q28 -104 28 -92 L28 -46 L0 -20 L-28 -46 Z", g.s, g.ox, g.oy, rot, 305, 566);
        fill(p, strong ? C(ACCENT, 190) : C(ACCENT, 110));
        break;
    }
    case T_L1:
    case T_R1:
    case T_L2:
    case T_R2: {
        Path p;
        if (t == T_L1 || t == T_L2)
            p.svg("M212 352 C224 316 262 300 320 300 C380 300 418 314 434 352 Z", g.s, g.ox, g.oy);
        else
            p.svg("M1285 352 C1273 316 1235 300 1177 300 C1117 300 1079 314 1063 352 Z", g.s, g.ox, g.oy);
        fill(p, C(ACCENT, strong ? 190 : 120));
        break;
    }
    case T_SHARE:
    case T_OPTIONS: {
        const float x = t == T_SHARE ? 447 : 1018;
        if (strong)
            rrect(g.X(x), g.Y(388), 32 * g.s, 62 * g.s, 16 * g.s, C(ACCENT, 200));
        else
            rrect_line(g.X(x) - 6, g.Y(388) - 6, 32 * g.s + 12, 62 * g.s + 12, 16 * g.s + 6, 3, C(ACCENT));
        break;
    }
    case T_PS: disc(CXP, 768, 24, ACCENT); break;
    case T_TOUCHPAD:
    case T_START:
    case T_SELECT: {
        const float x0 = 519, x1 = mxp(519), third = (x1 - x0) / 3;
        const float a = t == T_SELECT ? x0 : t == T_TOUCHPAD ? x0 + third : x0 + 2 * third;
        if (strong)
            rrect(g.X(a) + 2, g.Y(402) + 2, third * g.s - 4, 205 * g.s - 4, 8, C(ACCENT, 120));
        else
            rrect_line(g.X(a), g.Y(402), third * g.s, 205 * g.s, 8, 3, C(ACCENT));
        break;
    }
    case T_L3:
        ring(g.X(526 + lx * 30), g.Y(764 + ly * 30), 84 * g.s + 4, 4, strong ? C(TEXT) : C(ACCENT));
        break;
    case T_R3:
        ring(g.X(971 + rx * 30), g.Y(764 + ry * 30), 84 * g.s + 4, 4, strong ? C(TEXT) : C(ACCENT));
        break;
    case T_SUP:
    case T_SDOWN:
    case T_SLEFT:
    case T_SRIGHT:
        ring(g.X(526), g.Y(764), 130 * g.s + 4, 3, C(ACCENT));
        break;
    }
    (void)fillc;
    (void)line;
}

// ---- the keyboard picture ----
struct KeyDef {
    float x, y, w, h;
    uint16_t code;
    const char *label;
};
const KeyDef KEYS[] = {
    {0, 0, 1, 1, 0x29, "Esc"}, {2, 0, 1, 1, 0x3a, "F1"}, {3, 0, 1, 1, 0x3b, "F2"}, {4, 0, 1, 1, 0x3c, "F3"},
    {5, 0, 1, 1, 0x3d, "F4"}, {6.5f, 0, 1, 1, 0x3e, "F5"}, {7.5f, 0, 1, 1, 0x3f, "F6"}, {8.5f, 0, 1, 1, 0x40, "F7"},
    {9.5f, 0, 1, 1, 0x41, "F8"}, {11, 0, 1, 1, 0x42, "F9"}, {12, 0, 1, 1, 0x43, "F10"}, {13, 0, 1, 1, 0x44, "F11"},
    {14, 0, 1, 1, 0x45, "F12"}, {15.25f, 0, 1, 1, 0x46, "PrtSc"}, {16.25f, 0, 1, 1, 0x47, "ScrLk"},
    {17.25f, 0, 1, 1, 0x48, "Pause"},
    {0, 1.25f, 1, 1, 0x35, "`"}, {1, 1.25f, 1, 1, 0x1e, "1"}, {2, 1.25f, 1, 1, 0x1f, "2"}, {3, 1.25f, 1, 1, 0x20, "3"},
    {4, 1.25f, 1, 1, 0x21, "4"}, {5, 1.25f, 1, 1, 0x22, "5"}, {6, 1.25f, 1, 1, 0x23, "6"}, {7, 1.25f, 1, 1, 0x24, "7"},
    {8, 1.25f, 1, 1, 0x25, "8"}, {9, 1.25f, 1, 1, 0x26, "9"}, {10, 1.25f, 1, 1, 0x27, "0"}, {11, 1.25f, 1, 1, 0x2d, "-"},
    {12, 1.25f, 1, 1, 0x2e, "="}, {13, 1.25f, 2, 1, 0x2a, "Backspace"}, {15.25f, 1.25f, 1, 1, 0x49, "Ins"},
    {16.25f, 1.25f, 1, 1, 0x4a, "Home"}, {17.25f, 1.25f, 1, 1, 0x4b, "PgUp"}, {18.5f, 1.25f, 1, 1, 0x53, "Num"},
    {19.5f, 1.25f, 1, 1, 0x54, "/"}, {20.5f, 1.25f, 1, 1, 0x55, "*"}, {21.5f, 1.25f, 1, 1, 0x56, "-"},
    {0, 2.25f, 1.5f, 1, 0x2b, "Tab"}, {1.5f, 2.25f, 1, 1, 0x14, "Q"}, {2.5f, 2.25f, 1, 1, 0x1a, "W"},
    {3.5f, 2.25f, 1, 1, 0x08, "E"}, {4.5f, 2.25f, 1, 1, 0x15, "R"}, {5.5f, 2.25f, 1, 1, 0x17, "T"},
    {6.5f, 2.25f, 1, 1, 0x1c, "Y"}, {7.5f, 2.25f, 1, 1, 0x18, "U"}, {8.5f, 2.25f, 1, 1, 0x0c, "I"},
    {9.5f, 2.25f, 1, 1, 0x12, "O"}, {10.5f, 2.25f, 1, 1, 0x13, "P"}, {11.5f, 2.25f, 1, 1, 0x2f, "["},
    {12.5f, 2.25f, 1, 1, 0x30, "]"}, {13.5f, 2.25f, 1.5f, 1, 0x31, "\\"}, {15.25f, 2.25f, 1, 1, 0x4c, "Del"},
    {16.25f, 2.25f, 1, 1, 0x4d, "End"}, {17.25f, 2.25f, 1, 1, 0x4e, "PgDn"}, {18.5f, 2.25f, 1, 1, 0x5f, "7"},
    {19.5f, 2.25f, 1, 1, 0x60, "8"}, {20.5f, 2.25f, 1, 1, 0x61, "9"}, {21.5f, 2.25f, 1, 2, 0x57, "+"},
    {0, 3.25f, 1.75f, 1, 0x39, "Caps"}, {1.75f, 3.25f, 1, 1, 0x04, "A"}, {2.75f, 3.25f, 1, 1, 0x16, "S"},
    {3.75f, 3.25f, 1, 1, 0x07, "D"}, {4.75f, 3.25f, 1, 1, 0x09, "F"}, {5.75f, 3.25f, 1, 1, 0x0a, "G"},
    {6.75f, 3.25f, 1, 1, 0x0b, "H"}, {7.75f, 3.25f, 1, 1, 0x0d, "J"}, {8.75f, 3.25f, 1, 1, 0x0e, "K"},
    {9.75f, 3.25f, 1, 1, 0x0f, "L"}, {10.75f, 3.25f, 1, 1, 0x33, ";"}, {11.75f, 3.25f, 1, 1, 0x34, "'"},
    {12.75f, 3.25f, 2.25f, 1, 0x28, "Enter"}, {18.5f, 3.25f, 1, 1, 0x5c, "4"}, {19.5f, 3.25f, 1, 1, 0x5d, "5"},
    {20.5f, 3.25f, 1, 1, 0x5e, "6"},
    {0, 4.25f, 2.25f, 1, 0xe1, "Shift"}, {2.25f, 4.25f, 1, 1, 0x1d, "Z"}, {3.25f, 4.25f, 1, 1, 0x1b, "X"},
    {4.25f, 4.25f, 1, 1, 0x06, "C"}, {5.25f, 4.25f, 1, 1, 0x19, "V"}, {6.25f, 4.25f, 1, 1, 0x05, "B"},
    {7.25f, 4.25f, 1, 1, 0x11, "N"}, {8.25f, 4.25f, 1, 1, 0x10, "M"}, {9.25f, 4.25f, 1, 1, 0x36, ","},
    {10.25f, 4.25f, 1, 1, 0x37, "."}, {11.25f, 4.25f, 1, 1, 0x38, "/"}, {12.25f, 4.25f, 2.75f, 1, 0xe5, "Shift"},
    {16.25f, 4.25f, 1, 1, 0x52, "\xE2\x86\x91"}, {18.5f, 4.25f, 1, 1, 0x59, "1"}, {19.5f, 4.25f, 1, 1, 0x5a, "2"},
    {20.5f, 4.25f, 1, 1, 0x5b, "3"}, {21.5f, 4.25f, 1, 2, 0x58, "Ent"},
    {0, 5.25f, 1.25f, 1, 0xe0, "Ctrl"}, {1.25f, 5.25f, 1.25f, 1, 0xe3, "Win"}, {2.5f, 5.25f, 1.25f, 1, 0xe2, "Alt"},
    {3.75f, 5.25f, 6.25f, 1, 0x2c, "Space"}, {10, 5.25f, 1.25f, 1, 0xe6, "Alt"}, {11.25f, 5.25f, 1.25f, 1, 0xe7, "Win"},
    {12.5f, 5.25f, 1.25f, 1, 0x65, "Menu"}, {13.75f, 5.25f, 1.25f, 1, 0xe4, "Ctrl"},
    {15.25f, 5.25f, 1, 1, 0x50, "\xE2\x86\x90"}, {16.25f, 5.25f, 1, 1, 0x51, "\xE2\x86\x93"},
    {17.25f, 5.25f, 1, 1, 0x4f, "\xE2\x86\x92"}, {18.5f, 5.25f, 2, 1, 0x62, "0"}, {20.5f, 5.25f, 1, 1, 0x63, "."},
};
constexpr int NKEYS = sizeof(KEYS) / sizeof(KEYS[0]);
constexpr float KB_W = 22.5f, KB_H = 6.25f;

// a small tag for what a key drives: a face symbol, or short text
void target_tag(float x, float y, int t, uint32_t col, bool dark = false) {
    const int face = face_of(t);
    if (face)
        face_symbol(face, x + 7, y - 6, 6.5f, C(dark ? ON_ACCENT : FACE_COL[face]), 1.8f);
    else
        text(BOLD, 11, x, y, T_SHORT[t], C(col));
}

// pickIds: >= 0 makes every key a focusable item (id pickIds + index)
void keyboard(float x0, float y0, float u, int pickIds, const GiTesterPacket *live) {
    for (int i = 0; i < NKEYS; i++) {
        const KeyDef &k = KEYS[i];
        const float x = x0 + k.x * u + 2, y = y0 + k.y * u + 2, w = k.w * u - 4, h = k.h * u - 4;
        const bool down = live && key_bit(*live, k.code);
        const std::vector<int> ts = targets_of(k.code);
        const bool foc = pickIds >= 0 && item(pickIds + i, x, y, w, h);
        uint32_t fillc = ts.empty() ? 0x181D25 : 0x2E2611, edge = ts.empty() ? 0x2A323D : 0x6B5521;
        if (down) {
            fillc = ACCENT;
            edge = ACCENT_HI;
            rrect(x - 4, y - 4, w + 8, h + 8, 10, C(ACCENT, 60));
        }
        rrect(x, y, w, h, 7, C(edge));
        rrect(x + 1, y + 1, w - 2, h - 3, 6, C(fillc));
        const float fs = std::strlen(k.label) > 3 ? u * 0.24f : u * 0.3f;
        const uint32_t tc = down ? ON_ACCENT : ts.empty() ? SOFT : TEXT;
        if (ts.empty() || h > u)
            text_at(BOLD, fs, x + w / 2, y + h / 2 - 1, k.label, C(tc), CENTER);
        else
            text_at(BOLD, fs, x + w / 2, y + h * 0.38f, k.label, C(tc), CENTER);
        if (!ts.empty()) {
            float tx = x + w / 2 - 7 * static_cast<float>(std::min<size_t>(ts.size(), 2));
            for (size_t j = 0; j < ts.size() && j < 2; j++) {
                target_tag(tx, y + h - 7, ts[j], down ? ON_ACCENT : ACCENT_HI, down);
                tx += face_of(ts[j]) ? 16 : text_w(BOLD, 11, T_SHORT[ts[j]]) + 5;
            }
        }
        if (foc)
            focus_ring(x, y, w, h, 7);
    }
}

// the mouse picture: buttons light from the stream
void mouse_pic(float x, float y, float w, float h, const GiTesterPacket *live) {
    auto on = [&](int code) { return live && key_bit(*live, code); };
    const float r = w / 2, split = h * 0.42f;
    rrect(x, y, w, h, r, C(0x2E3947));
    rrect(x + 1.5f, y + 1.5f, w - 3, h - 3, r - 1.5f, C(0x181D25));
    // left and right buttons: the top of the body, split in two
    for (int side = 0; side < 2; side++) {
        const bool b = on(C_MOUSE1 + side);
        clip(x + side * w / 2, y, w / 2, split);
        rrect(x + 1.5f, y + 1.5f, w - 3, h - 3, r - 1.5f, C(b ? ACCENT : 0x1E2530));
        unclip();
        text_at(BOLD, 15, x + w * (side ? 0.76f : 0.24f), y + split * 0.62f, side ? "2" : "1", C(b ? ON_ACCENT : DIM), CENTER);
    }
    line(x + w / 2, y + 2, x + w / 2, y + split, 2, C(0x0D1117));
    line(x + 4, y + split, x + w - 4, y + split, 2, C(0x0D1117));
    // the wheel (middle button) and its arrows
    const float wx = x + w / 2 - 11, wy = y + split * 0.22f, wh = split * 0.56f;
    rrect(wx, wy, 22, wh, 11, C(on(C_MOUSE1 + 2) ? ACCENT : 0x3A4656));
    for (int i = 0; i < 3; i++)
        line(wx + 6, wy + wh * (0.3f + i * 0.2f), wx + 16, wy + wh * (0.3f + i * 0.2f), 1.5f, C(0x0D1117, 160));
    const bool up = on(C_WHEELUP), dn = on(C_WHEELDOWN);
    Path pu, pd;
    pu.move(x + w / 2, wy - 16).line(x + w / 2 + 8, wy - 6).line(x + w / 2 - 8, wy - 6);
    pd.move(x + w / 2, wy + wh + 16).line(x + w / 2 - 8, wy + wh + 6).line(x + w / 2 + 8, wy + wh + 6);
    fill(pu, C(up ? ACCENT : 0x3A4656));
    fill(pd, C(dn ? ACCENT : 0x3A4656));
    // side buttons 4 and 5 on the left
    for (int i = 0; i < 2; i++) {
        const bool b = on(C_MOUSE1 + 3 + i);
        const float by = y + split + 22 + i * 46;
        rrect(x - 16, by, 22, 38, 7, C(b ? ACCENT : 0x2A323D));
        text_at(BOLD, 12, x - 5, by + 19, i ? "4" : "5", C(b ? ON_ACCENT : DIM), CENTER);
    }
    // 6 to 8 under it
    float cx = x + w / 2 - 3 * 27;
    for (int i = 0; i < 3; i++) {
        const bool b = on(C_MOUSE6 + i);
        char s[8];
        snprintf(s, sizeof(s), "M%d", 6 + i);
        rrect(cx + i * 56, y + h + 16, 50, 30, 8, C(b ? ACCENT : 0x2A323D));
        text_at(BOLD, 14, cx + i * 56 + 25, y + h + 31, s, C(b ? ON_ACCENT : SOFT), CENTER);
    }
}

// ---- app state ----
Screen g_screen = HOME;
bool g_dirty = true;
double g_lastDraw = -100;

// Rebind (a dialog over Bindings)
struct Rebind {
    bool open = false;
    int target = 0;  // a target, or -1 / -2: D-pad / left stick
    int step = 0;    // groups: which direction
    bool add = false;
    int phase = 0;   // 0 listening, 1 got it, 2 nothing pressed, 3 picking on the keyboard picture
    int code = 0;
    bool either = false;  // a left/right modifier as either side
    double asked = 0;
    int resent = 0;
    int back = -1;  // the focus to return to
} g_rb;

int rb_target() { return g_rb.target >= 0 ? g_rb.target : GROUP_T[-g_rb.target - 1][g_rb.step]; }
std::string rb_title() {
    if (g_rb.target >= 0)
        return T_NAME[g_rb.target];
    return std::string(GROUP_NAME[-g_rb.target - 1]) + " " + DIR_NAME[g_rb.step];
}

void rb_listen() {
    g_rb.phase = 0;
    g_rb.code = 0;
    g_rb.either = false;
    g_rb.asked = g_now;
    g_rb.resent = 0;
    unlink(P("/data/goldinput/captured").c_str());
    command("capture");
}

void rb_open(int target, bool add) {
    const int back = g_focus;
    g_rb = Rebind{};
    g_rb.back = back;
    g_rb.open = true;
    g_rb.target = target;
    g_rb.add = add;
    if (g_st.running)
        rb_listen();
    else
        g_rb.phase = 3;
    g_focus = -1;
}

int modifier_either(int code) { return code >= 0xe0 && code <= 0xe7 ? C_CTRL + ((code - 0xe0) & 3) : 0; }

// applies code to the target being rebound; groups move on to the next direction
void rb_apply(int code) {
    const int t = rb_target();
    if (g_rb.add) {
        int n = nbinds(t);
        bool have = false;
        for (int i = 0; i < n; i++)
            have = have || g_set.bind[t][i] == code;
        if (!have) {
            if (n >= MAX_BIND)
                n = MAX_BIND - 1;
            g_set.bind[t][n] = static_cast<uint16_t>(code);
        }
    } else {
        for (int i = 0; i < MAX_BIND; i++)
            g_set.bind[t][i] = 0;
        g_set.bind[t][0] = static_cast<uint16_t>(code);
    }
    changed();
    if (g_rb.target < 0 && g_rb.step < 3) {
        g_rb.step++;
        if (g_rb.phase == 3)
            return;
        rb_listen();
        return;
    }
    toast(rb_title() + (g_rb.target < 0 ? " done" : ": " + binds_text(t)));
    g_rb.open = false;
    g_focus = g_rb.back;
}

void rb_close() {
    g_rb.open = false;
    g_focus = g_rb.back;
}

// mouse check scale (smoothed)
float g_checkScale = 0.2f;

// ---- the frame's common parts ----
void sidebar() {
    rect(0, 0, 340, H, C(SIDEBAR));
    rect(339, 0, 1, H, C(BORDER));
    rrect(32, 48, 56, 56, 16, C(ACCENT));
    draw_tint(imLogo, 44, 60, C(ON_ACCENT));
    text(BOLD, 30, 104, 74, "Gold Input", C(TEXT));
    text(REG, 16, 105, 98, "v" GI_APP_VERSION, C(MUTED));
    for (int i = 0; i < NSCREENS; i++) {
        const float y = 148 + i * 70;
        const bool cur = i == g_screen;
        if (cur)
            rrect(32, y, 276, 62, 14, C(NAV_ON));
        draw_tint(imNav[i], 54, y + 18, C(cur ? ACCENT : SOFT));
        text_at(cur ? BOLD : REG, 22, 98, y + 31, SCREEN_NAME[i], C(cur ? TEXT : SOFT));
    }
    // the converter, in short
    const float y = 944;
    panel(32, y, 276, 96, 16, PANEL, BORDER);
    const bool starting = !g_st.running && g_now < g_startingUntil;
    const uint32_t dot = g_st.running ? ACCENT : starting ? ACCENT_HI : AMBER;
    circle(60, y + 34, 6, C(dot));
    text_at(BOLD, 19, 78, y + 34, g_st.running ? "Running" : starting ? "Starting..." : "Stopped", C(TEXT));
    char s[96];
    if (g_st.running)
        snprintf(s, sizeof(s), "v%s \xC2\xB7 %d cm/turn \xC2\xB7 %d devices", g_st.version.c_str(), g_set.v[S_CM360],
                 count_devs("keyboard") + count_devs("mouse"));
    else
        snprintf(s, sizeof(s), "Keyboard and mouse belong to the PS4");
    text_at(REG, 16, 54, y + 66, s, C(MUTED));
}

void header(const char *title, const char *sub, float top = 48) {
    text(BOLD, 54, MX, top + 52, title, C(TEXT));
    if (sub)
        text(REG, 21, MX, top + 92, sub, C(MUTED));
}

void footer_line() { rect(MX, 996, MW, 1, C(BORDER)); }

void toasts() {
    float y = 970;
    for (auto it = g_toasts.rbegin(); it != g_toasts.rend(); ++it) {
        const float w = std::min(760.0f, text_w(REG, 19, it->text.c_str()) + 56);
        const float x = 1848 - w;
        y -= 64;
        panel(x, y, w, 54, 14, 0x1F2630, it->warn ? 0x6B4A1E : 0x2E3947);
        circle(x + 22, y + 27, 5, C(it->warn ? AMBER : ACCENT));
        text_at(REG, 19, x + 38, y + 27, it->text.c_str(), C(TEXT));
    }
}

// ---- Home ----
enum { ID_START = 1, ID_STOP, ID_RESTART, ID_CM_MINUS, ID_CM_PLUS };

void home() {
    header("Keyboard & mouse", "A USB keyboard and mouse become a DualShock 4 for the whole PS4, PS button included.", 56);
    // the converter
    const float cy = 180, ch = 160;
    panel(MX, cy, MW, ch, 24, PANEL, BORDER);
    const bool starting = !g_st.running && g_now < g_startingUntil, stopping = g_st.running && g_now < g_stoppingUntil;
    const uint32_t dot = g_st.running ? ACCENT : starting ? ACCENT_HI : AMBER;
    circle(MX + 84, cy + 80, 44, C(g_st.running || starting ? CHIP_ON : 0x3A2418));
    circle(MX + 84, cy + 80, 17, C(dot));
    const char *title = g_st.running ? (stopping ? "Stopping..." : "Converter running") : starting ? "Starting..." : "Converter stopped";
    text(BOLD, 38, MX + 168, cy + 72, title, C(TEXT));
    char line1[160];
    if (g_st.running)
        snprintf(line1, sizeof(line1), "v%s \xC2\xB7 %d keyboard, %d mouse \xC2\xB7 %s", g_st.version.c_str(),
                 count_devs("keyboard"), count_devs("mouse"),
                 g_set.v[S_TURNOFF] ? "DualShock 4 turned off" : "DualShock 4 left on");
    else if (starting)
        snprintf(line1, sizeof(line1), "Sent to GoldHEN. It takes the keyboard and mouse and turns your DualShock 4 off.");
    else
        snprintf(line1, sizeof(line1), "Starting sends the converter to GoldHEN on this console and turns your DualShock 4 off.");
    text(REG, 20, MX + 168, cy + 112, line1, C(MUTED));
    const float by = cy + (ch - 64) / 2;
    if (g_st.running) {
        if (button(ID_STOP, MX + MW - 40 - 260, by, 260, 64, "Stop converter", true, &imStop))
            stop_converter(false);
        if (button(ID_RESTART, MX + MW - 40 - 260 - 16 - 180, by, 180, 64, "Restart", false, &imRestart))
            stop_converter(true);
    } else if (button(ID_START, MX + MW - 40 - 300, cy + (ch - 72) / 2, 300, 72, "Start converter", true, &imPlay, 23)) {
        if (!starting)
            start_converter();
    }

    // devices
    const float dy = 368, dh = 186, dw = (MW - 48) / 3;
    struct Card {
        const Image *icon;
        const char *title;
        std::string detail, pill;
        bool on;
    } cards[3];
    auto dev_line = [&](const char *kind) {
        for (auto &d : g_st.devs)
            if (d.running && d.kind == kind) {
                char s[64];
                snprintf(s, sizeof(s), "%s \xC2\xB7 USB %04x:%04x", vendor(d.vid), d.vid, d.pid);
                return std::string(s);
            }
        return std::string(g_st.running ? "None found. Plug one into the PS4." : "Taken when the converter starts");
    };
    cards[0] = {&imCardKb, "Keyboard", dev_line("keyboard"), count_devs("keyboard") ? "In use" : "Not in use", count_devs("keyboard") > 0};
    cards[1] = {&imCardMouse, "Mouse", dev_line("mouse"), count_devs("mouse") ? "In use" : "Not in use", count_devs("mouse") > 0};
    if (g_st.running && g_st.mouseGiven)
        cards[1] = {&imCardMouse, "Mouse", game_title(g_st.mouseGame) + " reads the mouse itself; the keyboard stays a controller.",
                    "With " + game_title(g_st.mouseGame), true};
    const bool dsOff = g_st.running && g_set.v[S_TURNOFF];
    cards[2] = {&imCardPad, "DualShock 4",
                g_set.v[S_TURNOFF] ? "Turned off at start, so games read the keyboard and mouse."
                                   : "Left on: turn it off in Devices so games read the keyboard.",
                dsOff ? "Off" : "On", false};
    for (int i = 0; i < 3; i++) {
        const float x = MX + i * (dw + 24);
        panel(x, dy, dw, dh, 20, PANEL, BORDER);
        draw_tint(*cards[i].icon, x + 30, dy + 28, C(SOFT));
        pill(x + dw - 30, dy + 48, cards[i].pill.c_str(), cards[i].on ? CHIP_ON : 0x2A2F37, cards[i].on ? ACCENT_HI : 0xC9D2DB);
        text(BOLD, 25, x + 30, dy + 112, cards[i].title, C(TEXT));
        wrap(REG, 18, x + 30, dy + 142, dw - 60, 24, cards[i].detail.c_str(), C(MUTED), 2);
    }

    // mouse speed and hotkeys
    const float ry = 578, rh = 210, w1 = (MW - 24) / 2.4f, w2 = MW - 24 - w1;
    panel(MX, ry, w1, rh, 20, PANEL, BORDER);
    text(REG, 20, MX + 30, ry + 46, "Mouse", C(MUTED));
    if (button(ID_CM_MINUS, MX + 30, ry + 92, 64, 64, "-", false, nullptr, 30) || (g_focus == ID_CM_MINUS && repeat(P_CROSS) && !pressed(P_CROSS))) {
        g_set.v[S_CM360] = std::min(300, g_set.v[S_CM360] + 1);
        changed();
    }
    if (button(ID_CM_PLUS, MX + w1 - 94, ry + 92, 64, 64, "+", false, nullptr, 30) || (g_focus == ID_CM_PLUS && repeat(P_CROSS) && !pressed(P_CROSS))) {
        g_set.v[S_CM360] = std::max(1, g_set.v[S_CM360] - 1);
        changed();
    }
    char v[32];
    snprintf(v, sizeof(v), "%d cm", g_set.v[S_CM360]);
    text_at(BOLD, 52, MX + w1 / 2, ry + 116, v, C(TEXT), CENTER);
    text_at(REG, 16, MX + w1 / 2, ry + 160, "of mouse per full turn \xC2\xB7 + turns faster", C(MUTED), CENTER);

    const float hx = MX + w1 + 24;
    panel(hx, ry, w2, rh, 20, PANEL, BORDER);
    text(REG, 20, hx + 30, ry + 46, "Hotkeys while it runs", C(MUTED));
    struct HK {
        const char *keys, *what;
    } hk[6] = {{"Ctrl Alt End", "Stop"},
               {nullptr, "PS button"},
               {"Alt PgUp/PgDn", "Mouse faster / slower"},
               {"Alt Delete", "Controllers off"},
               {"Alt T", "Turn test (in a game)"},
               {"Alt M", "Mouse to the game"}};
    std::string ps = g_set.bind[T_PS][0] ? input_name(g_set.bind[T_PS][0]) : std::string("none");
    for (int i = 0; i < 6; i++) {
        const float x = hx + 30 + (i % 2) * (w2 - 60) / 2, y = ry + 74 + (i / 2) * 44;
        const float w = keycap(x, y, 36, hk[i].keys ? hk[i].keys : ps.c_str(), 16, false, false, MONO, 10);
        text_at(REG, 19, x + w + 14, y + 17, hk[i].what, C(TEXT));
    }

    footer_line();
    float x = MX;
    hint_glyph(x, 1038, 1, "Select");
    hint_keys(x, 1038, "L1", "R1", "Switch screen");
    text_at(REG, 17, MX + MW, 1038, "Settings live in /data/goldinput/config.ini", C(DIM), RIGHT);
}

// ---- Bindings ----
enum { ID_RESET_ALL = 20, ID_CHIP = 100, ID_GROUP = 200, ID_DLG = 500, ID_PICK = 1000, ID_PICK_MOUSE = 1400 };

struct Chip {
    int id;     // ID_CHIP + target, or ID_GROUP + group
    int side;   // 0 left, 1 right, 2 on the pad (small)
    float ax, ay;  // the leader's anchor (photo)
    float cy;      // the chip's centre (container y); on-pad: top
    float px;      // on-pad: centre x (photo)
    const char *label;
};
const Chip CHIPS[] = {
    {ID_CHIP + T_L2, 0, 300, 302, 20, 0, "L2"},
    {ID_CHIP + T_L1, 0, 262, 330, 70, 0, "L1"},
    {ID_GROUP + 0, 0, 201, 566, 179, 0, "D-pad"},
    {ID_GROUP + 1, 0, 396, 764, 320, 0, "Left stick"},
    {ID_CHIP + T_L3, 0, 434, 856, 400, 0, "L3"},
    {ID_CHIP + T_R2, 1, 1197, 302, 20, 0, "R2"},
    {ID_CHIP + T_R1, 1, 1235, 330, 70, 0, "R1"},
    {ID_CHIP + T_TRIANGLE, 1, 1238, 460, 116, 0, "Triangle"},
    {ID_CHIP + T_CIRCLE, 1, 1343, 566, 179, 0, "Circle"},
    {ID_CHIP + T_SQUARE, 1, 1120, 599, 246, 0, "Square"},
    {ID_CHIP + T_CROSS, 1, 1238, 672, 306, 0, "Cross"},
    {-1, 1, 1101, 764, 370, 0, "Right stick"},
    {ID_CHIP + T_R3, 1, 1063, 856, 430, 0, "R3"},
    {ID_CHIP + T_SHARE, 2, 0, 0, 30, 463, "Share"},
    {ID_CHIP + T_OPTIONS, 2, 0, 0, 30, 1034, "Options"},
    {ID_CHIP + T_SELECT, 2, 0, 0, 96, 595.5f, "Select"},
    {ID_CHIP + T_TOUCHPAD, 2, 0, 0, 96, 748.5f, "Click"},
    {ID_CHIP + T_START, 2, 0, 0, 96, 901.5f, "Start"},
    {ID_CHIP + T_PS, 3, CXP, 799, 455, CXP, "PS"},
};

std::string chip_text(int id) {
    if (id >= ID_GROUP)
        return group_text(id - ID_GROUP);
    const std::string s = binds_text(id - ID_CHIP);
    return s;
}

void fit(std::string &s, Font f, float size, float maxw) {
    if (text_w(f, size, s.c_str()) <= maxw)
        return;
    while (!s.empty() && text_w(f, size, (s + "...").c_str()) > maxw)
        s.pop_back();
    s += "...";
}

void bindings() {
    header("Bindings", "Pick a button, then press the key or mouse button you want for it. Changes apply within a second.");
    if (button(ID_RESET_ALL, MX + MW - 300, 66, 300, 56, "Reset buttons to default", false, nullptr, 19)) {
        Settings d;
        default_settings(&d);
        std::memcpy(g_set.bind, d.bind, sizeof(g_set.bind));
        changed();
        toast("Buttons back to their defaults");
    }
    const float bx = MX, by = 172;
    const Geo g{bx + 718 - CXP * 0.655f, by + 2 - 296 * 0.655f, 0.655f};
    ds4_art(g, imDs4Bind, imCapBind);
    // which chip is focused (for the leader and the picture)
    int focusT = -1, focusG = -1;
    if (g_focus >= ID_GROUP && g_focus < ID_GROUP + 2)
        focusG = g_focus - ID_GROUP;
    else if (g_focus >= ID_CHIP && g_focus < ID_CHIP + T_COUNT)
        focusT = g_focus - ID_CHIP;
    if (g_register) {
        if (focusT >= 0)
            ds4_light(g, focusT, false);
        if (focusG == 0)
            for (int t : GROUP_T[0])
                ds4_light(g, t, false);
        if (focusG == 1)
            ds4_light(g, T_SUP, false);
    }
    // leaders under the chips
    for (const Chip &c : CHIPS) {
        if (c.side == 2)
            continue;
        const bool hi = c.id >= 0 && c.id == g_focus && g_register;
        const float x1 = g.X(c.ax), y1 = g.Y(c.ay);
        const float x2 = c.side == 0 ? bx + 234 : c.side == 1 ? bx + 1202 : x1, y2 = by + c.cy;
        line(x1, y1, x2, y2, 5, C(BG, 210));
        line(x1, y1, x2, y2, hi ? 2.2f : 1.6f, C(hi ? ACCENT : DIM));
        circle(x1, y1, 5.5f, C(BG));
        circle(x1, y1, 4.2f, C(hi ? ACCENT : 0xC9D2DB));
    }
    for (const Chip &c : CHIPS) {
        std::string keys = c.id < 0 ? "Mouse" : chip_text(c.id);
        const bool none = keys.empty();
        if (none)
            keys = "none";
        int face = 0;
        if (c.id >= ID_CHIP && c.id < ID_CHIP + T_COUNT)
            face = face_of(c.id - ID_CHIP);
        const uint32_t labelCol = face ? FACE_COL[face] : MUTED;
        if (c.side == 0 || c.side == 1) {
            fit(keys, MONO, 17, 228 - text_w(BOLD, 16, c.label) - 10 - 24);
            const float kw = text_w(MONO, 17, keys.c_str()) + 24, y = by + c.cy - 20;
            float kx, lx;
            if (c.side == 0) {
                kx = bx + 228 - kw;
                lx = kx - 10 - text_w(BOLD, 16, c.label);
            } else {
                lx = bx + 1208;
                kx = lx + text_w(BOLD, 16, c.label) + 10;
            }
            text_at(BOLD, 16, lx, by + c.cy, c.label, C(labelCol));
            const bool f = c.id >= 0 && item(c.id, kx, y, kw, 40);
            keycap(kx, y, 40, keys.c_str(), 17, f, none && c.id >= 0);
            if (f)
                focus_ring(kx, y, kw, 40, 9);
        } else {
            // on the pad: small chips (PS: under the pad, bigger)
            const bool big = c.side == 3;
            const float size = big ? 17 : 13, h = big ? 40 : 28;
            fit(keys, MONO, size, big ? 160 : 96);
            const float kw = text_w(MONO, size, keys.c_str()) + (big ? 24 : 14);
            const float cx = g.X(c.px), y = by + c.cy;
            float kx = cx - kw / 2, ky = y;
            if (big) {
                const float lw = text_w(BOLD, 16, c.label);
                kx = cx - (lw + 10 + kw) / 2 + lw + 10;
                text_at(BOLD, 16, kx - 10 - lw, y + h / 2, c.label, C(MUTED));
            } else if (c.cy > 60) {
                text_at(BOLD, 13, cx, y - 2, c.label, C(0xC9D2DB), CENTER);
                ky = y + 8;
            } else {
                text_at(BOLD, 13, cx, y - 2, c.label, C(MUTED), CENTER);
                ky = y + 8;
            }
            const bool f = item(c.id, kx, ky, kw, h);
            keycap(kx, ky, h, keys.c_str(), size, f, none, MONO, big ? 12 : 7);
            if (f)
                focus_ring(kx, ky, kw, h, 7);
        }
    }

    // the selected button
    const float py = 812, ph = 104;
    panel(MX, py, MW, ph, 20, PANEL, BORDER);
    int sel = focusT, grp = focusG;
    if (sel < 0 && grp < 0) {
        text_at(REG, 20, MX + 30, py + ph / 2, "Choose a button on the controller.", C(MUTED));
    } else {
        float x = MX + 30;
        const int face = sel >= 0 ? face_of(sel) : 0;
        if (face) {
            draw(imGlyph56[face], x, py + ph / 2 - 28);
        } else {
            rrect(x, py + ph / 2 - 28, 56, 56, 14, C(BTN));
            const char *s = sel >= 0 ? T_SHORT[sel] : grp == 0 ? "D" : "LS";
            text_at(BOLD, 18, x + 28, py + ph / 2, s, C(TEXT), CENTER);
        }
        x += 74;
        text(BOLD, 28, x, py + 46, sel >= 0 ? T_NAME[sel] : GROUP_NAME[grp], C(TEXT));
        text(REG, 16, x, py + 74, sel >= 0 ? "Up to 4 inputs" : "Up, down, left, right", C(MUTED));
        x += 250;
        if (sel >= 0) {
            const int n = nbinds(sel);
            if (!n)
                keycap(x, py + ph / 2 - 24, 48, "none", 19, false, true);
            for (int i = 0; i < n; i++)
                x += keycap(x, py + ph / 2 - 24, 48, input_name(g_set.bind[sel][i]).c_str(), 19, i == 0) + 12;
        } else {
            const char *arrows[4] = {"\xE2\x86\x91", "\xE2\x86\x93", "\xE2\x86\x90", "\xE2\x86\x92"};
            for (int i = 0; i < 4; i++) {
                const int t = GROUP_T[grp][i];
                x = text_at(BOLD, 22, x, py + ph / 2, arrows[i], C(ACCENT)) + 8;
                std::string b = binds_text(t);
                if (b.empty())
                    b = "none";
                fit(b, MONO, 17, 190);
                x += keycap(x, py + ph / 2 - 20, 40, b.c_str(), 17, false, b == "none") + 22;
            }
        }
    }

    footer_line();
    float x = MX;
    hint_glyph(x, 1038, 1, "Rebind");
    hint_glyph(x, 1038, 4, "Add input");
    hint_glyph(x, 1038, 3, "Clear");
    hint_keys(x, 1038, "OPTIONS", nullptr, "Default");
    hint_glyph(x, 1038, 2, "Back");
    hint_keys(x, 1038, "L1", "R1", "Switch screen");

    // the actions on the focused chip
    if (g_register && (sel >= 0 || grp >= 0)) {
        const int target = sel >= 0 ? sel : -(grp + 1);
        if (pressed(P_CROSS))
            rb_open(target, false);
        else if (pressed(P_SQUARE))
            rb_open(target, true);
        else if (pressed(P_TRI) || pressed(P_OPTIONS)) {
            const bool clearIt = pressed(P_TRI);
            Settings d;
            default_settings(&d);
            auto one = [&](int t) {
                for (int i = 0; i < MAX_BIND; i++)
                    g_set.bind[t][i] = clearIt ? 0 : d.bind[t][i];
            };
            if (sel >= 0)
                one(sel);
            else
                for (int t : GROUP_T[grp])
                    one(t);
            changed();
            toast(std::string(sel >= 0 ? T_NAME[sel] : GROUP_NAME[grp]) + (clearIt ? " cleared" : " back to default"));
        }
    }
}

void rebind_dialog() {
    rect(0, 0, W, H, C(0x000000, 150));
    const bool picker = g_rb.phase == 3;
    const float w = picker ? 1500 : 820, h = picker ? 640 : 470;
    const float x = (W - w) / 2, y = picker ? 170 : (H - h) / 2;
    panel(x, y, w, h, 24, PANEL, 0x2E3947, 1.5f);
    const int t = rb_target();
    const int face = face_of(t);
    if (face)
        draw(imGlyph56[face], x + 36, y + 30);
    else {
        rrect(x + 36, y + 30, 56, 56, 14, C(BTN));
        text_at(BOLD, 18, x + 64, y + 58, T_SHORT[t], C(TEXT), CENTER);
    }
    text(REG, 17, x + 110, y + 50, g_rb.add ? "Add an input" : "Rebind", C(MUTED));
    text(BOLD, 34, x + 110, y + 86, rb_title().c_str(), C(TEXT));
    std::string now = binds_text(t);
    if (now.empty())
        now = "none";
    fit(now, MONO, 17, 300);
    {
        const float kw = text_w(MONO, 17, now.c_str()) + 24;
        text_at(REG, 17, x + w - 36 - kw - 12, y + 58, "Now", C(MUTED), RIGHT);
        keycap(x + w - 36 - kw, y + 38, 40, now.c_str(), 17, false, now == "none");
    }
    rect(x + 36, y + 112, w - 72, 1, C(BORDER));

    if (g_rb.phase == 0) {
        const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(g_now) * 4);
        circle(x + w / 2, y + 190, 46 + pulse * 6, C(ACCENT, 40));
        circle(x + w / 2, y + 190, 40, C(CHIP_ON));
        draw_tint(imCardKb, x + w / 2 - 20, y + 170, C(ACCENT));
        text_at(BOLD, 30, x + w / 2, y + 272, "Press a key or mouse button", C(TEXT), CENTER);
        text_at(REG, 19, x + w / 2, y + 310, "It goes here instead of to the game. Esc cancels.", C(MUTED), CENTER);
        char s[64];
        snprintf(s, sizeof(s), "Waiting %d s more", std::max(0, 20 - static_cast<int>(g_now - g_rb.asked)));
        text_at(REG, 16, x + w / 2, y + 380, s, C(DIM), CENTER);
    } else if (g_rb.phase == 1) {
        text_at(REG, 19, x + w / 2, y + 156, "Got it", C(MUTED), CENTER);
        const int code = g_rb.either ? modifier_either(g_rb.code) : g_rb.code;
        const std::string nm = input_name(code);
        const float kw = text_w(MONO, 30, nm.c_str()) + 40;
        keycap(x + w / 2 - kw / 2, y + 180, 64, nm.c_str(), 30, true, false, MONO, 20);
        float bxx = x + 36;
        if (modifier_either(g_rb.code)) {
            char lab[48];
            snprintf(lab, sizeof(lab), g_rb.either ? "Only this side" : "Either side");
            if (button(ID_DLG + 3, bxx, y + h - 112, 200, 60, lab, false, nullptr, 19))
                g_rb.either = !g_rb.either;
        }
        const float bw = 230;
        if (button(ID_DLG + 1, x + w - 36 - bw, y + h - 112, bw, 60, g_rb.add ? "Add" : "Replace", true, nullptr, 19))
            rb_apply(code);
        else if (button(ID_DLG + 2, x + w - 36 - bw - 16 - 160, y + h - 112, 160, 60, "Try again", false, nullptr, 19))
            rb_listen();
        if (g_focus < ID_DLG)
            g_focus = ID_DLG + 1;
    } else if (g_rb.phase == 2) {
        text_at(BOLD, 28, x + w / 2, y + 210, "Nothing was pressed", C(TEXT), CENTER);
        text_at(REG, 19, x + w / 2, y + 250, "The converter waited 20 seconds.", C(MUTED), CENTER);
        if (button(ID_DLG + 2, x + w - 36 - 200, y + h - 112, 200, 60, "Try again", true, nullptr, 19))
            rb_listen();
        if (g_focus < ID_DLG)
            g_focus = ID_DLG + 2;
    } else {
        // the keyboard picture as a picker (the converter isn't running)
        text(REG, 19, x + 36, y + 150, "The converter isn't running, so pick the key on the keyboard.", C(MUTED));
        const float u = 52, kx = x + 36, ky = y + 176;
        keyboard(kx, ky, u, ID_PICK, nullptr);
        // mouse buttons and the wheel
        const float mx0 = kx + KB_W * u + 30;
        const int codes[10] = {C_MOUSE1, C_MOUSE1 + 1, C_MOUSE1 + 2, C_MOUSE1 + 3, C_MOUSE1 + 4,
                               C_MOUSE6, C_MOUSE6 + 1, C_MOUSE6 + 2, C_WHEELUP, C_WHEELDOWN};
        for (int i = 0; i < 10; i++) {
            const float bx = mx0 + (i % 2) * 104, byy = ky + (i / 2) * 64;
            const std::string nm = input_name(codes[i]);
            const bool f = item(ID_PICK_MOUSE + i, bx, byy, 96, 52);
            panel(bx, byy, 96, 52, 10, f ? 0x26303C : BTN, BTN_LINE);
            text_at(BOLD, 14, bx + 48, byy + 26, nm.c_str(), C(TEXT), CENTER);
            if (f)
                focus_ring(bx, byy, 96, 52, 10);
            if (act(ID_PICK_MOUSE + i)) {
                rb_apply(codes[i]);
                return;
            }
        }
        for (int i = 0; i < NKEYS; i++)
            if (act(ID_PICK + i)) {
                rb_apply(KEYS[i].code);
                return;
            }
        if (g_focus < ID_PICK)
            g_focus = ID_PICK + 0;
    }
    // hints
    float hx = x + 36;
    const float hy = y + h - 30;
    if (g_rb.phase == 0)
        text(REG, 16, hx, hy + 6, "Ctrl+Alt+End and the Alt hotkeys stay fixed and can't be bound.", C(DIM));
    else if (g_rb.phase == 3) {
        hint_glyph(hx, hy, 1, "Pick");
        hint_glyph(hx, hy, 2, "Cancel");
    } else {
        hx = x + w / 2 - 60;
        hint_glyph(hx, y + h - 30, 2, "Cancel");
    }
    if (g_rb.phase != 0 && pressed(P_CIRCLE)) {
        rb_close();
        return;
    }
}

// ---- Mouse ----
enum { ID_ROW = 300 };
struct Row {
    int param;
    const char *label, *unit;
    int lo, hi, step;
};
const Row ROWS[] = {
    {S_CM360, "Sensitivity", "cm of mouse per full turn", 1, 100, 1},
    {S_MOUSEDPI, "Mouse DPI", "your mouse's own DPI, not a speed", 100, 32000, 50},
    {S_VERTICAL, "Up / down speed", "% of left / right", 10, 400, 5},
    {S_SMOOTH, "Smoothing", "ms to follow the mouse", 4, 100, 1},
    {S_CARRY, "Catch-up", "ms for fast flicks", 0, 2000, 25},
    {S_DEADZONE, "Dead zone", "% the game ignores", 0, 90, 1},
    {S_SQUARE, "Dead zone per axis", "for games that snap to 8 directions", 0, 1, 1},
    {S_FPS, "Game frame rate", "fps the game runs at (30 or 60)", 30, 60, 30},
    {S_WHEEL, "Wheel step", "ms a wheel click holds", 10, 1000, 5},
    {S_MOUSE2GAME, "Mouse to every game", "Terraria gets it anyway (Alt+M)", 0, 1, 1},
};
constexpr int NROWS = sizeof(ROWS) / sizeof(ROWS[0]);

void slider_rows(float x, float y, float w) {
    for (int i = 0; i < NROWS; i++) {
        const Row &r = ROWS[i];
        const float ry = y + i * 67;
        const bool f = item(ID_ROW + i, x, ry, w, 60, true);
        if (f) {
            rrect(x - 14, ry - 6, w + 28, 68, 14, C(0x1B2430));
            rrect_line(x - 14, ry - 6, w + 28, 68, 14, 2, C(ACCENT));
            int dir = 0;
            if (repeat(P_LEFT))
                dir = -1;
            if (repeat(P_RIGHT))
                dir = 1;
            if ((r.param == S_SQUARE || r.param == S_MOUSE2GAME) && pressed(P_CROSS))
                dir = g_set.v[r.param] ? -1 : 1;
            if (dir) {
                int step = r.step;
                const double held = std::max(held_for(P_LEFT), held_for(P_RIGHT));
                if (held > 1.2)
                    step *= 10;
                else if (held > 0.6)
                    step *= 3;
                int v = g_set.v[r.param] + dir * step;
                if (r.param == S_FPS)
                    v = (v + 15) / 30 * 30;
                v = std::max(r.lo, std::min(r.hi, v));
                if (v != g_set.v[r.param]) {
                    g_set.v[r.param] = v;
                    changed();
                }
            }
        }
        text(BOLD, 20, x, ry + 24, r.label, C(TEXT));
        char v[32];
        if (r.param == S_SQUARE || r.param == S_MOUSE2GAME)
            snprintf(v, sizeof(v), "%s", g_set.v[r.param] ? "On" : "Off");
        else
            snprintf(v, sizeof(v), "%d", g_set.v[r.param]);
        text_at(BOLD, 22, x + w, ry + 16, v, C(f ? ACCENT_HI : TEXT), RIGHT);
        text(REG, 14, x, ry + 46, r.unit, C(DIM));
        if (r.param == S_SQUARE || r.param == S_MOUSE2GAME) {
            const bool on = g_set.v[r.param] != 0;
            const float tx = x + w - 64;
            rrect(tx, ry + 30, 64, 30, 15, C(on ? ACCENT : 0x2A323D));
            circle(on ? tx + 49 : tx + 15, ry + 45, 11, C(on ? ON_ACCENT : SOFT));
        } else {
            const float tx = x + w * 0.45f, tw2 = w * 0.55f, t = static_cast<float>(g_set.v[r.param] - r.lo) / (r.hi - r.lo);
            const float tt = std::max(0.0f, std::min(1.0f, t));
            rrect(tx, ry + 42, tw2, 6, 3, C(0x2A323D));
            rrect(tx, ry + 42, std::max(6.0f, tw2 * tt), 6, 3, C(ACCENT));
            circle(tx + tw2 * tt, ry + 45, f ? 11 : 8, C(f ? TEXT : ACCENT_HI));
        }
    }
}

// the push the game reads from a stick byte
float byte_push(uint8_t b) {
    const float v = (static_cast<int>(b) - 128) / 127.5f;
    return v < -1 ? -1 : v > 1 ? 1 : v;
}

// the view's turn rate (degrees / s, x and y) for a stick position, as the settings model the game
void view_rate(float px, float py, float &vx, float &vy) {
    if (g_set.v[S_SQUARE]) {
        vx = (px < 0 ? -1 : 1) * gi_rate_for_push(&g_set, std::fabs(px));
        vy = (py < 0 ? -1 : 1) * gi_rate_for_push(&g_set, std::fabs(py));
    } else {
        const float m = std::sqrt(px * px + py * py);
        const float r = m > 0 ? gi_rate_for_push(&g_set, std::min(1.0f, m)) : 0;
        vx = m > 0 ? px / m * r : 0;
        vy = m > 0 ? py / m * r : 0;
    }
}

void mouse_check(float x, float y, float w) {
    const float h = 470;
    panel(x, y, w, h, 20, PANEL, BORDER);
    text(BOLD, 22, x + 24, y + 40, "Mouse check", C(TEXT));
    text(REG, 16, x + 24, y + 66, "Move the mouse: the view's path should match yours, and the stick should point anywhere.", C(MUTED));
    const float bw = (w - 48 - 2 * 20) / 3, by = y + 92, bh = h - 92 - 62;
    const char *titles[3] = {"Your mouse", "Right stick (sent)", "View (estimate)"};
    for (int i = 0; i < 3; i++) {
        const float bx = x + 24 + i * (bw + 20);
        rrect(bx, by, bw, bh, 14, C(0x10151C));
        rrect_line(bx, by, bw, bh, 14, 1, C(BORDER));
        text(BOLD, 15, bx + 14, by + 26, titles[i], C(SOFT));
    }
    const bool live = stream_live() && !g_st.mouseGiven;
    if (!live) {
        const std::string given = game_title(g_st.mouseGame) + " has the mouse";
        const char *msg = !g_st.running ? "Start the converter to see this"
                          : g_st.mouseGiven ? given.c_str() : "Waiting for the converter...";
        for (int i = 0; i < 3; i++)
            text_at(REG, 16, x + 24 + i * (bw + 20) + bw / 2, by + bh / 2, msg, C(DIM), CENTER);
    }
    const float degPerCount = 360.0f * 2.54f / (std::max(1, g_set.v[S_CM360]) * static_cast<float>(std::max(100, g_set.v[S_MOUSEDPI])));
    // paths, newest last, in mouse counts (the view converted back with degPerCount)
    std::vector<float> mxs, mys, vxs, vys;
    float mx = 0, my = 0, vx = 0, vy = 0;
    double prevT = -1;
    for (const Sample &s : g_hist) {
        const float dt = prevT < 0 ? 0.016f : static_cast<float>(std::min(0.05, s.t - prevT));
        prevT = s.t;
        mx += s.mx;
        my += s.my;
        float rx, ry;
        view_rate(byte_push(s.rx), byte_push(s.ry), rx, ry);
        vx += rx * dt / degPerCount;
        vy += ry * dt / degPerCount;
        mxs.push_back(mx);
        mys.push_back(my);
        vxs.push_back(vx);
        vys.push_back(vy);
    }
    // one scale for both paths, eased
    float ext = 1;
    for (size_t i = 0; i < mxs.size(); i++) {
        ext = std::max({ext, std::fabs(mxs[i] - mx), std::fabs(mys[i] - my), std::fabs(vxs[i] - vx), std::fabs(vys[i] - vy)});
    }
    const float want = std::min(2.0f, (bw * 0.42f) / ext);
    g_checkScale += (want - g_checkScale) * (want < g_checkScale ? 0.5f : 0.08f);
    auto path = [&](float bx, const std::vector<float> &xs, const std::vector<float> &ys, float ex, float ey, uint32_t col) {
        clip(bx + 2, by + 34, bw - 4, bh - 36);
        const float cx = bx + bw / 2, cy = by + bh / 2 + 14;
        line(cx - 8, cy, cx + 8, cy, 1, C(BORDER));
        line(cx, cy - 8, cx, cy + 8, 1, C(BORDER));
        const size_t n = xs.size();
        for (size_t i = 1; i < n; i++) {
            const float a = static_cast<float>(i) / n;
            line(cx + (xs[i - 1] - ex) * g_checkScale, cy + (ys[i - 1] - ey) * g_checkScale, cx + (xs[i] - ex) * g_checkScale,
                 cy + (ys[i] - ey) * g_checkScale, 2.5f, C(col, static_cast<int>(40 + 215 * a)));
        }
        circle(cx, cy, 5, C(TEXT));
        unclip();
    };
    if (live) {
        path(x + 24, mxs, mys, mx, my, ACCENT);
        path(x + 24 + 2 * (bw + 20), vxs, vys, vx, vy, 0x39C9A6);
        // the stick: its circle, the dead zone, the last half second
        const float sx = x + 24 + bw + 20, cx = sx + bw / 2, cy = by + bh / 2 + 14, R = bw * 0.36f;
        const float dz = g_set.v[S_DEADZONE] / 100.0f;
        ring(cx, cy, R, 1.5f, C(BTN_LINE));
        if (g_set.v[S_SQUARE]) {
            rect(cx - R, cy - R * dz, 2 * R, 2 * R * dz, C(0x1F2630, 200));
            rect(cx - R * dz, cy - R, 2 * R * dz, 2 * R, C(0x1F2630, 200));
        } else {
            circle(cx, cy, R * dz, C(0x1F2630, 220));
        }
        const size_t n = g_hist.size();
        size_t i0 = 0;
        while (i0 < n && g_now - g_hist[i0].t > 0.5)
            i0++;
        for (size_t i = i0; i < n; i++) {
            const float a = static_cast<float>(i - i0 + 1) / (n - i0);
            circle(cx + byte_push(g_hist[i].rx) * R, cy + byte_push(g_hist[i].ry) * R, 3, C(AMBER, static_cast<int>(60 + 150 * a)));
        }
        const float px = byte_push(g_pk.rx), py = byte_push(g_pk.ry);
        line(cx, cy, cx + px * R, cy + py * R, 2.5f, C(AMBER));
        circle(cx + px * R, cy + py * R, 7, C(AMBER));
        // numbers: over the last 100 ms
        float cnt = 0, span = 0;
        for (size_t i = n; i-- > 0 && g_now - g_hist[i].t < 0.1;) {
            cnt += std::sqrt(g_hist[i].mx * g_hist[i].mx + g_hist[i].my * g_hist[i].my);
            span = static_cast<float>(g_now - g_hist[i].t);
        }
        span = std::max(span, 0.05f);
        const float cms = cnt / span / std::max(100, g_set.v[S_MOUSEDPI]) * 2.54f;
        float rx, ry;
        view_rate(px, py, rx, ry);
        char s[160];
        snprintf(s, sizeof(s), "Mouse %.1f cm/s     Stick %d %%     View %d\xC2\xB0/s of %d     Paths %s", cms,
                 static_cast<int>(std::sqrt(px * px + py * py) * 100 + 0.5f), static_cast<int>(std::sqrt(rx * rx + ry * ry) + 0.5f),
                 static_cast<int>(gi_top_rate(&g_set) + 0.5f), "last 3 s");
        text(REG, 17, x + 24, y + h - 22, s, C(SOFT));
    }
}

void curve_chart(float x, float y, float w, float h) {
    panel(x, y, w, h, 20, PANEL, BORDER);
    text(BOLD, 22, x + 24, y + 40, "The game's stick", C(TEXT));
    const float top = gi_top_rate(&g_set);
    const bool measured = !(g_set.nturn == 1 && g_set.turnPct[0] == 100 && g_set.turnRate[0] == 360);
    char s[160];
    if (g_st.running && g_st.turnTest)
        snprintf(s, sizeof(s), "Turn test running. Follow the notifications in the game; Esc stops it.");
    else if (measured)
        snprintf(s, sizeof(s), "From the turn test: moves from %d %%, %d\xC2\xB0/s at full push.", g_set.v[S_DEADZONE], static_cast<int>(top + 0.5f));
    else
        snprintf(s, sizeof(s), "Not measured yet: a guess of %d\xC2\xB0/s. Run the turn test in each game.", static_cast<int>(top + 0.5f));
    text(REG, 16, x + 24, y + 66, s, C(measured ? MUTED : AMBER));
    const float gx = x + 70, gy = y + 92, gw = w - 330, gh = h - 136;
    const float dz = g_set.v[S_DEADZONE] / 100.0f, ymax = top * 1.15f;
    rect(gx, gy, gw * dz, gh, C(0x1F2630));
    line(gx, gy + gh, gx + gw, gy + gh, 1.5f, C(BTN_LINE));
    line(gx, gy, gx, gy + gh, 1.5f, C(BTN_LINE));
    float px0 = gx, py0 = gy + gh;
    for (int i = 1; i <= 120; i++) {
        const float p = i / 120.0f, r = gi_rate_for_push(&g_set, p);
        const float px = gx + gw * p, py = gy + gh - gh * r / ymax;
        line(px0, py0, px, py, 2.5f, C(ACCENT));
        px0 = px;
        py0 = py;
    }
    for (int i = 0; i < g_set.nturn; i++)
        if (measured)
            circle(gx + gw * g_set.turnPct[i] / 100.0f, gy + gh - gh * g_set.turnRate[i] / ymax, 6, C(AMBER));
    text_at(REG, 14, gx, gy + gh + 18, "0", C(DIM), CENTER);
    text_at(REG, 14, gx + gw, gy + gh + 18, "100 % push", C(DIM), CENTER);
    snprintf(s, sizeof(s), "%d\xC2\xB0/s", static_cast<int>(top + 0.5f));
    text_at(REG, 14, gx - 10, gy + gh - gh * top / ymax, s, C(DIM), RIGHT);
    // the button
    const float bx = x + w - 240, by = y + 110;
    if (button(ID_ROW + 50, bx, by, 210, 60, "Run turn test", true, nullptr, 19)) {
        if (!g_st.running)
            toast("Start the converter first", true);
        else {
            command("turntest");
            toast("Turn test on: go to the game and follow the notifications. Space marks, Esc stops.", false, 7);
        }
    }
    wrap(REG, 15, bx, by + 92, 210, 21, "Or press Alt+T in the game. Set the game's own stick sensitivity to its highest first.", C(DIM), 5);
}

void mouse_screen() {
    header("Mouse", "Mouse movement turns the view the same angle every time, up to the game's top turn speed.");
    const float lx = MX, ly = 176, lw = 560;
    panel(lx, ly, lw, 806, 20, PANEL, BORDER);
    slider_rows(lx + 28, ly + 36, lw - 56);
    // under the rows: a note
    const float rx = MX + lw + 24, rw = MW - lw - 24;
    mouse_check(rx, ly, rw);
    curve_chart(rx, ly + 470 + 20, rw, 316);
    footer_line();
    float x = MX;
    hint_keys(x, 1038, "\xE2\x86\x91\xE2\x86\x93", nullptr, "Choose");
    hint_keys(x, 1038, "\xE2\x86\x90\xE2\x86\x92", nullptr, "Change");
    hint_glyph(x, 1038, 2, "Back");
    hint_keys(x, 1038, "L1", "R1", "Switch screen");
}

// ---- Tester ----
void tester() {
    header("Tester", nullptr);
    text(REG, 21, MX + 230, 100, "Press anything: it lights up, and so does what it drives.", C(MUTED));
    const bool live = stream_live();
    const GiTesterPacket *pk = live ? &g_pk : nullptr;
    // the controller: as the converter sends it
    const Geo g{396.9f, 178 - 296 * 0.42f, 0.42f};
    float lx = 0, ly = 0, rxs = 0, rys = 0;
    uint32_t b = 0;
    int touch = 0;
    uint8_t l2 = 0, r2 = 0;
    if (pk) {
        b = pk->buttons;
        lx = byte_push(pk->lx);
        ly = byte_push(pk->ly);
        rxs = byte_push(pk->rx);
        rys = byte_push(pk->ry);
        touch = pk->touch;
        l2 = pk->l2;
        r2 = pk->r2;
    }
    ds4_art(g, imDs4Test, imCapTest, lx, ly, rxs, rys);
    for (int t = 0; t < T_COUNT; t++)
        if (TARGETS[t].bit && (b & TARGETS[t].bit) && t != T_L2 && t != T_R2)
            ds4_light(g, t, true, lx, ly, rxs, rys);
    if (touch & 1)
        ds4_light(g, T_SELECT, true);
    if (touch & 2)
        ds4_light(g, T_START, true);
    if (touch & 4)
        ds4_light(g, T_TOUCHPAD, true);
    // triggers: bars beside the bumpers
    for (int side = 0; side < 2; side++) {
        const float v = (side ? r2 : l2) / 255.0f;
        const float x = side ? g.X(1395) : g.X(70), y = g.Y(300), hgt = 120 * g.s * 2;
        rrect(x, y, 16, hgt, 6, C(0x1F2630));
        if (v > 0)
            rrect(x, y + hgt * (1 - v), 16, hgt * v, 6, C(ACCENT));
        text_at(BOLD, 14, x + 8, y - 12, side ? "R2" : "L2", C(v > 0 ? ACCENT : MUTED), CENTER);
    }
    // the mouse
    mouse_pic(1108, 196, 150, 250, pk);
    // the last input
    const float px = 1330, py = 176, pw = MX + MW - px, ph = 382;
    panel(px, py, pw, ph, 20, PANEL, BORDER);
    text(REG, 17, px + 28, py + 40, "Last pressed", C(MUTED));
    if (!g_st.running) {
        wrap(BOLD, 26, px + 28, py + 100, pw - 56, 34, "Start the converter to test keys and the mouse.", C(TEXT), 3);
        wrap(REG, 17, px + 28, py + 210, pw - 56, 24, "The converter owns the keyboard and mouse; while this screen is open it tells the app what you press.", C(MUTED), 4);
    } else if (!live) {
        text(BOLD, 26, px + 28, py + 100, "Waiting for the converter...", C(TEXT));
    } else if (g_lastNew) {
        const std::string nm = input_name(g_lastNew);
        const float kw = text_w(MONO, 34, nm.c_str()) + 44;
        keycap(px + 28, py + 62, 72, nm.c_str(), 34, key_bit(g_pk, g_lastNew), false, MONO, 22);
        (void)kw;
        const std::vector<int> ts = targets_of(g_lastNew);
        float y = py + 180;
        if (ts.empty()) {
            text(REG, 19, px + 28, y, "Not bound to anything.", C(MUTED));
        } else {
            text(REG, 17, px + 28, y - 4, "Drives", C(MUTED));
            y += 30;
            for (size_t i = 0; i < ts.size() && i < 3; i++) {
                const int face = face_of(ts[i]);
                if (face)
                    draw(imGlyph30[face], px + 28, y - 15);
                else {
                    rrect(px + 28, y - 15, 30, 30, 8, C(BTN));
                    text_at(BOLD, 11, px + 43, y, T_SHORT[ts[i]], C(TEXT), CENTER);
                }
                text_at(BOLD, 21, px + 70, y, T_NAME[ts[i]], C(TEXT));
                y += 40;
            }
        }
        // held now
        std::string held;
        for (int c = 4; c < 256; c++)
            if (key_bit(g_pk, c)) {
                if (!held.empty())
                    held += "  ";
                held += input_name(c);
            }
        for (int i = 0; i < 8; i++)
            if ((g_pk.mouse >> i) & 1) {
                if (!held.empty())
                    held += "  ";
                held += input_name(i < 5 ? C_MOUSE1 + i : C_MOUSE6 + i - 5);
            }
        if (held.empty())
            held = "nothing";
        fit(held, MONO, 16, pw - 56 - 70);
        text(REG, 16, px + 28, py + ph - 26, "Held:", C(DIM));
        text(MONO, 16, px + 84, py + ph - 26, held.c_str(), C(SOFT));
    } else {
        text(BOLD, 26, px + 28, py + 100, "Press a key", C(TEXT));
    }
    // the keyboard
    const float u = 58, kx = MX + (MW - KB_W * u) / 2, ky = 600;
    keyboard(kx, ky, u, -1, pk);
    // leaving: hold Circle (or L1 / R1 to switch)
    footer_line();
    float x = MX;
    hint_glyph(x, 1038, 2, "Hold: back");
    hint_keys(x, 1038, "L1", "R1", "Hold: switch screen");
    text_at(REG, 17, MX + MW, 1038, "Keys light from the converter; tags show what each key drives.", C(DIM), RIGHT);
    const double hold = std::max({held_for(P_CIRCLE), held_for(P_L1), held_for(P_R1)});
    if (hold > 0.15) {
        const float t = static_cast<float>(std::min(1.0, hold / 1.0));
        Path p;
        p.arc(MX + MW / 2, 1038, 18, -1.5708f, -1.5708f + 6.2832f * t, true);
        p.arc(MX + MW / 2, 1038, 13, -1.5708f + 6.2832f * t, -1.5708f, false);
        ring(MX + MW / 2, 1038, 18, 5, C(BTN_LINE));
        fill(p, C(ACCENT));
    }
}

// ---- Devices ----
enum { ID_RESCAN = 400, ID_TURNOFF_SET, ID_TURNOFF_NOW };
std::string g_log;
double g_logRead = -100;

void toggle(int id, float x, float y, const char *label, bool on) {
    const float w = text_w(REG, 19, label) + 70;
    const bool f = item(id, x, y, w, 36);
    rrect(x, y + 3, 52, 30, 15, C(on ? ACCENT : 0x2A323D));
    circle(on ? x + 37 : x + 15, y + 18, 11, C(on ? ON_ACCENT : SOFT));
    text_at(REG, 19, x + 66, y + 18, label, C(TEXT));
    if (f)
        focus_ring(x, y, w, 36, 12);
}

void devices() {
    header("Devices", "What the converter has taken from the PS4, and what it turned off.");
    const float uy = 176, uh = 330;
    panel(MX, uy, MW, uh, 20, PANEL, BORDER);
    text(BOLD, 22, MX + 28, uy + 44, "USB", C(TEXT));
    char lab[96];
    snprintf(lab, sizeof(lab), "Look for new keyboards and mice every %d s", g_set.v[S_RESCAN] ? g_set.v[S_RESCAN] : 3);
    toggle(ID_RESCAN, MX + MW - 28 - text_w(REG, 19, lab) - 70, uy + 22, lab, g_set.v[S_RESCAN] != 0);
    if (act(ID_RESCAN)) {
        g_set.v[S_RESCAN] = g_set.v[S_RESCAN] ? 0 : 3;
        changed();
    }
    const float cols[4] = {MX + 28, MX + 480, MX + 720, MX + MW - 220};
    const char *heads[4] = {"Device", "USB id", "Interface", "Status"};
    for (int i = 0; i < 4; i++)
        text(BOLD, 16, cols[i], uy + 96, heads[i], C(DIM));
    rect(MX + 28, uy + 110, MW - 56, 1, C(BORDER));
    float y = uy + 150;
    auto row = [&](const std::string &a, const std::string &b, const std::string &c, const char *st, bool on) {
        text(REG, 19, cols[0], y, a.c_str(), C(TEXT));
        text(MONO, 17, cols[1], y, b.c_str(), C(SOFT));
        text(REG, 18, cols[2], y, c.c_str(), C(MUTED));
        pill(cols[3] + 140, y - 7, st, on ? CHIP_ON : 0x2A2F37, on ? ACCENT_HI : 0xC9D2DB);
        rect(MX + 28, y + 22, MW - 56, 1, C(0x1C232D));
        y += 52;
    };
    int shown = 0;
    for (auto &d : g_st.devs) {
        if (shown >= 3)
            break;
        char id[16], ifc[64];
        snprintf(id, sizeof(id), "%04x:%04x", d.vid, d.pid);
        snprintf(ifc, sizeof(ifc), "%d \xC2\xB7 %s", d.iface, d.kind == "keyboard" ? "keyboard, 8-byte reports" : "mouse");
        row(std::string(vendor(d.vid)) + " " + d.kind, id, ifc, d.running ? "In use" : "Gone", d.running);
        shown++;
    }
    if (!shown)
        row(g_st.running ? "No keyboard or mouse taken" : "Nothing taken: the converter isn't running", "-", "-", "-", false);
    row("Sony devices", "054c:*", "a DualShock 4 on a cable, headsets", "Never touched", false);

    // controllers
    const float cy = uy + uh + 24, chh = 1000 - 24 - cy - 4, cw = 600;
    panel(MX, cy, cw, chh, 20, PANEL, BORDER);
    text(BOLD, 22, MX + 28, cy + 44, "Controllers", C(TEXT));
    char s[96];
    snprintf(s, sizeof(s), g_st.running ? "0x%x \xC2\xB7 your user" : "made when the converter starts", g_st.pad);
    text(BOLD, 20, MX + 28, cy + 96, "Gold Input controller", C(TEXT));
    text(REG, 17, MX + 28, cy + 124, s, C(MUTED));
    pill(MX + cw - 28, cy + 104, g_st.running ? "Active" : "Off", g_st.running ? CHIP_ON : 0x2A2F37, g_st.running ? ACCENT_HI : 0xC9D2DB);
    text(BOLD, 20, MX + 28, cy + 178, "DualShock 4", C(TEXT));
    snprintf(s, sizeof(s), "%s", g_st.running ? (g_st.off ? "turned off by the converter" : "none on when it started")
                                               : "the converter turns it off at start");
    text(REG, 17, MX + 28, cy + 206, s, C(MUTED));
    pill(MX + cw - 28, cy + 186, g_st.running && (g_st.off || g_set.v[S_TURNOFF]) ? "Off" : "On", 0x2A2F37, 0xC9D2DB);
    toggle(ID_TURNOFF_SET, MX + 28, cy + 246, "Turn controllers off when it starts", g_set.v[S_TURNOFF] != 0);
    if (act(ID_TURNOFF_SET)) {
        g_set.v[S_TURNOFF] = !g_set.v[S_TURNOFF];
        changed();
    }
    if (button(ID_TURNOFF_NOW, MX + 28, cy + 312, 300, 58, "Turn controllers off now", false, nullptr, 18)) {
        if (g_st.running) {
            command("turnoff");
            toast("Turning controllers off...");
        } else {
            toast("Start the converter first", true);
        }
    }
    text_at(REG, 16, MX + 348, cy + 341, "Alt+Delete does the same", C(DIM));

    // the log
    const float lx = MX + cw + 24, lw = MW - cw - 24;
    panel(lx, cy, lw, chh, 20, PANEL, BORDER);
    text(BOLD, 22, lx + 28, cy + 44, "Log", C(TEXT));
    text_at(MONO, 15, lx + lw - 28, cy + 37, "/data/goldinput/goldinput.log", C(DIM), RIGHT);
    std::vector<std::string> lines;
    size_t i = 0;
    while (i < g_log.size()) {
        size_t e = g_log.find('\n', i);
        if (e == std::string::npos)
            e = g_log.size();
        lines.push_back(g_log.substr(i, e - i));
        i = e + 1;
    }
    const int maxLines = static_cast<int>((chh - 80) / 22);
    const int from = std::max(0, static_cast<int>(lines.size()) - maxLines);
    clip(lx + 20, cy + 60, lw - 40, chh - 70);
    for (int k = from; k < static_cast<int>(lines.size()); k++) {
        std::string l = lines[k];
        fit(l, MONO, 14, lw - 56);
        text(MONO, 14, lx + 28, cy + 84 + (k - from) * 22, l.c_str(), C(SOFT));
    }
    if (lines.empty())
        text(REG, 16, lx + 28, cy + 84, "No log yet.", C(DIM));
    unclip();

    footer_line();
    float x = MX;
    hint_glyph(x, 1038, 1, "Select");
    hint_glyph(x, 1038, 2, "Back");
    hint_keys(x, 1038, "L1", "R1", "Switch screen");
}

// ---- one frame ----
void draw_all() {
    clear(BG);
    sidebar();
    g_items.clear();
    g_register = !g_rb.open;
    switch (g_screen) {
    case HOME: home(); break;
    case BINDINGS: bindings(); break;
    case MOUSE: mouse_screen(); break;
    case TESTER: tester(); break;
    case DEVICES: devices(); break;
    default: break;
    }
    if (g_rb.open) {
        g_register = true;
        rebind_dialog();
    }
    toasts();
    // the focus must be on something that is there
    bool found = false;
    for (auto &it : g_items)
        found = found || it.id == g_focus;
    if (!found && !g_items.empty()) {
        g_focus = g_items[0].id;
        g_dirty = true;
    }
    g_prevItems = g_items;
}

bool load_assets() {
    const std::string a = g_app0 + "assets/";
    bool ok = gfx::init(a);
    ok = load(imDs4Bind, a + "ds4_bind.png") && ok;
    ok = load(imDs4Test, a + "ds4_test.png") && ok;
    ok = load(imCapBind, a + "cap_bind.png") && ok;
    ok = load(imCapTest, a + "cap_test.png") && ok;
    const char *nav[NSCREENS] = {"home", "bindings", "mouse", "keyboard", "devices"};
    for (int i = 0; i < NSCREENS; i++)
        ok = load(imNav[i], a + "nav_" + nav[i] + ".png") && ok;
    ok = load(imCardKb, a + "card_keyboard.png") && ok;
    ok = load(imCardMouse, a + "card_mouse.png") && ok;
    ok = load(imCardPad, a + "card_gamepad.png") && ok;
    ok = load(imLogo, a + "logo.png") && ok;
    const char *gl[5] = {nullptr, "cross", "circle", "triangle", "square"};
    for (int i = 1; i < 5; i++) {
        ok = load(imGlyph30[i], a + "glyph_" + gl[i] + "_30.png") && ok;
        ok = load(imGlyph56[i], a + "glyph_" + gl[i] + "_56.png") && ok;
    }
    ok = load(imPlay, a + "btn_play.png") && ok;
    ok = load(imStop, a + "btn_stop.png") && ok;
    ok = load(imRestart, a + "btn_restart.png") && ok;
    ok = load(imCheck, a + "btn_check.png") && ok;
    return ok;
}

}  // namespace

bool init(const std::string &app0, const std::string &data) {
    g_app0 = app0;
    g_data = data;
    static std::vector<uint32_t> canvas(static_cast<size_t>(W) * H);
    g_px = canvas.data();
    for (double &v : g_holdFrom)
        v = 0;
    for (double &v : g_nextRep)
        v = 0;
    mkdir(P("/data").c_str(), 0777);
    mkdir(P(DIR).c_str(), 0777);
    const bool ok = load_assets();
    load_settings();
    read_status();
    open_udp();
    return ok;
}

bool frame(const PadState &pad, double now) {
    g_now = now;
    // input: the left stick works as the d-pad too
    uint32_t b = pad.ok ? pad.buttons : 0;
    if (pad.ok) {
        if (pad.lx < 48) b |= P_LEFT;
        if (pad.lx > 208) b |= P_RIGHT;
        if (pad.ly < 48) b |= P_UP;
        if (pad.ly > 208) b |= P_DOWN;
    }
    g_swallow &= b;  // a button held through a screen change counts again once let go
    b &= ~g_swallow;
    g_prev = g_btn;
    g_btn = b;
    compute_repeat();
    if (g_btn != g_prev || g_repMask)
        g_dirty = true;

    // files
    if (now - g_stRead >= 0.5) {
        g_stRead = now;
        const std::string before = g_stText;
        const bool wasRunning = g_st.running;
        read_status();
        if (g_stText != before || wasRunning != g_st.running)
            g_dirty = true;
        if (g_st.running && g_startingUntil > 0) {
            g_startingUntil = 0;
            toast("Converter running");
        }
        if (!g_st.running && wasRunning) {
            g_stoppingUntil = 0;
            if (g_restart) {
                g_restart = false;
                start_converter();
            }
        }
        if (g_startingUntil > 0 && now > g_startingUntil) {
            g_startingUntil = 0;
            toast("The converter didn't start. Its log (Devices) says why.", true, 7);
        }
    }
    poll_settings();
    if (g_screen == DEVICES && now - g_logRead >= 1.0) {
        g_logRead = now;
        std::string l;
        read_text(P("/data/goldinput/goldinput.log"), l, 6000, true);
        if (l != g_log) {
            g_log = l;
            g_dirty = true;
        }
    }
    // the tester stream while it is wanted
    const bool wantStream = (g_screen == MOUSE || g_screen == TESTER) && g_st.running && !g_rb.open;
    if (wantStream && now - g_testerAsked >= 1.0 && now >= g_cmdQuietUntil) {
        g_testerAsked = now;
        command("tester");
    }
    if (poll_udp() && (g_screen == MOUSE || g_screen == TESTER))
        g_dirty = true;

    // Rebind: the converter's answer
    if (g_rb.open && g_rb.phase == 0) {
        std::string c;
        if (read_text(P("/data/goldinput/captured"), c, 64)) {
            unlink(P("/data/goldinput/captured").c_str());
            while (!c.empty() && (c.back() == '\n' || c.back() == '\r'))
                c.pop_back();
            if (c == "timeout") {
                g_rb.phase = 2;
            } else {
                const int code = name_to_code(c.c_str(), static_cast<int>(c.size()));
                if (code == 0x29) {  // Escape: cancel
                    rb_close();
                    toast("Cancelled");
                } else if (code) {
                    g_rb.code = code;
                    if (g_rb.target < 0)
                        rb_apply(code);  // groups go straight on to the next direction
                    else
                        g_rb.phase = 1;
                }
            }
            g_dirty = true;
        } else if (now - g_rb.asked > 1.5 && g_rb.resent == 0 && !g_st.capturing) {
            g_rb.resent = 1;  // the request was lost (another command overwrote it): once more
            command("capture");
        } else if (now - g_rb.asked > 23) {
            g_rb.phase = 2;
            g_dirty = true;
        }
        g_dirty = true;  // the pulse
    }

    // navigation
    g_nav = 0;
    if (repeat(P_UP)) g_nav = 1;
    else if (repeat(P_DOWN)) g_nav = 2;
    else if (repeat(P_LEFT)) g_nav = 3;
    else if (repeat(P_RIGHT)) g_nav = 4;
    if (!(g_screen == TESTER && !g_rb.open))
        move_focus();

    // screens
    if (!g_rb.open) {
        if (g_screen == TESTER) {
            const bool l1 = held_for(P_L1) >= 1.0, r1 = held_for(P_R1) >= 1.0, back = held_for(P_CIRCLE) >= 1.0;
            if (std::max({held_for(P_L1), held_for(P_R1), held_for(P_CIRCLE)}) > 0)
                g_dirty = true;
            if (l1 || r1 || back) {
                g_screen = back ? HOME : static_cast<Screen>((TESTER + (r1 ? 1 : NSCREENS - 1)) % NSCREENS);
                g_focus = -1;
                g_swallow |= g_btn & (P_L1 | P_R1 | P_CIRCLE);
                g_btn &= ~(P_L1 | P_R1 | P_CIRCLE);
                g_dirty = true;
            }
        } else {
            if (pressed(P_L1) || pressed(P_R1)) {
                g_screen = static_cast<Screen>((g_screen + (pressed(P_R1) ? 1 : NSCREENS - 1)) % NSCREENS);
                g_focus = -1;
                g_swallow |= g_btn & (P_L1 | P_R1);  // into the Tester: holding on doesn't switch again
                g_dirty = true;
            } else if (pressed(P_CIRCLE) && g_screen != HOME) {
                g_screen = HOME;
                g_focus = -1;
                g_dirty = true;
            }
        }
    }

    // toasts
    const size_t nt = g_toasts.size();
    g_toasts.erase(std::remove_if(g_toasts.begin(), g_toasts.end(), [&](const Toast &t) { return now >= t.until; }), g_toasts.end());
    if (g_toasts.size() != nt)
        g_dirty = true;
    if (g_startingUntil > 0 || g_stoppingUntil > 0)
        g_dirty = g_dirty || now - g_lastDraw > 0.25;

    if (!g_dirty && now - g_lastDraw < 1.0)
        return false;
    g_dirty = false;
    g_lastDraw = now;
    draw_all();
    return true;
}

// ---- PC preview states ----
void preview(const char *what) {
    const std::string w = what;
    g_rb = Rebind{};
    g_toasts.clear();
    g_focus = -1;
    g_hist.clear();
    g_pkAt = -100;
    g_lastNew = 0;
    if (w.rfind("home", 0) == 0)
        g_screen = HOME;
    if (w.rfind("bindings", 0) == 0 || w.rfind("rebind", 0) == 0 || w == "picker")
        g_screen = BINDINGS;
    if (w.rfind("mouse", 0) == 0)
        g_screen = MOUSE;
    if (w.rfind("tester", 0) == 0)
        g_screen = TESTER;
    if (w.rfind("devices", 0) == 0)
        g_screen = DEVICES;
    read_status();
    if (w.find("stopped") != std::string::npos)
        g_st = Status{};
    if (w == "bindings")
        g_focus = ID_CHIP + T_CROSS;
    if (w == "bindings-dpad")
        g_focus = ID_GROUP + 0;
    if (w == "rebind-listen") {
        g_rb.open = true;
        g_rb.target = T_CROSS;
        g_rb.phase = 0;
        g_rb.asked = g_now;
    }
    if (w == "rebind-got") {
        g_rb.open = true;
        g_rb.target = T_L3;
        g_rb.phase = 1;
        g_rb.code = 0xe1;
    }
    if (w == "picker") {
        g_rb.open = true;
        g_rb.target = T_SQUARE;
        g_rb.phase = 3;
        g_focus = ID_PICK + 50;
    }
    if (w == "mouse" || w == "tester") {
        // a made-up stream: a curving mouse movement, the stick following
        GiTesterPacket p{};
        p.magic = GI_TESTER_MAGIC;
        for (int i = 0; i < 150; i++) {
            const double t = g_now - 2.4 + i * 0.016;
            const float a = i * 0.05f;
            p.mx = static_cast<int32_t>(std::cos(a) * 30);
            p.my = static_cast<int32_t>(std::sin(a * 1.3f) * 18);
            const float sp = std::sqrt(static_cast<float>(p.mx * p.mx + p.my * p.my));
            const float push = sp > 0 ? std::min(1.0f, 0.3f + sp / 60) : 0;
            p.rx = static_cast<uint8_t>(128 + p.mx / std::max(sp, 1.0f) * push * 127);
            p.ry = static_cast<uint8_t>(128 + p.my / std::max(sp, 1.0f) * push * 127);
            g_hist.push_back({t, static_cast<float>(p.mx), static_cast<float>(p.my), p.rx, p.ry});
        }
        p.keys[0x2c >> 3] |= 1 << (0x2c & 7);  // Space
        p.keys[0x1a >> 3] |= 1 << (0x1a & 7);  // W
        p.keys[0xe1 >> 3] |= 1 << (0xe1 & 7);  // LShift
        p.mouse = 1;
        p.buttons = B_CROSS | B_R2 | B_L3;
        p.r2 = 255;
        p.lx = 128;
        p.ly = 0;
        g_pk = p;
        g_pkAt = g_now;
        g_lastNew = 0x2c;
        g_lastNewAt = g_now;
    }
    if (w == "mouse")
        g_focus = ID_ROW + 0;
    if (w.rfind("devices", 0) == 0)
        read_text(P("/data/goldinput/goldinput.log"), g_log, 6000, true);
    if (w == "home-toast")
        toast("GoldHEN's BIN loader isn't answering on port 9090. Turn it on in GoldHEN's settings.", true, 30);
    g_dirty = true;
    g_lastDraw = -100;
    g_prevItems.clear();
    g_items.clear();
    draw_all();
    // the focus fix-up may have changed the focus: draw once more so it shows
    draw_all();
}

}  // namespace app
