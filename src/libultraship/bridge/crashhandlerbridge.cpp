#if !defined(NSO_RLGL)   /* NSO: no crash handler in the module */
#include "libultraship/bridge/crashhandlerbridge.h"
#include "ship/Context.h"
#include "ship/debug/CrashHandler.h"

void CrashHandlerRegisterCallback(CrashHandlerCallback callback) {
    Ship::Context::GetRawInstance()->GetCrashHandler()->RegisterCallback(callback);
}

#endif
