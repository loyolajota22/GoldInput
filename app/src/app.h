// Gold Input app: screens and logic, independent of the platform (ps4_main.cpp shows the canvas and reads
// the pad; pc/ renders screens to PNG files for checking).
#pragma once
#include <cstdint>
#include <string>

struct PadState {
    uint32_t buttons = 0;  // ScePadData.buttons
    uint8_t lx = 128, ly = 128, rx = 128, ry = 128;
    bool ok = false;
};

namespace app {
// app0: the folder with assets/ and goldinput.bin ("/app0/" on the PS4); data: what goes before /data/goldinput
// ("" on the PS4)
bool init(const std::string &app0, const std::string &data);
// one frame: true when the canvas (gfx::g_px) was redrawn
bool frame(const PadState &pad, double now);
// PC preview: puts the app in a named state (see app.cpp)
void preview(const char *what);
}  // namespace app
