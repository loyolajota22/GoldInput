// PC preview of the Gold Input app's screens: renders named states to PNG files (no console needed).
//   pc/build.sh  (WSL) -> pc/out/<state>.png
#include <cstdio>
#include <ctime>
#include <string>
#include <sys/stat.h>

#include "../src/app.h"
#include "../src/gfx.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "../src/third_party/stb_image_write.h"

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: gi_preview <app0 dir/> <data root> <out dir> [state...]\n");
        return 1;
    }
    const std::string app0 = argv[1], data = argv[2], out = argv[3];
    // a running converter: its status file, written now
    mkdir((data + "/data").c_str(), 0777);
    mkdir((data + "/data/goldinput").c_str(), 0777);
    if (FILE *f = fopen((data + "/data/goldinput/status").c_str(), "w")) {
        fprintf(f, "version=00.10\ntime=%ld\npad=0xd0300\nuser=0x10000000\ncontrollers_off=1\ncm_per_360=30\ncapturing=0\n"
                   "mouse_given=0\nmouse_game=\n"
                   "turn_test=0\ndevice=mouse 046d:c08b 0 running\ndevice=keyboard 1532:023f 0 running\n",
                static_cast<long>(time(nullptr)));
        fclose(f);
    }
    if (!app::init(app0, data))
        fprintf(stderr, "some assets are missing\n");
    PadState pad;
    pad.ok = true;
    app::frame(pad, 100.0);
    mkdir(out.c_str(), 0777);
    for (int i = 4; i < argc; i++) {
        app::preview(argv[i]);
        const std::string path = out + "/" + argv[i] + ".png";
        // the canvas is R, G, B, A bytes
        if (!stbi_write_png(path.c_str(), gfx::W, gfx::H, 4, gfx::g_px, gfx::W * 4))
            fprintf(stderr, "couldn't write %s\n", path.c_str());
        else
            printf("%s\n", path.c_str());
    }
    return 0;
}
