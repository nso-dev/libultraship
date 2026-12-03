#include "ship/controller/controldeck/ControlDeck.h"

#include "ship/Context.h"
#include "ship/controller/controldevice/controller/Controller.h"
#include "ship/utils/StringHelper.h"
#include "ship/config/ConsoleVariable.h"
#include <imgui.h>
#include "ship/controller/controldevice/controller/mapping/mouse/WheelHandler.h"

namespace Ship {

ControlDeck::ControlDeck(std::vector<CONTROLLERBUTTONS_T> additionalBitmasks,
                         std::shared_ptr<ControllerDefaultMappings> controllerDefaultMappings,
                         std::unordered_map<CONTROLLERBUTTONS_T, std::string> buttonNames) {
#if !defined(NSO_RLGL)   /* NSO: no device manager, SDL device settings or default mappings in the module */
    mConnectedPhysicalDeviceManager = std::make_shared<ConnectedPhysicalDeviceManager>();
    mGlobalSDLDeviceSettings = std::make_shared<GlobalSDLDeviceSettings>();
    mControllerDefaultMappings = controllerDefaultMappings == nullptr ? std::make_shared<ControllerDefaultMappings>()
                                                                      : controllerDefaultMappings;
#endif
}

ControlDeck::~ControlDeck() {
    SPDLOG_TRACE("destruct control deck");
}

#if defined(NSO_RLGL)   /* NSO: pads come from the NSO hook; no LUS controller/mapping stack */
void ControlDeck::Init(uint8_t* controllerBits) { mControllerBits = controllerBits; *mControllerBits |= 1 << 0; }
#else
void ControlDeck::Init(uint8_t* controllerBits) {
    mControllerBits = controllerBits;
    *mControllerBits |= 1 << 0;

    for (auto port : mPorts) {
        if (port->GetConnectedController()->HasConfig()) {
            port->GetConnectedController()->ReloadAllMappingsFromConfig();
        }
    }

    // if we don't have a config for controller 1, set default bindings
    if (!mPorts[0]->GetConnectedController()->HasConfig()) {
        mPorts[0]->GetConnectedController()->AddDefaultMappings(PhysicalDeviceType::Keyboard);
        mPorts[0]->GetConnectedController()->AddDefaultMappings(PhysicalDeviceType::Mouse);
        mPorts[0]->GetConnectedController()->AddDefaultMappings(PhysicalDeviceType::SDLGamepad);
    }
}
#endif

#if defined(NSO_RLGL)   /* NSO: pads come from the NSO hook; no LUS controller/mapping stack */
bool ControlDeck::ProcessKeyboardEvent(KbEventType eventType, KbScancode scancode) { return false; }
#else
bool ControlDeck::ProcessKeyboardEvent(KbEventType eventType, KbScancode scancode) {
    bool result = false;
    for (auto port : mPorts) {
        auto controller = port->GetConnectedController();

        if (controller != nullptr) {
            result = controller->ProcessKeyboardEvent(eventType, scancode) || result;
        }
    }

    return result;
}
#endif

#if defined(NSO_RLGL)   /* NSO: pads come from the NSO hook; no LUS controller/mapping stack */
bool ControlDeck::ProcessMouseButtonEvent(bool isPressed, MouseBtn button) { return false; }
#else
bool ControlDeck::ProcessMouseButtonEvent(bool isPressed, MouseBtn button) {
    bool result = false;
    for (auto port : mPorts) {
        auto controller = port->GetConnectedController();

        if (controller != nullptr) {
            result = controller->ProcessMouseButtonEvent(isPressed, button) || result;
        }
    }

    return result;
}
#endif

bool ControlDeck::AllGameInputBlocked() {
    return !mGameInputBlockers.empty();
}

#if defined(NSO_RLGL)   /* NSO: only the SDL mappings, controller bridge and Input Editor call these; none is linked under NSO_RLGL */
bool ControlDeck::GamepadGameInputBlocked() { return AllGameInputBlocked(); }
#else
bool ControlDeck::GamepadGameInputBlocked() {
    // block controller input when using the controller to navigate imgui menus
    return AllGameInputBlocked() ||
           Context::GetRawInstance()->GetWindow()->GetGui()->GetMenuOrMenubarVisible() &&
               Ship::Context::GetRawInstance()->GetConsoleVariables()->GetInteger(CVAR_IMGUI_CONTROLLER_NAV, 0);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no ImGui in the module */
bool ControlDeck::KeyboardGameInputBlocked() { return AllGameInputBlocked(); }
#else
bool ControlDeck::KeyboardGameInputBlocked() {
    // block keyboard input when typing in imgui
    ImGuiWindow* activeIDWindow = ImGui::GetCurrentContext()->ActiveIdWindow;
    return AllGameInputBlocked() ||
           (activeIDWindow != NULL &&
            activeIDWindow->ID != Context::GetRawInstance()->GetWindow()->GetGui()->GetMainGameWindowID()) ||
           ImGui::GetTopMostPopupModal() != NULL; // ImGui::GetIO().WantCaptureKeyboard, but ActiveId check altered
}
#endif

#if defined(NSO_RLGL)   /* NSO: no ImGui in the module */
bool ControlDeck::MouseGameInputBlocked() { return true; }
#else
bool ControlDeck::MouseGameInputBlocked() {
    // block mouse input when user interacting with gui
    ImGuiWindow* window = ImGui::GetCurrentContext()->HoveredWindow;
    if (window == NULL) {
        return true;
    }
    return AllGameInputBlocked() ||
           (window->ID != Context::GetRawInstance()->GetWindow()->GetGui()->GetMainGameWindowID());
}
#endif

#if defined(NSO_RLGL)   /* NSO: pads come from the NSO hook; no LUS controller/mapping stack */
std::shared_ptr<Controller> ControlDeck::GetControllerByPort(uint8_t port) { return nullptr; }
#else
std::shared_ptr<Controller> ControlDeck::GetControllerByPort(uint8_t port) {
    return mPorts[port]->GetConnectedController();
}
#endif

#if defined(NSO_RLGL)   /* NSO: only the SDL mappings, controller bridge and Input Editor call these; none is linked under NSO_RLGL */
void ControlDeck::BlockGameInput(int32_t blockId) {}
#else
void ControlDeck::BlockGameInput(int32_t blockId) {
    mGameInputBlockers[blockId] = true;
}
#endif

#if defined(NSO_RLGL)   /* NSO: only the SDL mappings, controller bridge and Input Editor call these; none is linked under NSO_RLGL */
void ControlDeck::UnblockGameInput(int32_t blockId) {}
#else
void ControlDeck::UnblockGameInput(int32_t blockId) {
    mGameInputBlockers.erase(blockId);
}
#endif

std::shared_ptr<ConnectedPhysicalDeviceManager> ControlDeck::GetConnectedPhysicalDeviceManager() {
    return mConnectedPhysicalDeviceManager;
}

std::shared_ptr<GlobalSDLDeviceSettings> ControlDeck::GetGlobalSDLDeviceSettings() {
    return mGlobalSDLDeviceSettings;
}

std::shared_ptr<ControllerDefaultMappings> ControlDeck::GetControllerDefaultMappings() {
    return mControllerDefaultMappings;
}

const std::unordered_map<CONTROLLERBUTTONS_T, std::string>& ControlDeck::GetAllButtonNames() const {
    return mButtonNames;
}

#if defined(NSO_RLGL)   /* NSO: only the SDL mappings, controller bridge and Input Editor call these; none is linked under NSO_RLGL */
std::string ControlDeck::GetButtonNameForBitmask(CONTROLLERBUTTONS_T bitmask) { return std::to_string(bitmask); }
#else
std::string ControlDeck::GetButtonNameForBitmask(CONTROLLERBUTTONS_T bitmask) {
    // if we don't have a name for this bitmask,
    // return the stringified bitmask
    if (!mButtonNames.contains(bitmask)) {
        return std::to_string(bitmask);
    }

    return mButtonNames[bitmask];
}
#endif
} // namespace Ship
