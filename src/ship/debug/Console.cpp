#include "ship/debug/Console.h"
#include "ship/utils/StringHelper.h"
#include "ship/Context.h"
#include <spdlog/spdlog.h>
#include <stdexcept>

namespace Ship {
Console::Console() {
}

Console::~Console() {
    SPDLOG_TRACE("destruct console");
}

void Console::Init() {
}

#if defined(NSO_RLGL)   /* NSO: no ImGui ConsoleWindow; nothing registers or runs commands */
std::string Console::BuildUsage(const CommandEntry& entry) { return ""; }
#else
std::string Console::BuildUsage(const CommandEntry& entry) {
    std::string usage;
    for (const auto& arg : entry.Arguments) {
        usage += StringHelper::Sprintf(arg.Optional ? "[%s] " : "<%s> ", arg.Info.c_str());
    }
    return usage;
}
#endif

#if defined(NSO_RLGL)   /* NSO: no ImGui ConsoleWindow; nothing registers or runs commands */
std::string Console::BuildUsage(const std::string& command) { return ""; }
#else
std::string Console::BuildUsage(const std::string& command) {
    return BuildUsage(GetCommand(command));
}
#endif

#if defined(NSO_RLGL)   /* NSO: no ImGui ConsoleWindow; nothing registers or runs commands */
int32_t Console::Run(const std::string& command, std::string* output) { return 0; }
#else
int32_t Console::Run(const std::string& command, std::string* output) {
    const std::vector<std::string> cmdArgs = StringHelper::Split(command, " ");
    if (cmdArgs.empty()) {
        SPDLOG_INFO("Could not parse command: {}", command);
        return false;
    }

    const std::string& commandName = cmdArgs[0];
    auto it = mCommands.find(commandName);
    if (it == mCommands.end()) {
        SPDLOG_INFO("Command handler not found: {}", commandName);
        return false;
    }

    const CommandEntry& entry = it->second;
    int32_t commandResult = entry.Handler(Context::GetRawInstance()->GetConsole(), cmdArgs, output);
    if (output) {
        SPDLOG_INFO("Command \"{}\" returned {} with output: {}", command, commandResult, *output);
    } else {
        SPDLOG_INFO("Command \"{}\" returned {}", command, commandResult);
    }
    return commandResult;
}
#endif

#if defined(NSO_RLGL)   /* NSO: no ImGui ConsoleWindow; nothing registers or runs commands */
bool Console::HasCommand(const std::string& command) { return false; }
#else
bool Console::HasCommand(const std::string& command) {
    return mCommands.contains(command);
}
#endif

#if defined(NSO_RLGL)   /* NSO: no ImGui ConsoleWindow; nothing registers or runs commands */
void Console::AddCommand(const std::string& command, CommandEntry entry) {}
#else
void Console::AddCommand(const std::string& command, CommandEntry entry) {
    if (!HasCommand(command)) {
        mCommands[command] = entry;
    } else {
        SPDLOG_WARN("Attempting to add command {} that already exists", command);
    }
}
#endif

#if defined(NSO_RLGL)   /* NSO: no ImGui ConsoleWindow; nothing registers or runs commands */
std::map<std::string, CommandEntry>& Console::GetCommands() { return mCommands; }
#else
std::map<std::string, CommandEntry>& Console::GetCommands() {
    return mCommands;
}
#endif

#if defined(NSO_RLGL)   /* NSO: no ImGui ConsoleWindow; nothing registers or runs commands */
CommandEntry& Console::GetCommand(const std::string& command) {
    static CommandEntry empty;
    return empty;
}
#else
CommandEntry& Console::GetCommand(const std::string& command) {
    auto it = mCommands.find(command);
    if (it == mCommands.end()) {
        throw std::out_of_range("Command not found: " + command);
    }
    return it->second;
}
#endif
} // namespace Ship
