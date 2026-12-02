#pragma once
/* NSO: a window backend with no window. The host (NSO, or its mk64run test runner) owns the
 * raylib window and the GL context; this backend reports the host's picture size and does
 * nothing on swap, so Fast3D draws into a texture the host composites (no SDL video, no
 * hidden window, no glReadPixels). Selected when NSO_EMBED_MODE is set. */
#include "gfx_window_manager_api.h"

namespace Fast {
bool NsoEmbedded();

class GfxWindowBackendNSO final : public GfxWindowBackend {
  public:
    void Init(const char* gameName, const char* apiName, bool startFullScreen, uint32_t width, uint32_t height,
              int32_t posX, int32_t posY) override;
    void Close() override {}
    void SetKeyboardCallbacks(bool (*onKeyDown)(int), bool (*onKeyUp)(int), void (*onAllKeysUp)()) override {
        mOnKeyDown = onKeyDown; mOnKeyUp = onKeyUp; mOnAllKeysUp = onAllKeysUp;
    }
    void SetMouseCallbacks(bool (*down)(int), bool (*up)(int)) override { mOnMouseButtonDown = down; mOnMouseButtonUp = up; }
    void SetFullscreenChangedCallback(void (*cb)(bool)) override { mOnFullscreenChanged = cb; }
    void SetFullscreen(bool) override {}
    void GetActiveWindowRefreshRate(uint32_t* refreshRate) override;
    void SetCursorVisibility(bool) override {}
    void SetMousePos(int32_t, int32_t) override {}
    void GetMousePos(int32_t* x, int32_t* y) override { *x = 0; *y = 0; }
    void GetMouseDelta(int32_t* x, int32_t* y) override { *x = 0; *y = 0; }
    void GetMouseWheel(float* x, float* y) override { *x = 0; *y = 0; }
    bool GetMouseState(uint32_t) override { return false; }
    void SetMouseCapture(bool) override {}
    bool IsMouseCaptured() override { return false; }
    void GetDimensions(uint32_t* width, uint32_t* height, int32_t* posX, int32_t* posY) override;
    void SetDimensions(uint32_t, uint32_t, int32_t, int32_t) override {}
    Ship::WindowRect GetPrimaryMonitorRect() override;
    void HandleEvents() override {}
    bool IsFrameReady() override { return true; }
    void SwapBuffersBegin() override {}
    void SwapBuffersEnd() override {}
    double GetTime() override;
    int GetTargetFps() override { return (int)mTargetFps; }
    void SetTargetFps(int fps) override { mTargetFps = fps; }
    void SetMaxFrameLatency(int) override {}
    const char* GetKeyName(int) override { return ""; }
    bool CanDisableVsync() override { return false; }
    bool IsRunning() override { return mIsRunning; }
    void Destroy() override { mIsRunning = false; }
    bool IsFullscreen() override { return false; }

  private:
    void (*mOnAllKeysUp)() = nullptr;
};
} // namespace Fast
