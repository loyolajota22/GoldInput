// Gold Input app: a CPU canvas (1920 x 1080, 0xAABBGGRR like the PS4's A8B8G8R8 scan-out buffer) with
// antialiased rounded rectangles, circles, rings, lines and filled paths, PNG images and TrueType text.
// The same code renders on the PC (app/pc) for checking screens.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gfx {

constexpr int W = 1920, H = 1080;

struct Col {
    uint32_t rgb;  // 0xRRGGBB
    uint8_t a;
};
inline constexpr Col C(uint32_t rgb, int a = 255) { return {rgb, static_cast<uint8_t>(a < 0 ? 0 : a > 255 ? 255 : a)}; }
Col mix(Col a, Col b, float t);  // a..b

extern uint32_t *g_px;  // the canvas, W * H

bool init(const std::string &assetDir);
void clear(uint32_t rgb);
void clip(float x, float y, float w, float h);
void unclip();

void rect(float x, float y, float w, float h, Col c);
void rrect(float x, float y, float w, float h, float r, Col c, Col bottom = {0, 0}, bool grad = false);
inline void rrect_v(float x, float y, float w, float h, float r, Col top, Col bottom) { rrect(x, y, w, h, r, top, bottom, true); }
void rrect_line(float x, float y, float w, float h, float r, float lw, Col c);  // a border inside the box
inline void circle(float cx, float cy, float r, Col c) { rrect(cx - r, cy - r, 2 * r, 2 * r, r, c); }
inline void ring(float cx, float cy, float r, float lw, Col c) { rrect_line(cx - r, cy - r, 2 * r, 2 * r, r, lw, c); }
void line(float x0, float y0, float x1, float y1, float lw, Col c);
// a panel: fill with a border (opaque colours)
void panel(float x, float y, float w, float h, float r, uint32_t fill, uint32_t border, float lw = 1);
// a dashed border (rounded corners drawn solid)
void dashed(float x, float y, float w, float h, float r, float lw, float dash, float gap, Col c);

// paths (absolute coordinates); filled with stb_truetype's rasterizer (nonzero-ish: contours that
// overlap the same way join, opposite ways cut holes)
struct Path {
    struct V {
        float x, y, cx, cy, cx1, cy1;
        unsigned char type, pad;
    };
    std::vector<V> v;
    Path &move(float x, float y);
    Path &line(float x, float y);
    Path &quad(float cx, float cy, float x, float y);
    Path &cubic(float c1x, float c1y, float c2x, float c2y, float x, float y);
    Path &arc(float cx, float cy, float r, float a0, float a1, bool first);  // radians, as lines
    // absolute SVG commands M L H V Q C Z: a point is rotated by rot (radians) about the origin, moved by
    // (tx, ty), then mapped to x' = ox + x * s, y' = oy + y * s
    Path &svg(const char *d, float s = 1, float ox = 0, float oy = 0, float rot = 0, float tx = 0, float ty = 0);
};
void fill(const Path &p, Col c);

struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;  // straight alpha
};
bool load(Image &img, const std::string &path);
void draw(const Image &img, float x, float y, int alpha = 255);
void draw_tint(const Image &img, float x, float y, Col c);  // the image's alpha, coloured c

enum Font { REG, BOLD, MONO, NFONTS };
enum Align { LEFT, CENTER, RIGHT };
// x, baseline; returns the x after the text
float text(Font f, float size, float x, float base, const char *s, Col c);
float text_w(Font f, float size, const char *s);
// the text centred on cy (by capital height), aligned at x
float text_at(Font f, float size, float x, float cy, const char *s, Col c, Align a = LEFT);
// words wrapped at maxw; returns the number of lines
int wrap(Font f, float size, float x, float base, float maxw, float lineh, const char *s, Col c, int maxLines = 99);
float cap_h(Font f, float size);

}  // namespace gfx
