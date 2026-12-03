#include "libultraship/bridge/windowbridge.h"
#include "ship/window/Window.h"
#include "ship/Context.h"

extern "C" {

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
uint32_t WindowGetWidth() { return 0; }
#else
uint32_t WindowGetWidth() {
    return Ship::Context::GetRawInstance()->GetWindow()->GetWidth();
}
#endif

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
uint32_t WindowGetHeight() { return 0; }
#else
uint32_t WindowGetHeight() {
    return Ship::Context::GetRawInstance()->GetWindow()->GetHeight();
}
#endif

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
float WindowGetAspectRatio() { return 4.0f / 3.0f; }
#else
float WindowGetAspectRatio() {
    return Ship::Context::GetRawInstance()->GetWindow()->GetCurrentAspectRatio();
}
#endif

bool WindowIsRunning() {
    return Ship::Context::GetRawInstance()->GetWindow()->IsRunning();
}

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
int32_t WindowGetPosX() { return 0; }
#else
int32_t WindowGetPosX() {
    return Ship::Context::GetRawInstance()->GetWindow()->GetPosX();
}
#endif

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
int32_t WindowGetPosY() { return 0; }
#else
int32_t WindowGetPosY() {
    return Ship::Context::GetRawInstance()->GetWindow()->GetPosY();
}
#endif

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
bool WindowIsFullscreen() { return false; }
#else
bool WindowIsFullscreen() {
    return Ship::Context::GetRawInstance()->GetWindow()->IsFullscreen();
}
#endif
}
