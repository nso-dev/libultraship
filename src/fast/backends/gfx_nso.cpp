#ifdef ENABLE_OPENGL
#include "fast/backends/gfx_nso.h"
#include "fast/Fast3dGui.h"
#include "ship/Context.h"
#include <chrono>
#include <cstdlib>

/* Defined by the embedding module (spaghettimod.cpp); weak so other builds link. */
extern "C" void NsoLusHostSize(uint32_t* width, uint32_t* height) __attribute__((weak));
extern "C" uint32_t NsoLusRefreshRate(void) __attribute__((weak));

#if defined(NSO_RLGL)
/* The host window size for Fast3dGui (gfx_sdl2.cpp defined this when it was built in). */
extern "C" bool NsoLusEmbedHost(int* w, int* h) {
    uint32_t hw = 0, hh = 0;
    if (NsoLusHostSize != nullptr) NsoLusHostSize(&hw, &hh);
    if (hw < 1 || hh < 1) return false;
    if (w) *w = (int)hw;
    if (h) *h = (int)hh;
    return true;
}
#endif

namespace Fast {
bool NsoEmbedded() {
    static const bool on = std::getenv("NSO_EMBED_MODE") != nullptr;
    return on;
}

void GfxWindowBackendNSO::Init(const char*, const char*, bool, uint32_t, uint32_t, int32_t, int32_t) {
    mFullScreen = false;
    GuiWindowInitData impl{};
    impl.Backend = WindowBackend::FAST3D_SDL_OPENGL;   /* Fast3dGui skips its SDL/GL ImGui backends here */
    std::dynamic_pointer_cast<Fast::Fast3dGui>(Ship::Context::GetRawInstance()->GetWindow()->GetGui())->Init(impl);
}

void GfxWindowBackendNSO::GetActiveWindowRefreshRate(uint32_t* refreshRate) {
    *refreshRate = NsoLusRefreshRate != nullptr ? NsoLusRefreshRate() : 60;
}

void GfxWindowBackendNSO::GetDimensions(uint32_t* width, uint32_t* height, int32_t* posX, int32_t* posY) {
    uint32_t w = 640, h = 480;
    if (NsoLusHostSize != nullptr) NsoLusHostSize(&w, &h);
    *width = w ? w : 640;
    *height = h ? h : 480;
    *posX = 0;
    *posY = 0;
}

Ship::WindowRect GfxWindowBackendNSO::GetPrimaryMonitorRect() {
    uint32_t w, h; int32_t x, y;
    GetDimensions(&w, &h, &x, &y);
    return { 0, 0, (int32_t)w, (int32_t)h };
}

double GfxWindowBackendNSO::GetTime() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
} // namespace Fast
#endif
