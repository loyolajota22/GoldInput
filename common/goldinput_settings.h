/* Gold Input settings format, shared by the converter (payload/, payload SDK, C) and the app (app/,
 * ps4-kit, C++): /data/goldinput/config.ini's keys, the inputs and buttons it names, the defaults, and the
 * parser and writer. Moved out of payload/source/main.c (v00.05) unchanged.
 *
 * The includer defines first: GI_VERSION (string), GI_SNPRINTF (snprintf-like),
 * GI_SETTINGS_LOG(...) (a printf-like log, may do nothing); and has <stdint.h>.
 * No pointer tables in initialized data: the converter is a raw BIN linked at 0 (no relocations).
 */
#pragma once

static void gi_zero(void *p, unsigned n) {
  unsigned char *b = (unsigned char *)p;
  for (unsigned i = 0; i < n; i++) b[i] = 0;
}

/* ---- ScePadData.buttons (the bits Remote Play uses, rp eboot table 0x42d250) ---- */
#define B_SHARE 0x00000001u
#define B_L3 0x00000002u
#define B_R3 0x00000004u
#define B_OPTIONS 0x00000008u
#define B_UP 0x00000010u
#define B_RIGHT 0x00000020u
#define B_DOWN 0x00000040u
#define B_LEFT 0x00000080u
#define B_L2 0x00000100u
#define B_R2 0x00000200u
#define B_L1 0x00000400u
#define B_R1 0x00000800u
#define B_TRIANGLE 0x00001000u
#define B_CIRCLE 0x00002000u
#define B_CROSS 0x00004000u
#define B_SQUARE 0x00008000u
#define B_PS 0x00010000u
#define B_TOUCHPAD 0x00100000u

/* ---- inputs: HID keyboard usage ids (1..0xe7), then the mouse, then either-side modifiers ---- */
#define K_PAGEUP 0x4b
#define K_DELETE 0x4c
#define K_END 0x4d
#define K_PAGEDOWN 0x4e
#define K_LCTRL 0xe0
#define K_LALT 0xe2
#define K_RCTRL 0xe4
#define K_RALT 0xe6
#define C_MOUSE1 0x100 /* ..0x104: Mouse1..Mouse5 */
#define C_WHEELUP 0x105
#define C_WHEELDOWN 0x106
#define C_MOUSE6 0x107 /* ..0x109: Mouse6..Mouse8 (gaming mice) */
#define C_CTRL 0x200
#define C_SHIFT 0x201
#define C_ALT 0x202
#define C_GUI 0x203

typedef struct {
  char name[14];
  uint16_t code;
} KeyName;

/* letters, digits and F1-F24 are worked out in name_to_code / code_name; any other key usage
 * is "Key0xNN". The first name of a code is the one written back; later ones are aliases. */
static const KeyName KEY_NAMES[] = {
    {"Enter", 0x28},     {"Escape", 0x29},      {"Backspace", 0x2a},  {"Tab", 0x2b},
    {"Space", 0x2c},     {"Minus", 0x2d},       {"Equal", 0x2e},      {"LeftBracket", 0x2f},
    {"RightBracket", 0x30}, {"Backslash", 0x31}, {"Semicolon", 0x33},  {"Quote", 0x34},
    {"Grave", 0x35},     {"Comma", 0x36},       {"Period", 0x37},     {"Slash", 0x38},
    {"CapsLock", 0x39},  {"PrintScreen", 0x46}, {"ScrollLock", 0x47}, {"Pause", 0x48},
    {"Insert", 0x49},    {"Home", 0x4a},        {"PageUp", 0x4b},     {"Delete", 0x4c},
    {"End", 0x4d},       {"PageDown", 0x4e},    {"Right", 0x4f},      {"Left", 0x50},
    {"Down", 0x51},      {"Up", 0x52},          {"NumLock", 0x53},    {"KPDivide", 0x54},
    {"KPMultiply", 0x55}, {"KPMinus", 0x56},    {"KPPlus", 0x57},     {"KPEnter", 0x58},
    {"KP1", 0x59},       {"KP2", 0x5a},         {"KP3", 0x5b},        {"KP4", 0x5c},
    {"KP5", 0x5d},       {"KP6", 0x5e},         {"KP7", 0x5f},        {"KP8", 0x60},
    {"KP9", 0x61},       {"KP0", 0x62},         {"KPPeriod", 0x63},   {"LCtrl", 0xe0},
    {"LShift", 0xe1},    {"LAlt", 0xe2},        {"LGui", 0xe3},       {"RCtrl", 0xe4},
    {"RShift", 0xe5},    {"RAlt", 0xe6},        {"RGui", 0xe7},       {"Ctrl", C_CTRL},
    {"Shift", C_SHIFT},  {"Alt", C_ALT},        {"Gui", C_GUI},       {"Mouse1", 0x100},
    {"Mouse2", 0x101},   {"Mouse3", 0x102},     {"Mouse4", 0x103},    {"Mouse5", 0x104},
    {"WheelUp", C_WHEELUP}, {"WheelDown", C_WHEELDOWN}, {"Mouse6", 0x107},  {"Mouse7", 0x108},
    {"Mouse8", 0x109},   {"IntlHash", 0x32},    {"IntlBackslash", 0x64}, {"Menu", 0x65},
    {"Power", 0x66},     {"KPEqual", 0x67},     {"Execute", 0x74},    {"Help", 0x75},
    {"Menu2", 0x76},     {"SelectKey", 0x77},   {"Stop", 0x78},       {"Again", 0x79},
    {"Undo", 0x7a},      {"Cut", 0x7b},         {"Copy", 0x7c},       {"Paste", 0x7d},
    {"Find", 0x7e},      {"Mute", 0x7f},        {"VolumeUp", 0x80},   {"VolumeDown", 0x81},
    {"KPComma", 0x85},   {"Intl1", 0x87},       {"Intl2", 0x88},      {"Intl3", 0x89},
    {"Intl4", 0x8a},     {"Intl5", 0x8b},       {"Lang1", 0x90},      {"Lang2", 0x91},
    /* aliases */
    {"Esc", 0x29},       {"Return", 0x28},      {"Del", 0x4c},        {"Ins", 0x49},
    {"PgUp", 0x4b},      {"PgDn", 0x4e},        {"Control", C_CTRL},  {"LMB", 0x100},
    {"RMB", 0x101},      {"MMB", 0x102},
};
#define N_KEY_NAMES (int)(sizeof(KEY_NAMES) / sizeof(KEY_NAMES[0]))

/* ---- what can be bound ---- */
enum {
  T_CROSS, T_CIRCLE, T_TRIANGLE, T_SQUARE, T_L1, T_R1, T_L2, T_R2, T_L3, T_R3, T_UP, T_DOWN, T_LEFT,
  T_RIGHT, T_OPTIONS, T_SHARE, T_PS, T_TOUCHPAD, T_START, T_SELECT, T_SUP, T_SDOWN, T_SLEFT, T_SRIGHT,
  T_COUNT
};

typedef struct {
  char key[12];
  uint32_t bit; /* 0: handled apart (touch pad thirds, left stick) */
} Target;

static const Target TARGETS[T_COUNT] = {
    {"cross", B_CROSS},     {"circle", B_CIRCLE}, {"triangle", B_TRIANGLE}, {"square", B_SQUARE},
    {"l1", B_L1},           {"r1", B_R1},         {"l2", B_L2},             {"r2", B_R2},
    {"l3", B_L3},           {"r3", B_R3},         {"up", B_UP},             {"down", B_DOWN},
    {"left", B_LEFT},       {"right", B_RIGHT},   {"options", B_OPTIONS},   {"share", B_SHARE},
    {"ps", B_PS},           {"touchpad", 0},      {"start", 0},             {"select", 0},
    {"stick_up", 0},        {"stick_down", 0},    {"stick_left", 0},        {"stick_right", 0},
};

/* ---- settings ---- */
enum {
  S_DEADZONE, S_SMOOTH, S_WHEEL, S_TURNOFF, S_RESCAN, S_MOUSEDPI, S_CM360, S_VERTICAL, S_CARRY, S_SQUARE,
  S_MOUSE2GAME, S_FPS, S_COUNT
};
typedef struct {
  char key[20];
  int min, max;
} Param;
static const Param PARAMS[S_COUNT] = {
    {"stick_deadzone", 0, 90}, {"smoothing_ms", 4, 100},  {"wheel_ms", 10, 1000},
    {"turn_off_controller", 0, 1}, {"rescan_seconds", 0, 60}, {"mouse_dpi", 100, 32000},
    {"cm_per_360", 1, 300},    {"vertical_percent", 10, 400}, {"carry_ms", 0, 2000},
    {"square_deadzone", 0, 1}, {"mouse_to_game", 0, 1}, {"game_fps", 20, 144},
};

#define MAX_BIND 4
#define MAX_TURN 6
#define MAX_GAMES 8
typedef struct {
  int v[S_COUNT];
  uint16_t bind[T_COUNT][MAX_BIND];
  int nturn;                   /* the turn test: the game's turn speed at bigger and bigger pushes */
  uint16_t turnPct[MAX_TURN];  /* stick push, percent, rising */
  uint16_t turnRate[MAX_TURN]; /* degrees per second there */
  int ngames;                  /* games that read a USB mouse themselves: title IDs */
  char games[MAX_GAMES][12];
} Settings;

/* parse_settings' mask when a file has everything: the params, the buttons, turn_test, game_mouse */
#define GI_ALL_SEEN ((1ull << (S_COUNT + T_COUNT + 2)) - 1)

/* the defaults, in the file's own format. Until a turn test, the game is taken to turn 360 degrees a
 * second at full push, straight from the dead zone (27: PS2 Classics ignore under 25 %). */
static const char DEFAULTS[] =
    "cm_per_360=30\nmouse_dpi=1600\nvertical_percent=100\ncarry_ms=0\nsmoothing_ms=8\ngame_fps=60\n"
    "stick_deadzone=27\nsquare_deadzone=0\nturn_test=100:360\nwheel_ms=60\nturn_off_controller=1\n"
    "rescan_seconds=3\nmouse_to_game=0\ngame_mouse=CUSA00740,CUSA00737\n"
    "cross=Space\ncircle=Ctrl\ntriangle=Q\nsquare=E\nl1=\nr1=F\nl2=Mouse2\nr2=Mouse1\nl3=Shift\nr3=Mouse3\n"
    "up=Up,WheelUp\ndown=Down,WheelDown\nleft=Left\nright=Right\noptions=Enter\nshare=\nps=Home\n"
    "touchpad=\nstart=Tab\nselect=Backspace\nstick_up=W\nstick_down=S\nstick_left=A\nstick_right=D\n";

/* ---- names <-> inputs ---- */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int name_is(const char *s, int len, const char *name) {
  int i = 0;
  for (; i < len && name[i]; i++)
    if (lower(s[i]) != lower(name[i])) return 0;
  return i == len && !name[i];
}

static int name_to_code(const char *s, int len) {
  if (len == 1) {
    int c = lower(s[0]);
    if (c >= 'a' && c <= 'z') return 0x04 + (c - 'a');
    if (c >= '1' && c <= '9') return 0x1e + (c - '1');
    if (c == '0') return 0x27;
  }
  if ((len == 2 || len == 3) && lower(s[0]) == 'f') {
    int n = 0;
    for (int i = 1; i < len; i++) {
      if (s[i] < '0' || s[i] > '9') return 0;
      n = n * 10 + (s[i] - '0');
    }
    if (n >= 1 && n <= 12) return 0x3a + n - 1;
    if (n >= 13 && n <= 24) return 0x68 + n - 13;
    return 0;
  }
  { /* Key0xNN or 0xNN: any key usage by number */
    int i = 0;
    if (len > 3 && lower(s[0]) == 'k' && lower(s[1]) == 'e' && lower(s[2]) == 'y') i = 3;
    if (len - i >= 3 && s[i] == '0' && lower(s[i + 1]) == 'x') {
      int v = 0;
      for (int k = i + 2; k < len; k++) {
        int c = lower(s[k]);
        if (c >= '0' && c <= '9') v = v * 16 + (c - '0');
        else if (c >= 'a' && c <= 'f') v = v * 16 + (c - 'a' + 10);
        else return 0;
        if (v > 0xff) return 0;
      }
      return v >= 4 ? v : 0;
    }
  }
  for (int i = 0; i < N_KEY_NAMES; i++)
    if (name_is(s, len, KEY_NAMES[i].name)) return KEY_NAMES[i].code;
  return 0;
}

/* writes the input's name into out (at least 16 bytes) */
static void code_name(int code, char *out) {
  out[0] = 0;
  if (code >= 0x04 && code <= 0x1d) {
    out[0] = (char)('A' + code - 0x04);
    out[1] = 0;
  } else if (code >= 0x1e && code <= 0x27) {
    out[0] = (char)(code == 0x27 ? '0' : '1' + code - 0x1e);
    out[1] = 0;
  } else if (code >= 0x3a && code <= 0x45) {
    GI_SNPRINTF(out, 16, "F%d", code - 0x3a + 1);
  } else if (code >= 0x68 && code <= 0x73) {
    GI_SNPRINTF(out, 16, "F%d", code - 0x68 + 13);
  } else {
    for (int i = 0; i < N_KEY_NAMES; i++)
      if (KEY_NAMES[i].code == code) {
        GI_SNPRINTF(out, 16, "%s", KEY_NAMES[i].name);
        return;
      }
    if (code >= 4 && code <= 0xff) GI_SNPRINTF(out, 16, "Key0x%02x", code);
    else GI_SNPRINTF(out, 16, "?");
  }
}

/* ---- the tester stream (v00.06): while the app's Tester is open ("tester" command, renewed every
 * second, lapses after 3 s) the converter sends this to 127.0.0.1:GI_TESTER_PORT 60 times a second */
#define GI_TESTER_PORT 47831
#define GI_TESTER_MAGIC 0x444c4f47u /* "GOLD" */
typedef struct {
  uint32_t magic;
  uint32_t seq;
  uint8_t keys[32];       /* HID usage bits (0xe0-0xe7: the modifiers) */
  uint32_t mouse;         /* mouse buttons, bit 0 = Mouse1 */
  uint8_t wheelUp, wheelDown, capturing, touch; /* touch: 1 select, 2 start, 4 middle */
  uint32_t buttons;       /* the pad as sent: ScePadData.buttons */
  uint8_t lx, ly, rx, ry, l2, r2, reserved[2];
  int32_t mx, my;         /* raw mouse counts since the previous packet */
} GiTesterPacket;

/* ---- the game's stick, from the turn test: push (0..1) <-> turn speed (degrees per second).
 * t = (push - dead zone) / (1 - dead zone). Games shape their stick as a power of t (often t^2), so
 * between the measured points, and below the first one, the speed follows the power the points show;
 * without a usable point: 360 at full push, straight. log2 / exp2 by hand: the payload has no libm. */
static float gi_log2(float x) {
  union {
    float f;
    uint32_t i;
  } u;
  u.f = x;
  int e = (int)((u.i >> 23) & 0xff) - 127;
  u.i = (u.i & 0x007fffffu) | 0x3f800000u; /* the mantissa, 1..2 */
  float y = (u.f - 1) / (u.f + 1), y2 = y * y;
  float ln = 2 * y * (1 + y2 * (1.0f / 3 + y2 * (1.0f / 5 + y2 * (1.0f / 7 + y2 * (1.0f / 9)))));
  return (float)e + ln * 1.44269504f;
}

static float gi_exp2(float x) {
  if (x < -126) return 0;
  if (x > 126) x = 126;
  int i = (int)x;
  if ((float)i > x) i--;
  float z = (x - (float)i) * 0.69314718f;
  float p = 1 + z * (1 + z * (0.5f + z * (1.0f / 6 + z * (1.0f / 24 + z * (1.0f / 120 + z * (1.0f / 720))))));
  union {
    float f;
    uint32_t i;
  } u;
  u.i = (uint32_t)(i + 127) << 23;
  return p * u.f;
}

static float gi_pow(float a, float b) { return a <= 0 ? 0 : gi_exp2(b * gi_log2(a)); }

/* a first turn-test point this close to the dead zone (in t) is its edge: the game turns at least that fast */
#define GI_EDGE_T 0.06f

/* the usable points, as t and speed, both rising */
static int gi_turn_points(const Settings *s, float *tp, float *rp) {
  float dz = s->v[S_DEADZONE] / 100.0f;
  int n = 0;
  for (int i = 0; i < s->nturn && n < MAX_TURN; i++) {
    float t = (s->turnPct[i] / 100.0f - dz) / (1 - dz), r = (float)s->turnRate[i];
    if (t <= 0 || (n && (t <= tp[n - 1] || r <= rp[n - 1]))) continue;
    tp[n] = t > 1 ? 1 : t;
    rp[n] = r;
    n++;
  }
  if (!n) {
    tp[0] = 1;
    rp[0] = 360;
    n = 1;
  }
  return n;
}

/* the power between point i and i + 1; below the first point, the first pair's */
static float gi_turn_power(const float *tp, const float *rp, int n, int i) {
  if (n < 2) return 1;
  if (i > n - 2) i = n - 2;
  if (i < 0) i = 0;
  float g = gi_log2(rp[i + 1] / rp[i]) / gi_log2(tp[i + 1] / tp[i]);
  return g < 0.3f ? 0.3f : g > 5 ? 5 : g;
}

static float gi_top_rate(const Settings *s) {
  float tp[MAX_TURN], rp[MAX_TURN];
  int n = gi_turn_points(s, tp, rp);
  return rp[n - 1];
}

static float gi_rate_for_push(const Settings *s, float push) {
  float tp[MAX_TURN], rp[MAX_TURN];
  int n = gi_turn_points(s, tp, rp);
  float dz = s->v[S_DEADZONE] / 100.0f, t = (push - dz) / (1 - dz);
  if (t <= 0) return 0;
  if (t >= tp[n - 1]) return rp[n - 1];
  const int step = tp[0] <= GI_EDGE_T; /* a game that turns at a speed from the dead zone's edge on */
  if (t < tp[0] && step) return rp[0];
  int i = 0;
  while (i < n - 1 && t >= tp[i + 1]) i++;
  if (t < tp[0]) i = -1;
  if (step) /* such games are mostly straight from there (raw stick values): straight lines between points */
    return rp[i] + (rp[i + 1] - rp[i]) * (t - tp[i]) / (tp[i + 1] - tp[i]);
  int k = i < 0 ? 0 : i;
  return rp[k] * gi_pow(t / tp[k], gi_turn_power(tp, rp, n, i < 0 ? 0 : i));
}

static float gi_push_for_rate(const Settings *s, float rate) {
  if (rate <= 0) return 0;
  float tp[MAX_TURN], rp[MAX_TURN];
  int n = gi_turn_points(s, tp, rp);
  float dz = s->v[S_DEADZONE] / 100.0f, t;
  if (rate >= rp[n - 1]) {
    t = tp[n - 1];
  } else if (rate < rp[0] && tp[0] <= GI_EDGE_T) {
    t = tp[0]; /* slower than the game goes: its edge push (the converter pulses it) */
  } else if (tp[0] <= GI_EDGE_T) { /* straight lines between points (see gi_rate_for_push) */
    int i = 0;
    while (i < n - 1 && rate >= rp[i + 1]) i++;
    t = tp[i] + (tp[i + 1] - tp[i]) * (rate - rp[i]) / (rp[i + 1] - rp[i]);
  } else {
    int i = 0;
    while (i < n - 1 && rate >= rp[i + 1]) i++;
    if (rate < rp[0]) i = -1;
    int k = i < 0 ? 0 : i;
    t = tp[k] * gi_pow(rate / rp[k], 1 / gi_turn_power(tp, rp, n, k));
  }
  return dz + t * (1 - dz);
}

/* ---- the right stick from the mouse, one game frame at a time (the converter's mapping) ----
 * Mouse movement is owed to the view as an angle (debt, degrees). Each frame the stick pays it off within
 * smoothing_ms (at least one frame), no faster than the game's top speed, through the turn test's curve
 * turned around. Slower than the game's slowest turn (a game that jumps to a speed at the dead zone's
 * edge), the stick pulses the edge push for one frame at a time, so the average comes out right. What it
 * pays is worked out from the stick byte as the game reads it. */
typedef struct {
  float dx, dy; /* degrees owed */
} GiStick;

static float gi_sqrt(float x) {
  if (x <= 0) return 0;
  union {
    float f;
    uint32_t i;
  } u;
  u.f = x;
  u.i = 0x1fbd1df5u + (u.i >> 1);
  float y = u.f;
  y = 0.5f * (y + x / y);
  y = 0.5f * (y + x / y);
  y = 0.5f * (y + x / y);
  return y;
}

/* -1..1 -> the nearest stick byte; returns the push the game reads from it */
static float gi_push_byte(float v, uint8_t *out) {
  int b = 128 + (int)(v * 127.5f + (v < 0 ? -0.5f : 0.5f));
  b = b < 0 ? 0 : b > 255 ? 255 : b;
  *out = (uint8_t)b;
  float r = (float)(b - 128) / 127.5f;
  return r < -1 ? -1 : r > 1 ? 1 : r;
}

/* cx, cy: mouse counts since the last frame; fs: the frame (s); idle: the mouse has been still a while */
static void gi_stick_frame(const Settings *s, GiStick *k, float cx, float cy, float fs, int idle, uint8_t *bx,
                            uint8_t *by) {
  const float dpc = 360.0f * 2.54f / ((float)s->v[S_CM360] * (float)s->v[S_MOUSEDPI]);
  k->dx += cx * dpc;
  k->dy += cy * dpc * (float)s->v[S_VERTICAL] / 100.0f;
  const float top = gi_top_rate(s);
  float tau = s->v[S_SMOOTH] / 1000.0f;
  if (tau < fs) tau = fs;
  const float pEdge = s->v[S_DEADZONE] / 100.0f + 1.0f / 127.5f; /* the smallest push past the dead zone */
  const float rMin = gi_rate_for_push(s, pEdge);                /* the game's slowest turn */
  const float pulse = rMin * fs;                                  /* what a one-frame pulse turns */
  float most = top * (tau + s->v[S_CARRY] / 1000.0f), dm = gi_sqrt(k->dx * k->dx + k->dy * k->dy);
  if (dm > most) { /* more than the game can catch up within carry_ms: the rest is dropped */
    k->dx *= most / dm;
    k->dy *= most / dm;
    dm = most;
  }
  float wx = k->dx / tau, wy = k->dy / tau; /* degrees per second wanted */
  float wm = gi_sqrt(wx * wx + wy * wy);
  if (wm > top) {
    wx *= top / wm;
    wy *= top / wm;
    wm = top;
  }
  *bx = *by = 0x80;
  if (s->v[S_SQUARE]) { /* each axis on its own */
    float w[2] = {wx, wy}, d[2] = {k->dx, k->dy};
    uint8_t b[2] = {0x80, 0x80};
    for (int a = 0; a < 2; a++) {
      const float aw = w[a] < 0 ? -w[a] : w[a], ad = d[a] < 0 ? -d[a] : d[a];
      float p = 0;
      if (aw >= rMin)
        p = (w[a] < 0 ? -1 : 1) * gi_push_for_rate(s, aw);
      else if (ad >= pulse || (idle && ad >= 0.5f * pulse))
        p = d[a] < 0 ? -pEdge : pEdge;
      const float e = gi_push_byte(p, &b[a]);
      const float r = gi_rate_for_push(s, e < 0 ? -e : e);
      if (r <= 0) b[a] = 0x80; /* under the dead zone: center, not a stuck push */
      else d[a] -= (e < 0 ? -r : r) * fs;
    }
    *bx = b[0];
    *by = b[1];
    k->dx = d[0];
    k->dy = d[1];
  } else { /* along the movement */
    float ux = 0, uy = 0, p = 0;
    if (wm > 0 && wm >= rMin) {
      ux = wx / wm;
      uy = wy / wm;
      p = gi_push_for_rate(s, wm);
    } else if (dm > 0 && (dm >= pulse || (idle && dm >= 0.5f * pulse))) {
      ux = k->dx / dm;
      uy = k->dy / dm;
      p = pEdge;
    }
    const float ex = gi_push_byte(ux * p, bx), ey = gi_push_byte(uy * p, by);
    const float em = gi_sqrt(ex * ex + ey * ey);
    const float r = em > 0 ? gi_rate_for_push(s, em > 1 ? 1 : em) : 0;
    if (r <= 0) {
      *bx = *by = 0x80;
    } else {
      k->dx -= ex / em * r * fs;
      k->dy -= ey / em * r * fs;
    }
  }
  if (idle && gi_sqrt(k->dx * k->dx + k->dy * k->dy) < 0.5f * pulse) k->dx = k->dy = 0; /* still: no leftovers */
}

static uint64_t text_hash(const char *s) {
  uint64_t h = 1469598103934665603ull;
  for (; *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211ull;
  return h;
}

static int parse_number(const char *s, const char *end, int *out) {
  int v = 0, any = 0, neg = 0;
  while (s < end && (*s == ' ' || *s == '\t')) s++;
  if (s < end && *s == '-') neg = 1, s++;
  while (s < end && *s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'), any = 1;
  *out = neg ? -v : v;
  return any;
}

/* "push:speed" pairs, e.g. "40:90,65:200,100:360" (percent : degrees per second), kept sorted */
static void parse_turn(const char *v, const char *stop, Settings *s) {
  int n = 0;
  while (v < stop && n < MAX_TURN) {
    while (v < stop && (*v == ' ' || *v == '\t' || *v == ',' || *v == '\r')) v++;
    const char *c = v;
    while (c < stop && *c != ':' && *c != ',') c++;
    if (c >= stop || *c != ':') break;
    const char *e = c + 1;
    while (e < stop && *e != ',' && *e != ' ' && *e != '\t' && *e != '\r') e++;
    int pct, rate;
    if (parse_number(v, c, &pct) && parse_number(c + 1, e, &rate) && pct >= 1 && pct <= 100 && rate >= 1 &&
        rate <= 20000) {
      int i = n++;
      while (i > 0 && s->turnPct[i - 1] > pct) {
        s->turnPct[i] = s->turnPct[i - 1];
        s->turnRate[i] = s->turnRate[i - 1];
        i--;
      }
      s->turnPct[i] = (uint16_t)pct;
      s->turnRate[i] = (uint16_t)rate;
    }
    v = e;
  }
  if (n) s->nturn = n;
}

/* applies the "key=value" lines of text to s; returns a mask of what it saw (params, then targets) */
static uint64_t parse_settings(const char *text, Settings *s, int complain) {
  uint64_t seen = 0;
  const char *line = text;
  while (*line) {
    const char *end = line;
    while (*end && *end != '\n') end++;
    const char *stop = end; /* a '#' starts a comment */
    for (const char *c = line; c < end; c++)
      if (*c == '#') {
        stop = c;
        break;
      }
    const char *eq = line;
    while (eq < stop && *eq != '=') eq++;
    if (eq < stop) {
      const char *k0 = line, *k1 = eq;
      while (k0 < k1 && (*k0 == ' ' || *k0 == '\t')) k0++;
      while (k1 > k0 && (k1[-1] == ' ' || k1[-1] == '\t' || k1[-1] == '\r')) k1--;
      int klen = (int)(k1 - k0), done = 0;
      if (name_is(k0, klen, "turn_test")) {
        parse_turn(eq + 1, stop, s);
        seen |= 1ull << (S_COUNT + T_COUNT);
        done = 1;
      }
      if (!done && name_is(k0, klen, "game_mouse")) { /* title IDs, e.g. CUSA00740,CUSA00737 */
        s->ngames = 0;
        const char *v = eq + 1;
        while (v < stop && s->ngames < MAX_GAMES) {
          while (v < stop && !((*v >= 'A' && *v <= 'Z') || (*v >= 'a' && *v <= 'z') || (*v >= '0' && *v <= '9'))) v++;
          int n = 0;
          while (v < stop && ((*v >= 'A' && *v <= 'Z') || (*v >= 'a' && *v <= 'z') || (*v >= '0' && *v <= '9'))) {
            if (n < 11) s->games[s->ngames][n++] = (char)(*v >= 'a' && *v <= 'z' ? *v - 32 : *v);
            v++;
          }
          if (n >= 4) s->games[s->ngames++][n] = 0;
        }
        seen |= 1ull << (S_COUNT + T_COUNT + 1);
        done = 1;
      }
      for (int p = 0; p < S_COUNT && !done; p++)
        if (name_is(k0, klen, PARAMS[p].key)) {
          int v;
          if (parse_number(eq + 1, stop, &v)) {
            if (v < PARAMS[p].min) v = PARAMS[p].min;
            if (v > PARAMS[p].max) v = PARAMS[p].max;
            s->v[p] = v;
            seen |= 1ull << p;
          }
          done = 1;
        }
      for (int t = 0; t < T_COUNT && !done; t++)
        if (name_is(k0, klen, TARGETS[t].key)) {
          for (int i = 0; i < MAX_BIND; i++) s->bind[t][i] = 0;
          int n = 0;
          const char *v = eq + 1;
          while (v < stop) {
            while (v < stop && (*v == ' ' || *v == '\t' || *v == ',' || *v == '\r')) v++;
            const char *v1 = v;
            while (v1 < stop && *v1 != ',' && *v1 != ' ' && *v1 != '\t' && *v1 != '\r') v1++;
            if (v1 > v) {
              int code = name_to_code(v, (int)(v1 - v));
              if (code && n < MAX_BIND) s->bind[t][n++] = (uint16_t)code;
              else if (!code && complain) {
                char bad[32];
                int bl = (int)(v1 - v) < 31 ? (int)(v1 - v) : 31;
                for (int i = 0; i < bl; i++) bad[i] = v[i];
                bad[bl] = 0;
                GI_SETTINGS_LOG("config: \"%s\" isn't an input I know (for %s)\n", bad, TARGETS[t].key);
              }
            }
            v = v1;
          }
          seen |= 1ull << (S_COUNT + t);
          done = 1;
        }
    }
    line = *end ? end + 1 : end;
  }
  return seen;
}

static void default_settings(Settings *s) {
  gi_zero(s, sizeof(*s));
  parse_settings(DEFAULTS, s, 0);
}

/* the whole file, from s, with the help text; returns its length */
static int format_settings(const Settings *s, char *out, int size) {
  int n = GI_SNPRINTF(out, size,
                     "# Gold Input %s settings. Edit and save: the converter applies changes within a second.\n"
                     "#\n"
                     "# Mouse -> right stick, PC style: the same mouse movement turns the view by the same angle,\n"
                     "# up to the game's top turn speed (set the game's own stick sensitivity to its highest).\n"
                     "# cm_per_360: mouse travel for a full turn, as in PC games (Alt+PageUp / Alt+PageDown: 1 less\n"
                     "# / more). mouse_dpi: your mouse's real DPI. vertical_percent: up/down next to left/right.\n"
                     "# carry_ms: movement faster than the game can turn is caught up within this long; the rest\n"
                     "# is dropped. smoothing_ms: how long the view takes to catch up (higher = smoother, later).\n"
                     "# game_fps: the game's frame rate; the stick changes once a frame, so the game sees each step.\n"
                     "cm_per_360=%d\nmouse_dpi=%d\nvertical_percent=%d\ncarry_ms=%d\nsmoothing_ms=%d\ngame_fps=%d\n"
                     "# The game's stick, measured by the turn test (Alt+T in the game): stick_deadzone = the\n"
                     "# smallest push (percent) that moves the view; turn_test = push percent:degrees per second at\n"
                     "# bigger pushes (a point just past the dead zone: the game's slowest turn; slower movement\n"
                     "# pulses the stick). square_deadzone=1 for games that ignore small pushes on each axis apart.\n"
                     "stick_deadzone=%d\nsquare_deadzone=%d\nturn_test=",
                     GI_VERSION, s->v[S_CM360], s->v[S_MOUSEDPI], s->v[S_VERTICAL], s->v[S_CARRY], s->v[S_SMOOTH],
                     s->v[S_FPS], s->v[S_DEADZONE], s->v[S_SQUARE]);
  if (n < 0) return 0;
  for (int i = 0; i < s->nturn && n < size - 64; i++) {
    int m = GI_SNPRINTF(out + n, size - n, "%s%d:%d", i ? "," : "", s->turnPct[i], s->turnRate[i]);
    if (m > 0) n += m;
  }
  int g = GI_SNPRINTF(out + n, size - n,
                       "\n"
                       "# Games that read a USB mouse themselves (Terraria): while one of game_mouse (title IDs) runs,\n"
                       "# the converter leaves the mouse to it and keeps converting the keyboard. mouse_to_game=1:\n"
                       "# leave the mouse to every game (Alt+M switches it).\n"
                       "mouse_to_game=%d\ngame_mouse=",
                       s->v[S_MOUSE2GAME]);
  if (g > 0) n += g;
  for (int i = 0; i < s->ngames && n < size - 64; i++) {
    g = GI_SNPRINTF(out + n, size - n, "%s%s", i ? "," : "", s->games[i]);
    if (g > 0) n += g;
  }
  int m = GI_SNPRINTF(out + n, size - n,
                       "\n"
                       "# How long one mouse wheel step holds its button.\n"
                       "wheel_ms=%d\n"
                       "# 1: turn real controllers off at start (games only read the user's only controller).\n"
                       "turn_off_controller=%d\n"
                       "# Look for keyboards and mice plugged in (or back in) every N seconds; 0 = never.\n"
                       "rescan_seconds=%d\n"
                       "#\n"
                       "# Buttons: button=input[,input...], up to 4; empty = nothing. Inputs: A-Z, 0-9, F1-F24,\n"
                       "# Space, Enter, Escape, Tab, Backspace, Minus, Equal, LeftBracket, RightBracket, Backslash,\n"
                       "# Semicolon, Quote, Grave, Comma, Period, Slash, CapsLock, Insert, Delete, Home, End, PageUp,\n"
                       "# PageDown, Up, Down, Left, Right, KP0-KP9, KPEnter, KPPlus, KPMinus, KPMultiply, KPDivide,\n"
                       "# KPPeriod, KPEqual, KPComma, Ctrl / Shift / Alt / Gui (either side) or LCtrl, RCtrl,\n"
                       "# LShift, RShift, LAlt, RAlt, LGui, RGui, PrintScreen, ScrollLock, Pause, NumLock, Menu,\n"
                       "# IntlBackslash (the extra key by left Shift), IntlHash, Intl1-Intl5, Lang1, Lang2,\n"
                       "# Mouse1 (left), Mouse2 (right), Mouse3 (middle), Mouse4-Mouse8, WheelUp, WheelDown;\n"
                       "# any other key as Key0xNN (its USB usage number).\n"
                       "# start / select: a touch pad click on its right / left third (Start / Select in PS2\n"
                       "# games); touchpad: a click in its middle. stick_*: the left stick.\n"
                       "# Fixed: Ctrl+Alt+End stops the converter, Alt+Delete turns real controllers off,\n"
                       "# Alt+T runs the turn test, Alt+M gives the mouse to the game or takes it back.\n",
                       s->v[S_WHEEL], s->v[S_TURNOFF], s->v[S_RESCAN]);
  if (m < 0) return 0;
  n += m;
  for (int t = 0; t < T_COUNT && n < size - 128; t++) {
    int m = GI_SNPRINTF(out + n, size - n, "%s=", TARGETS[t].key);
    if (m > 0) n += m;
    for (int i = 0; i < MAX_BIND && s->bind[t][i]; i++) {
      char nm[16];
      code_name(s->bind[t][i], nm);
      m = GI_SNPRINTF(out + n, size - n, "%s%s", i ? "," : "", nm);
      if (m > 0) n += m;
    }
    out[n++] = '\n';
    out[n] = 0;
  }
  return n;
}
