// Gold Input app on the PS4: the canvas goes to two scan-out buffers (memcpy, then a vsync flip), the
// user's pad drives the app. Same screen code as the PC preview (app.cpp).
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sys/types.h>
#include <unistd.h>

#include "app.h"
#include "gfx.h"

extern "C" {
int sceUserServiceInitialize(void *params);
int sceUserServiceGetInitialUser(int *user);
int scePadInit(void);
int scePadOpen(int userId, int type, int index, void *param);
int scePadReadState(int handle, void *data);
int sceVideoOutOpen(int userId, int type, int index, const void *param);
void sceVideoOutSetBufferAttribute(void *attr, uint32_t format, uint32_t tiling, uint32_t aspect, uint32_t w, uint32_t h, uint32_t pitch);
int sceVideoOutRegisterBuffers(int handle, int start, void *const *addrs, int count, const void *attr);
int sceVideoOutSubmitFlip(int handle, int index, unsigned mode, int64_t arg);
int sceVideoOutGetFlipStatus(int handle, void *status);
int sceSystemServiceHideSplashScreen(void);
int sceKernelAllocateDirectMemory(off_t start, off_t end, size_t len, size_t align, int type, off_t *phys);
int sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, off_t phys, size_t align);
size_t sceKernelGetDirectMemorySize(void);
}

namespace {

int g_video = -1;
uint32_t *g_buffers[2];
int g_current = 0;
int64_t g_flips = 0;

bool screen_open() {
    g_video = sceVideoOutOpen(0xff, 0, 0, nullptr);
    if (g_video < 0)
        return false;
    constexpr size_t SIZE = 8ull << 20;
    off_t phys = 0;
    void *base = nullptr;
    if (sceKernelAllocateDirectMemory(0, static_cast<off_t>(sceKernelGetDirectMemorySize()), 2 * SIZE, 2 << 20, 3 /* WC garlic */, &phys) != 0 ||
        sceKernelMapDirectMemory(&base, 2 * SIZE, 0x33, 0, phys, 2 << 20) != 0)
        return false;
    g_buffers[0] = static_cast<uint32_t *>(base);
    g_buffers[1] = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(base) + SIZE);
    void *addrs[2] = {g_buffers[0], g_buffers[1]};
    alignas(16) uint8_t attr[64] = {};
    sceVideoOutSetBufferAttribute(attr, 0x80000000u /* A8B8G8R8 sRGB */, 1 /* linear */, 0, gfx::W, gfx::H, gfx::W);
    return sceVideoOutRegisterBuffers(g_video, 0, addrs, 2, attr) >= 0;
}

void screen_flip() {
    if (g_flips) {
        for (int i = 0; i < 80; i++) {
            struct {
                uint64_t count, processTime, tsc;
                int64_t flipArg;
                uint64_t submitTsc, reserved0;
                int32_t gcQueueNum, flipPendingNum, currentBuffer;
                uint32_t reserved1;
            } st{};
            if (sceVideoOutGetFlipStatus(g_video, &st) < 0 || st.flipArg >= g_flips)
                break;
            usleep(500);
        }
    }
    memcpy(g_buffers[g_current], gfx::g_px, static_cast<size_t>(gfx::W) * gfx::H * 4);
    __builtin_ia32_sfence();
    sceVideoOutSubmitFlip(g_video, g_current, 1 /* vsync */, ++g_flips);
    if (g_flips == 1)
        sceSystemServiceHideSplashScreen();
    g_current ^= 1;
}

double seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

}  // namespace

int main() {
    sceUserServiceInitialize(nullptr);
    int user = -1;
    sceUserServiceGetInitialUser(&user);
    if (!app::init("/app0/", ""))
        printf("gi-app: some assets are missing\n");
    if (!screen_open())
        printf("gi-app: no screen\n");
    scePadInit();
    int pad = scePadOpen(user, 0, 0, nullptr);
    double padRetry = 0;
    while (true) {
        PadState ps;
        const double now = seconds();
        if (pad < 0 && now >= padRetry) {
            pad = scePadOpen(user, 0, 0, nullptr);
            padRetry = now + 1;
        }
        alignas(16) uint8_t data[128] = {};
        if (pad >= 0 && scePadReadState(pad, data) == 0) {
            memcpy(&ps.buttons, data, 4);
            ps.lx = data[4];
            ps.ly = data[5];
            ps.rx = data[6];
            ps.ry = data[7];
            ps.ok = true;
        }
        if (app::frame(ps, now) && g_video >= 0)
            screen_flip();
        else
            usleep(16000);
    }
    return 0;
}
