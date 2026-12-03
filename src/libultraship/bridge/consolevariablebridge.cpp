#include "libultraship/bridge/consolevariablebridge.h"
#include "ship/Context.h"

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
std::shared_ptr<Ship::CVar> CVarGet(const char* name) { return nullptr; }
#else
std::shared_ptr<Ship::CVar> CVarGet(const char* name) {
    return Ship::Context::GetRawInstance()->GetConsoleVariables()->Get(name);
}
#endif

extern "C" {
int32_t CVarGetInteger(const char* name, int32_t defaultValue) {
    return Ship::Context::GetRawInstance()->GetConsoleVariables()->GetInteger(name, defaultValue);
}

float CVarGetFloat(const char* name, float defaultValue) {
    return Ship::Context::GetRawInstance()->GetConsoleVariables()->GetFloat(name, defaultValue);
}

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
const char* CVarGetString(const char* name, const char* defaultValue) { return defaultValue; }
#else
const char* CVarGetString(const char* name, const char* defaultValue) {
    return Ship::Context::GetRawInstance()->GetConsoleVariables()->GetString(name, defaultValue);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
Color_RGBA8 CVarGetColor(const char* name, Color_RGBA8 defaultValue) { return defaultValue; }
#else
Color_RGBA8 CVarGetColor(const char* name, Color_RGBA8 defaultValue) {
    return Ship::Context::GetRawInstance()->GetConsoleVariables()->GetColor(name, defaultValue);
}
#endif

#if defined(NSO_RLGL)   /* NSO: bridge calls nothing in SK or the game module imports */
Color_RGB8 CVarGetColor24(const char* name, Color_RGB8 defaultValue) { return defaultValue; }
#else
Color_RGB8 CVarGetColor24(const char* name, Color_RGB8 defaultValue) {
    return Ship::Context::GetRawInstance()->GetConsoleVariables()->GetColor24(name, defaultValue);
}
#endif

void CVarSetInteger(const char* name, int32_t value) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->SetInteger(name, value);
}

void CVarSetFloat(const char* name, float value) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->SetFloat(name, value);
}

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void CVarSetString(const char* name, const char* value) {}
#else
void CVarSetString(const char* name, const char* value) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->SetString(name, value);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void CVarSetColor(const char* name, Color_RGBA8 value) {}
#else
void CVarSetColor(const char* name, Color_RGBA8 value) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->SetColor(name, value);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void CVarSetColor24(const char* name, Color_RGB8 value) {}
#else
void CVarSetColor24(const char* name, Color_RGB8 value) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->SetColor24(name, value);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void CVarRegisterInteger(const char* name, int32_t defaultValue) {}
#else
void CVarRegisterInteger(const char* name, int32_t defaultValue) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->RegisterInteger(name, defaultValue);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void CVarRegisterFloat(const char* name, float defaultValue) {}
#else
void CVarRegisterFloat(const char* name, float defaultValue) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->RegisterFloat(name, defaultValue);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void CVarRegisterString(const char* name, const char* defaultValue) {}
#else
void CVarRegisterString(const char* name, const char* defaultValue) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->RegisterString(name, defaultValue);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void CVarRegisterColor(const char* name, Color_RGBA8 defaultValue) {}
#else
void CVarRegisterColor(const char* name, Color_RGBA8 defaultValue) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->RegisterColor(name, defaultValue);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void CVarRegisterColor24(const char* name, Color_RGB8 defaultValue) {}
#else
void CVarRegisterColor24(const char* name, Color_RGB8 defaultValue) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->RegisterColor24(name, defaultValue);
}
#endif

#if defined(NSO_RLGL)   /* NSO: nothing clears or copies cvars (no ImGui windows, no callers in SK or the game module) */
void CVarClear(const char* name) {}
#else
void CVarClear(const char* name) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->ClearVariable(name);
}
#endif

#if defined(NSO_RLGL)   /* NSO: nothing clears or copies cvars (no ImGui windows, no callers in SK or the game module) */
void CVarClearBlock(const char* name) {}
#else
void CVarClearBlock(const char* name) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->ClearBlock(name);
}
#endif

#if defined(NSO_RLGL)   /* NSO: nothing clears or copies cvars (no ImGui windows, no callers in SK or the game module) */
void CVarCopy(const char* from, const char* to) {}
#else
void CVarCopy(const char* from, const char* to) {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->CopyVariable(from, to);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no callers in the linked module (only src/port/ui and other files not built under NSO_RLGL); not imported by the game */
void CVarLoad() {}
#else
void CVarLoad() {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->Load();
}
#endif

void CVarSave() {
    Ship::Context::GetRawInstance()->GetConsoleVariables()->Save();
}
}
