// Gold Input app drawing (see gfx.h). Coverage comes from signed distances for boxes, circles and lines
// (per pixel only near the edges, solid spans in between) and from stb_truetype for paths and glyphs.
#include "gfx.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

// stb_truetype with float vertices: paths keep their sub-pixel positions
#define stbtt_vertex_type float
typedef struct {
    float x, y, cx, cy, cx1, cy1;
    unsigned char type, padding;
} stbtt_vertex;
#define stbtt_vertex stbtt_vertex
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "third_party/stb_truetype.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "third_party/stb_image.h"

namespace gfx {

static_assert(sizeof(Path::V) == sizeof(stbtt_vertex), "path vertex layout");

uint32_t *g_px = nullptr;

namespace {

int cx0 = 0, cy0 = 0, cx1 = W, cy1 = H;  // the clip, pixels [cx0, cx1) x [cy0, cy1)

inline uint32_t pack(uint32_t rgb) { return ((rgb >> 16) & 0xff) | (rgb & 0xff00) | ((rgb & 0xff) << 16); }

inline void put(uint32_t *d, uint32_t src, int a) {
    if (a <= 0)
        return;
    if (a >= 255) {
        *d = src | 0xff000000u;
        return;
    }
    const uint32_t ia = static_cast<uint32_t>(a) + 1, na = 256 - ia, t = *d;
    const uint32_t rb = (((src & 0xff00ffu) * ia + (t & 0xff00ffu) * na) >> 8) & 0xff00ffu;
    const uint32_t g = (((src & 0x00ff00u) * ia + (t & 0x00ff00u) * na) >> 8) & 0x00ff00u;
    *d = 0xff000000u | rb | g;
}

inline void span(int y, int x0, int x1, uint32_t src, int a) {
    x0 = std::max(x0, cx0);
    x1 = std::min(x1, cx1);
    if (y < cy0 || y >= cy1 || x0 >= x1 || a <= 0)
        return;
    uint32_t *p = g_px + static_cast<size_t>(y) * W + x0;
    if (a >= 255) {
        const uint32_t v = src | 0xff000000u;
        for (int x = x0; x < x1; x++)
            *p++ = v;
    } else {
        for (int x = x0; x < x1; x++)
            put(p++, src, a);
    }
}

inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// signed distance to a rounded box centred at (bx, by), half sizes hw, hh, corner r
inline float sd_box(float px, float py, float bx, float by, float hw, float hh, float r) {
    const float qx = std::fabs(px - bx) - (hw - r), qy = std::fabs(py - by) - (hh - r);
    const float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

// the half width of the part of row yc that is surely inside the rounded box (-1: none)
inline float solid_half(float yc, float by, float hw, float hh, float r) {
    const float dy = std::fabs(yc - by) + 0.5f;  // the row's far edge
    if (dy > hh)
        return -1;
    const float core = hh - r;
    if (dy <= core)
        return hw;
    const float e = dy - core;
    return (hw - r) + std::sqrt(std::max(0.0f, r * r - e * e));
}

struct FontData {
    std::vector<unsigned char> data;
    stbtt_fontinfo info{};
    bool ok = false;
    float capUnits = 0;  // height of 'H' in font units
};
FontData s_fonts[NFONTS];

struct Glyph {
    int x0 = 0, y0 = 0, w = 0, h = 0;
    float adv = 0;
    std::vector<unsigned char> bmp;
};
std::unordered_map<uint64_t, Glyph> s_glyphs;

bool read_file(const std::string &path, std::vector<unsigned char> &out) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? static_cast<size_t>(n) : 0);
    const bool ok = n > 0 && fread(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

int utf8(const char *&s) {
    const unsigned char c = static_cast<unsigned char>(*s++);
    if (c < 0x80)
        return c;
    int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    int cp = c & (0x3f >> n);
    for (; n > 0 && (*s & 0xc0) == 0x80; n--)
        cp = (cp << 6) | (*s++ & 0x3f);
    return cp;
}

// the font that has the codepoint: f, else the others
Font has(Font f, int cp) {
    if (s_fonts[f].ok && stbtt_FindGlyphIndex(&s_fonts[f].info, cp))
        return f;
    for (int i = 0; i < NFONTS; i++)
        if (s_fonts[i].ok && stbtt_FindGlyphIndex(&s_fonts[i].info, cp))
            return static_cast<Font>(i);
    return f;
}

const Glyph &glyph(Font f, float size, int cp) {
    f = has(f, cp);
    const uint64_t key = (static_cast<uint64_t>(f) << 56) | (static_cast<uint64_t>(size * 8) << 24) | static_cast<uint32_t>(cp);
    auto it = s_glyphs.find(key);
    if (it != s_glyphs.end())
        return it->second;
    Glyph g;
    FontData &fd = s_fonts[f];
    if (fd.ok) {
        const float sc = stbtt_ScaleForMappingEmToPixels(&fd.info, size);
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&fd.info, cp, &adv, &lsb);
        g.adv = adv * sc;
        int x0, y0, x1, y1;
        stbtt_GetCodepointBitmapBox(&fd.info, cp, sc, sc, &x0, &y0, &x1, &y1);
        g.x0 = x0;
        g.y0 = y0;
        g.w = x1 - x0;
        g.h = y1 - y0;
        if (g.w > 0 && g.h > 0) {
            g.bmp.resize(static_cast<size_t>(g.w) * g.h);
            stbtt_MakeCodepointBitmap(&fd.info, g.bmp.data(), g.w, g.h, g.w, sc, sc, cp);
        }
    }
    return s_glyphs.emplace(key, std::move(g)).first->second;
}

}  // namespace

Col mix(Col a, Col b, float t) {
    t = clamp01(t);
    auto ch = [&](int sh) {
        const float va = (a.rgb >> sh) & 0xff, vb = (b.rgb >> sh) & 0xff;
        return static_cast<uint32_t>(va + (vb - va) * t + 0.5f) << sh;
    };
    return {ch(16) | ch(8) | ch(0), static_cast<uint8_t>(a.a + (b.a - a.a) * t + 0.5f)};
}

bool init(const std::string &assetDir) {
    static const char *files[NFONTS] = {"fonts/Roboto-Regular.ttf", "fonts/Roboto-Bold.ttf", "fonts/LiberationMono-Bold.ttf"};
    bool all = true;
    for (int i = 0; i < NFONTS; i++) {
        FontData &fd = s_fonts[i];
        fd.ok = read_file(assetDir + files[i], fd.data) && stbtt_InitFont(&fd.info, fd.data.data(), 0);
        if (fd.ok) {
            int x0, y0, x1, y1;
            if (stbtt_GetCodepointBox(&fd.info, 'H', &x0, &y0, &x1, &y1))
                fd.capUnits = static_cast<float>(y1);
        }
        all = all && fd.ok;
    }
    return all;
}

void clear(uint32_t rgb) {
    const uint32_t v = pack(rgb) | 0xff000000u;
    std::fill(g_px, g_px + static_cast<size_t>(W) * H, v);
}

void clip(float x, float y, float w, float h) {
    cx0 = std::max(0, static_cast<int>(std::floor(x)));
    cy0 = std::max(0, static_cast<int>(std::floor(y)));
    cx1 = std::min(W, static_cast<int>(std::ceil(x + w)));
    cy1 = std::min(H, static_cast<int>(std::ceil(y + h)));
}

void unclip() {
    cx0 = cy0 = 0;
    cx1 = W;
    cy1 = H;
}

void rect(float x, float y, float w, float h, Col c) {
    const int y0 = static_cast<int>(std::lround(y)), y1 = static_cast<int>(std::lround(y + h));
    const int x0 = static_cast<int>(std::lround(x)), x1 = static_cast<int>(std::lround(x + w));
    const uint32_t src = pack(c.rgb);
    for (int py = y0; py < y1; py++)
        span(py, x0, x1, src, c.a);
}

void rrect(float x, float y, float w, float h, float r, Col c, Col bottom, bool grad) {
    if (w <= 0 || h <= 0 || (c.a == 0 && (!grad || bottom.a == 0)))
        return;
    r = std::max(0.0f, std::min(r, std::min(w, h) * 0.5f));
    const float bx = x + w * 0.5f, by = y + h * 0.5f, hw = w * 0.5f, hh = h * 0.5f;
    const int y0 = std::max(cy0, static_cast<int>(std::floor(y))), y1 = std::min(cy1, static_cast<int>(std::ceil(y + h)));
    const int X0 = std::max(cx0, static_cast<int>(std::floor(x))), X1 = std::min(cx1, static_cast<int>(std::ceil(x + w)));
    for (int py = y0; py < y1; py++) {
        const float yc = py + 0.5f;
        Col col = grad ? mix(c, bottom, (yc - y) / h) : c;
        const uint32_t src = pack(col.rgb);
        const float sh = solid_half(yc, by, hw, hh, r);
        int s0 = X1, s1 = X1;  // the solid span
        if (sh > 0) {
            s0 = std::max(X0, static_cast<int>(std::ceil(bx - sh)));
            s1 = std::min(X1, static_cast<int>(std::floor(bx + sh)));
            if (s1 <= s0)
                s0 = s1 = X1;
        }
        uint32_t *row = g_px + static_cast<size_t>(py) * W;
        for (int px = X0; px < X1; px++) {
            if (px == s0) {
                span(py, s0, s1, src, col.a);
                px = s1 - 1;
                continue;
            }
            const float cov = clamp01(0.5f - sd_box(px + 0.5f, yc, bx, by, hw, hh, r));
            if (cov > 0)
                put(row + px, src, static_cast<int>(cov * col.a + 0.5f));
        }
    }
}

void rrect_line(float x, float y, float w, float h, float r, float lw, Col c) {
    if (w <= 0 || h <= 0 || c.a == 0)
        return;
    r = std::max(0.0f, std::min(r, std::min(w, h) * 0.5f));
    const float bx = x + w * 0.5f, by = y + h * 0.5f, hw = w * 0.5f, hh = h * 0.5f;
    const float ihw = hw - lw, ihh = hh - lw, ir = std::max(0.0f, r - lw);
    const uint32_t src = pack(c.rgb);
    const int y0 = std::max(cy0, static_cast<int>(std::floor(y))), y1 = std::min(cy1, static_cast<int>(std::ceil(y + h)));
    const int X0 = std::max(cx0, static_cast<int>(std::floor(x))), X1 = std::min(cx1, static_cast<int>(std::ceil(x + w)));
    for (int py = y0; py < y1; py++) {
        const float yc = py + 0.5f;
        // pixels surely inside the inner box: nothing to draw
        int s0 = X1, s1 = X1;
        if (ihw > 0 && ihh > 0) {
            const float sh = solid_half(yc, by, ihw, ihh, ir);
            if (sh > 0) {
                s0 = std::max(X0, static_cast<int>(std::ceil(bx - sh)));
                s1 = std::min(X1, static_cast<int>(std::floor(bx + sh)));
                if (s1 <= s0)
                    s0 = s1 = X1;
            }
        }
        uint32_t *row = g_px + static_cast<size_t>(py) * W;
        for (int px = X0; px < X1; px++) {
            if (px == s0) {
                px = s1 - 1;
                continue;
            }
            const float xc = px + 0.5f;
            float cov = clamp01(0.5f - sd_box(xc, yc, bx, by, hw, hh, r));
            if (cov <= 0)
                continue;
            if (ihw > 0 && ihh > 0)
                cov -= clamp01(0.5f - sd_box(xc, yc, bx, by, ihw, ihh, ir));
            if (cov > 0)
                put(row + px, src, static_cast<int>(cov * c.a + 0.5f));
        }
    }
}

void panel(float x, float y, float w, float h, float r, uint32_t fillc, uint32_t border, float lw) {
    rrect(x, y, w, h, r, C(border));
    rrect(x + lw, y + lw, w - 2 * lw, h - 2 * lw, std::max(0.0f, r - lw), C(fillc));
}

void line(float x0, float y0, float x1, float y1, float lw, Col c) {
    if (c.a == 0)
        return;
    const float hwid = lw * 0.5f, dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    const uint32_t src = pack(c.rgb);
    const float e = hwid + 1.5f;
    const int ya = std::max(cy0, static_cast<int>(std::floor(std::min(y0, y1) - e)));
    const int yb = std::min(cy1, static_cast<int>(std::ceil(std::max(y0, y1) + e)));
    for (int py = ya; py < yb; py++) {
        const float yc = py + 0.5f;
        // the centre line's x range over this row, widened by the half width
        float xa, xb;
        if (std::fabs(dy) < 1e-3f) {
            xa = std::min(x0, x1);
            xb = std::max(x0, x1);
        } else {
            auto at = [&](float yy) {
                float t = (yy - y0) / dy;
                t = clamp01(t);
                return x0 + dx * t;
            };
            const float p = at(yc - e), q = at(yc + e);
            xa = std::min(p, q);
            xb = std::max(p, q);
        }
        const int X0 = std::max(cx0, static_cast<int>(std::floor(xa - e))), X1 = std::min(cx1, static_cast<int>(std::ceil(xb + e)));
        uint32_t *row = g_px + static_cast<size_t>(py) * W;
        for (int px = X0; px < X1; px++) {
            const float xc = px + 0.5f;
            float t = len2 > 0 ? ((xc - x0) * dx + (yc - y0) * dy) / len2 : 0;
            t = clamp01(t);
            const float qx = xc - (x0 + dx * t), qy = yc - (y0 + dy * t);
            const float d = std::sqrt(qx * qx + qy * qy) - hwid;
            const float cov = clamp01(0.5f - d);
            if (cov > 0)
                put(row + px, src, static_cast<int>(cov * c.a + 0.5f));
        }
    }
}

void dashed(float x, float y, float w, float h, float r, float lw, float dash, float gap, Col c) {
    const float o = lw * 0.5f;
    auto run = [&](float ax, float ay, float bx, float by) {
        const float len = std::hypot(bx - ax, by - ay);
        if (len <= 0)
            return;
        for (float s = 0; s < len; s += dash + gap) {
            const float e = std::min(len, s + dash);
            line(ax + (bx - ax) * s / len, ay + (by - ay) * s / len, ax + (bx - ax) * e / len, ay + (by - ay) * e / len, lw, c);
        }
    };
    run(x + r, y + o, x + w - r, y + o);
    run(x + r, y + h - o, x + w - r, y + h - o);
    run(x + o, y + r, x + o, y + h - r);
    run(x + w - o, y + r, x + w - o, y + h - r);
    if (r > 0) {
        // the corners, solid
        clip(x, y, r, r);
        rrect_line(x, y, w, h, r, lw, c);
        clip(x + w - r, y, r, r);
        rrect_line(x, y, w, h, r, lw, c);
        clip(x, y + h - r, r, r);
        rrect_line(x, y, w, h, r, lw, c);
        clip(x + w - r, y + h - r, r, r);
        rrect_line(x, y, w, h, r, lw, c);
        unclip();
    }
}

// ---- paths ----
Path &Path::move(float x, float y) {
    v.push_back({x, y, 0, 0, 0, 0, STBTT_vmove, 0});
    return *this;
}
Path &Path::line(float x, float y) {
    v.push_back({x, y, 0, 0, 0, 0, STBTT_vline, 0});
    return *this;
}
Path &Path::quad(float cx, float cy, float x, float y) {
    v.push_back({x, y, cx, cy, 0, 0, STBTT_vcurve, 0});
    return *this;
}
Path &Path::cubic(float c1x, float c1y, float c2x, float c2y, float x, float y) {
    v.push_back({x, y, c1x, c1y, c2x, c2y, STBTT_vcubic, 0});
    return *this;
}
Path &Path::arc(float cx, float cy, float r, float a0, float a1, bool first) {
    const int n = std::max(4, static_cast<int>(std::fabs(a1 - a0) * r / 3));
    for (int i = 0; i <= n; i++) {
        const float a = a0 + (a1 - a0) * i / n;
        const float px = cx + std::cos(a) * r, py = cy + std::sin(a) * r;
        if (i == 0 && first)
            move(px, py);
        else
            line(px, py);
    }
    return *this;
}

Path &Path::svg(const char *d, float s, float ox, float oy, float rot, float tx, float ty) {
    const float cs = std::cos(rot), sn = std::sin(rot);
    auto map = [&](float x, float y, float &mx, float &my) {
        const float rx = x * cs - y * sn, ry = x * sn + y * cs;
        mx = ox + (tx + rx) * s;
        my = oy + (ty + ry) * s;
    };
    char cmd = 0;
    float curX = 0, curY = 0, startX = 0, startY = 0;  // in source units
    auto num = [&](float &out) {
        while (*d == ' ' || *d == ',' || *d == '\n' || *d == '\t')
            d++;
        char *end = nullptr;
        out = std::strtof(d, &end);
        if (end == d)
            return false;
        d = end;
        return true;
    };
    while (*d) {
        while (*d == ' ' || *d == ',' || *d == '\n' || *d == '\t')
            d++;
        if (!*d)
            break;
        if ((*d >= 'A' && *d <= 'Z') || (*d >= 'a' && *d <= 'z'))
            cmd = *d++;
        float a, b, c2, d2, e, f;
        float m0, m1, m2, m3, m4, m5;
        switch (cmd) {
        case 'M':
            if (!num(a) || !num(b))
                return *this;
            map(a, b, m0, m1);
            move(m0, m1);
            curX = startX = a;
            curY = startY = b;
            cmd = 'L';
            break;
        case 'L':
            if (!num(a) || !num(b))
                return *this;
            map(a, b, m0, m1);
            line(m0, m1);
            curX = a;
            curY = b;
            break;
        case 'H':
            if (!num(a))
                return *this;
            map(a, curY, m0, m1);
            line(m0, m1);
            curX = a;
            break;
        case 'V':
            if (!num(b))
                return *this;
            map(curX, b, m0, m1);
            line(m0, m1);
            curY = b;
            break;
        case 'Q':
            if (!num(a) || !num(b) || !num(c2) || !num(d2))
                return *this;
            map(a, b, m0, m1);
            map(c2, d2, m2, m3);
            quad(m0, m1, m2, m3);
            curX = c2;
            curY = d2;
            break;
        case 'C':
            if (!num(a) || !num(b) || !num(c2) || !num(d2) || !num(e) || !num(f))
                return *this;
            map(a, b, m0, m1);
            map(c2, d2, m2, m3);
            map(e, f, m4, m5);
            cubic(m0, m1, m2, m3, m4, m5);
            curX = e;
            curY = f;
            break;
        case 'Z':
        case 'z':
            curX = startX;
            curY = startY;
            break;
        default:
            return *this;
        }
    }
    return *this;
}

void fill(const Path &p, Col c) {
    if (p.v.empty() || c.a == 0)
        return;
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    for (const Path::V &q : p.v) {
        minx = std::min({minx, q.x, q.type >= STBTT_vcurve ? q.cx : q.x, q.type == STBTT_vcubic ? q.cx1 : q.x});
        maxx = std::max({maxx, q.x, q.type >= STBTT_vcurve ? q.cx : q.x, q.type == STBTT_vcubic ? q.cx1 : q.x});
        miny = std::min({miny, q.y, q.type >= STBTT_vcurve ? q.cy : q.y, q.type == STBTT_vcubic ? q.cy1 : q.y});
        maxy = std::max({maxy, q.y, q.type >= STBTT_vcurve ? q.cy : q.y, q.type == STBTT_vcubic ? q.cy1 : q.y});
    }
    const int x0 = std::max(cx0, static_cast<int>(std::floor(minx)) - 1), y0 = std::max(cy0, static_cast<int>(std::floor(miny)) - 1);
    const int x1 = std::min(cx1, static_cast<int>(std::ceil(maxx)) + 1), y1 = std::min(cy1, static_cast<int>(std::ceil(maxy)) + 1);
    if (x1 <= x0 || y1 <= y0)
        return;
    const int w = x1 - x0, h = y1 - y0;
    std::vector<unsigned char> cov(static_cast<size_t>(w) * h, 0);
    stbtt__bitmap bm;
    bm.w = w;
    bm.h = h;
    bm.stride = w;
    bm.pixels = cov.data();
    std::vector<stbtt_vertex> verts(p.v.size());
    std::memcpy(verts.data(), p.v.data(), p.v.size() * sizeof(stbtt_vertex));
    stbtt_Rasterize(&bm, 0.2f, verts.data(), static_cast<int>(verts.size()), 1, 1, 0, 0, x0, y0, 0, nullptr);
    const uint32_t src = pack(c.rgb);
    for (int y = 0; y < h; y++) {
        uint32_t *row = g_px + static_cast<size_t>(y0 + y) * W + x0;
        const unsigned char *cv = cov.data() + static_cast<size_t>(y) * w;
        for (int x = 0; x < w; x++)
            if (cv[x])
                put(row + x, src, (cv[x] * c.a + 127) / 255);
    }
}

// ---- images ----
bool load(Image &img, const std::string &path) {
    std::vector<unsigned char> file;
    if (!read_file(path, file))
        return false;
    int w = 0, h = 0, n = 0;
    unsigned char *data = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &n, 4);
    if (!data)
        return false;
    img.w = w;
    img.h = h;
    img.px.resize(static_cast<size_t>(w) * h);
    std::memcpy(img.px.data(), data, img.px.size() * 4);  // R, G, B, A bytes = 0xAABBGGRR
    stbi_image_free(data);
    return true;
}

void draw(const Image &img, float fx, float fy, int alpha) {
    const int x = static_cast<int>(std::lround(fx)), y = static_cast<int>(std::lround(fy));
    const int ya = std::max(cy0, y), yb = std::min(cy1, y + img.h), xa = std::max(cx0, x), xb = std::min(cx1, x + img.w);
    for (int py = ya; py < yb; py++) {
        const uint32_t *s = img.px.data() + static_cast<size_t>(py - y) * img.w + (xa - x);
        uint32_t *d = g_px + static_cast<size_t>(py) * W + xa;
        for (int px = xa; px < xb; px++, s++, d++) {
            const int a = static_cast<int>(*s >> 24) * alpha / 255;
            put(d, *s & 0xffffffu, a);
        }
    }
}

void draw_tint(const Image &img, float fx, float fy, Col c) {
    const int x = static_cast<int>(std::lround(fx)), y = static_cast<int>(std::lround(fy));
    const uint32_t src = pack(c.rgb);
    const int ya = std::max(cy0, y), yb = std::min(cy1, y + img.h), xa = std::max(cx0, x), xb = std::min(cx1, x + img.w);
    for (int py = ya; py < yb; py++) {
        const uint32_t *s = img.px.data() + static_cast<size_t>(py - y) * img.w + (xa - x);
        uint32_t *d = g_px + static_cast<size_t>(py) * W + xa;
        for (int px = xa; px < xb; px++, s++, d++)
            put(d, src, static_cast<int>(*s >> 24) * c.a / 255);
    }
}

// ---- text ----
float text(Font f, float size, float x, float base, const char *s, Col c) {
    const uint32_t src = pack(c.rgb);
    const int by = static_cast<int>(std::lround(base));
    while (*s) {
        const int cp = utf8(s);
        const Glyph &g = glyph(f, size, cp);
        if (!g.bmp.empty()) {
            const int gx = static_cast<int>(std::lround(x)) + g.x0, gy = by + g.y0;
            for (int yy = 0; yy < g.h; yy++) {
                const int py = gy + yy;
                if (py < cy0 || py >= cy1)
                    continue;
                const unsigned char *cv = g.bmp.data() + static_cast<size_t>(yy) * g.w;
                uint32_t *row = g_px + static_cast<size_t>(py) * W;
                for (int xx = 0; xx < g.w; xx++) {
                    const int px = gx + xx;
                    if (cv[xx] && px >= cx0 && px < cx1)
                        put(row + px, src, (cv[xx] * c.a + 127) / 255);
                }
            }
        }
        x += g.adv;
    }
    return x;
}

float text_w(Font f, float size, const char *s) {
    float w = 0;
    while (*s)
        w += glyph(f, size, utf8(s)).adv;
    return w;
}

float cap_h(Font f, float size) {
    const FontData &fd = s_fonts[f];
    if (!fd.ok || fd.capUnits <= 0)
        return size * 0.7f;
    return fd.capUnits * stbtt_ScaleForMappingEmToPixels(&fd.info, size);
}

float text_at(Font f, float size, float x, float cy, const char *s, Col c, Align a) {
    const float w = text_w(f, size, s);
    if (a == CENTER)
        x -= w * 0.5f;
    else if (a == RIGHT)
        x -= w;
    return text(f, size, x, cy + cap_h(f, size) * 0.5f, s, c);
}

int wrap(Font f, float size, float x, float base, float maxw, float lineh, const char *s, Col c, int maxLines) {
    std::string line, word;
    int lines = 0;
    auto flush = [&]() {
        if (lines < maxLines)
            text(f, size, x, base + lines * lineh, line.c_str(), c);
        lines++;
        line.clear();
    };
    const char *p = s;
    while (true) {
        const char ch = *p;
        if (ch == ' ' || ch == '\n' || ch == 0) {
            if (!word.empty()) {
                std::string trial = line.empty() ? word : line + " " + word;
                if (!line.empty() && text_w(f, size, trial.c_str()) > maxw) {
                    flush();
                    line = word;
                } else {
                    line = trial;
                }
                word.clear();
            }
            if (ch == '\n')
                flush();
            if (ch == 0)
                break;
        } else {
            word += ch;
        }
        p++;
    }
    if (!line.empty())
        flush();
    return lines;
}

}  // namespace gfx
