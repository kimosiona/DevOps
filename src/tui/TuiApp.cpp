
#ifdef _WIN32
#include <conio.h>
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif
#include <algorithm>

#include "tui/TuiApp.h"

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "agent/Task.h"
#include "permission/RiskLevel.h"
#include "skills/SkillRegistry.h"
#include "storage/HistoryStorage.h"
#include "tui/Colors.h"
#include "tui/TuiRenderer.h"

namespace {

bool IsApprovedAnswer(const std::string& answer) {
    return answer == "y" || answer == "Y" || answer == "yes" || answer == "Yes";
}

devops::tui::ViewStatus ToViewStatus(devops::agent::TaskStatus status) {
    switch (status) {
        case devops::agent::TaskStatus::Running:
            return devops::tui::ViewStatus::Running;
        case devops::agent::TaskStatus::Done:
            return devops::tui::ViewStatus::Done;
        case devops::agent::TaskStatus::Failed:
            return devops::tui::ViewStatus::Failed;
        case devops::agent::TaskStatus::Waiting:
        case devops::agent::TaskStatus::Planning:
        case devops::agent::TaskStatus::NeedPermission:
            return devops::tui::ViewStatus::Pending;
    }

    return devops::tui::ViewStatus::Pending;
}

bool ParseToolExecutionStep(const std::string& step, devops::tui::ToolCallView& call) {
    constexpr char kPrefix[] = "Tool executed: ";
    constexpr char kDurationMarker[] = ", duration_ms=";

    if (step.rfind(kPrefix, 0) != 0) {
        return false;
    }

    const std::size_t name_start = sizeof(kPrefix) - 1;
    const std::size_t arguments_start = step.find(" (", name_start);
    if (arguments_start == std::string::npos) {
        call.tool_name = step.substr(name_start);
        return !call.tool_name.empty();
    }

    call.tool_name = step.substr(name_start, arguments_start - name_start);
    const std::size_t value_start = arguments_start + 2;
    const std::size_t duration_start = step.find(kDurationMarker, value_start);
    if (duration_start == std::string::npos) {
        call.arguments = step.substr(value_start);
        if (!call.arguments.empty() && call.arguments.back() == ')') {
            call.arguments.pop_back();
        }
        return !call.tool_name.empty();
    }

    call.arguments = step.substr(value_start, duration_start - value_start);
    const std::size_t number_start = duration_start + sizeof(kDurationMarker) - 1;
    const std::size_t number_end = step.find(')', number_start);
    try {
        call.duration_ms = std::stoll(step.substr(number_start, number_end - number_start));
    } catch (...) {
        call.duration_ms = 0;
    }

    return !call.tool_name.empty();
}

}  // namespace

namespace devops::tui {

char TuiApp::GetChar() const {
#ifdef _WIN32
    return static_cast<char>(_getch());
#else
    struct termios oldt, newt;
    char ch;
    tcgetattr(STDIN_FILENO, &oldt);
    newt = oldt;
    newt.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &newt);
    read(STDIN_FILENO, &ch, 1);
    tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
    return ch;
#endif
}



std::vector<std::string> TuiApp::GetCommandSuggestions(const std::string& prefix) const {
    const std::vector<std::string> commands = {
        "help", "read", "write", "edit", "shell", "list", "ls",
        "pwd", "clear", "cls", "web", "skill", "history",
        "replay", "rerun", "context", "mcp", "exit"
    };

    std::vector<std::string> matches;
    std::string lower_prefix = prefix;
    std::transform(lower_prefix.begin(), lower_prefix.end(), lower_prefix.begin(), ::tolower);

    for (const auto& cmd : commands) {
        std::string lower_cmd = cmd;
        std::transform(lower_cmd.begin(), lower_cmd.end(), lower_cmd.begin(), ::tolower);
        if (lower_cmd.rfind(lower_prefix, 0) == 0) {
            matches.push_back(cmd);
        }
    }
    return matches;
}




int TuiApp::Run() {
    (void)Color::EnableVirtualTerminalColors();
    PrintWelcome();

    std::string input;

    while (1) {
        std::cout << "\n" << Color::BrightGreen << "agent> " << Color::Reset;
        input.clear();
        std::cout.flush();

        while (true) {
            char ch = GetChar();

            // Enter 键：提交输入
            if (ch == '\r' || ch == '\n') {
                std::cout << '\n';
                break;
            }

            // Backspace 键：删除
            if (ch == 127 || ch == 8) {
                if (!input.empty()) {
                    input.pop_back();
                    std::cout << "\b \b";
                    std::cout.flush();
                }
                continue;
            }

            // Tab 键：补全
            if (ch == 9) {
                if (input.empty()) continue;

                size_t last_space = input.find_last_of(" \t");
                std::string prefix = (last_space == std::string::npos)
                                      ? input
                                      : input.substr(last_space + 1);

                if (prefix.empty()) continue;

                auto matches = GetCommandSuggestions(prefix);

                if (matches.size() == 1) {
                    std::string completion = matches[0];
                    if (last_space == std::string::npos) {
                        input = completion;
                    } else {
                        input = input.substr(0, last_space + 1) + completion;
                    }
                    std::cout << "\r\033[K" << Color::BrightGreen << "agent> " << Color::Reset << input;
                    std::cout.flush();
                } else if (matches.size() > 1) {
                    std::cout << "\n";
                    for (const auto& cmd : matches) {
                        std::cout << "  " << cmd << "\n";
                    }
                    std::cout << Color::BrightGreen << "agent> " << Color::Reset << input;
                    std::cout.flush();
                }
                continue;
            }

            // 普通可打印字符
            if (ch >= 32 && ch < 127) {
                input.push_back(ch);
                std::cout << ch;
                std::cout.flush();
            }
        }

        if (input.empty()) continue;
        if (input == "exit" || input == "quit") {
            std::cout << Color::BrightGreen << "Bye.\n" << Color::Reset;
            break;
        }
        if (input == "help") {
            PrintHelp();
            continue;
        }
        if (input.rfind("help ", 0) == 0) {
            std::string cmd = input.substr(5);
            PrintHelp(cmd);
            continue;
        }

        auto task = agent_.CreateTask(input);
        task = agent_.RunTask(task);

        if (task.status == agent::TaskStatus::NeedPermission) {
            const auto& request = task.permission_request;

            std::cout << "\n"
                      << Color::BrightRed << "=== Permission Required ===" << Color::Reset << "\n";
            std::cout << Color::Cyan << "Action:     " << Color::Reset << request.action << "\n";
            std::cout << Color::Cyan << "Target:     " << Color::Reset << request.target << "\n";
            std::cout << Color::Cyan << "Risk Level: " << Color::Reset;

            if (request.risk_level == permission::RiskLevel::High) {
                std::cout << Color::BrightRed;
            } else if (request.risk_level == permission::RiskLevel::Medium) {
                std::cout << Color::Yellow;
            } else {
                std::cout << Color::Green;
            }
            std::cout << permission::ToString(request.risk_level) << Color::Reset << "\n";

            std::cout << Color::Cyan << "Reason:     " << Color::Reset << request.reason << "\n";
            std::cout << Color::Yellow << "Allow this operation? [y/N]: " << Color::Reset;

            std::string answer;
            if (std::getline(std::cin, answer) && IsApprovedAnswer(answer)) {
                task = agent_.RunTask(task, true);
            } else {
                task = agent_.DenyPermission(task);
            }
        }

        TuiViewModel vm;
        vm.project.name = "AI Agent";
        vm.project.path = std::filesystem::current_path().string();

        for (const auto& step : task.steps) {
            PlanStepView plan_step;
            plan_step.title = step;
            plan_step.status = ToViewStatus(task.status);
            vm.plan_steps.push_back(plan_step);
        }

        if (vm.plan_steps.empty()) {
            PlanStepView placeholder;
            placeholder.title = "Task executed";
            placeholder.status = ToViewStatus(task.status);
            vm.plan_steps.push_back(placeholder);
        }

        for (const auto& step : task.steps) {
            ToolCallView call;
            if (ParseToolExecutionStep(step, call)) {
                call.status = ToViewStatus(task.status);
                vm.tool_calls.push_back(call);
            }
        }

        vm.output = task.result;
        vm.error = task.error;
        vm.input = input;
        TuiRenderer renderer;
        auto lines = renderer.Render(vm);

        std::cout << "\033[2J\033[H";
        for (const auto& line : lines) {
            std::cout << line << "\n";
        }
    }
    return 0;
}

void TuiApp::PrintWelcome() const {
    using namespace devops::tui;

    std::cout << "\n";
    std::cout << Color::Brown << "                   ⣡⣾⣿⣿⡿⠿⠆\n" << Color::Reset;
    std::cout << Color::Brown << "                ⣩⣶⣿⡿⢋⣵⣾⣿⣿⣿⣿⣿⣿⣶⣄\n" << Color::Reset;
    std::cout << Color::Brown << "                ⣿⣿⡿⢱⣿⣿⣿⣟⣩⡝⣿⣿⣿⣿⣿⣿⣄⢠⣤⣤⣄\n" << Color::Reset;
    std::cout << Color::Brown << "                ⠈⠉⠀⣿⣿⣿⣿⡿⣿⠚⠻⣟⣩⡝⣿⣿⣿⡎⢿⣿⣿⣷\n" << Color::Reset;
    std::cout << Color::Brown << "                ⠀⠀⢀⢻⣿⣿⣿⣷⡙⢢⣤⣼⣿⣶⣿⣿⣿⣿⢸⣿⣿⡿\n" << Color::Reset;
    std::cout << Color::Brown << "                    ⡻⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⢨⣿⣿⣧\n" << Color::Reset;
    std::cout << Color::Brown << "         ⠀⠀⢠⣤⣠⣤⣶⣶⣶⣍⡻⣿⣮⡻⢿⣿⣿⣿⣿⣿⣿⣿⣿⣿⡟⣸⣿⣿⣿\n" << Color::Reset;
    std::cout << Color::Brown << "           ⠈⠻⢛⣙⡻⣿⣿⣿⣷⣿⣿⣿⣶⣍⡛⠿⣿⣿⣿⣿⣿⠟⠀⠻⠿⠿⠃\n" << Color::Reset;
    std::cout << Color::Brown << "            ⢠⣿⣿⡷⠙⣿⣿⣿⣿⣿⣿⡿⠻⠿⠷⠶⠬⠉⠉\n" << Color::Reset;
    std::cout << Color::Brown << "           ⠀⢶⣶⣾⠁⠀⠀⠈⠉⠉⠉\n" << Color::Reset;
    std::cout << "\n";
    std::cout << Color::Gray << "    ───  AI Coding Agent v1.0  ───\n" << Color::Reset;
    std::cout << Color::Gray << "    ───  C++17  |  TUI  |  DevOps  ───\n" << Color::Reset;
    std::cout << "\n";
    std::cout
        << Color::Yellow
        << "    read  write  edit  shell  list  pwd  web  skill  history  context  replay  mcp  "
           "help  exit\n"
        << Color::Reset;

    try {
        storage::Storage storage;
        auto tasks = storage.LoadHistory();
        int done_count = 0;
        for (const auto& t : tasks) {
            if (t.status == agent::TaskStatus::Done) {
                done_count++;
            }
        }
        std::cout << Color::Gray << "    📊 " << tasks.size() << " tasks recorded, " << done_count
                  << " completed\n"
                  << Color::Reset;
    } catch (...) {
        // 读取失败
    }

    std::cout << "\n";
}

void TuiApp::PrintHelp() const {
    std::cout << "\n" << Color::Bold << "Commands:" << Color::Reset << "\n";
    std::cout << "  " << Color::Green << "help" << Color::Reset << "              Show this help\n";
    std::cout << "  " << Color::Green << "read <path>" << Color::Reset << "       Read a file\n";
    std::cout << "  " << Color::Green << "write <path> <text>" << Color::Reset
              << "  Write text to a file\n";
    std::cout << "  " << Color::Green << "edit <path> <old> => <new>" << Color::Reset
              << "  Replace text in a file\n";
    std::cout << "  " << Color::Green << "shell <command>" << Color::Reset
              << "   Execute a shell command\n";
    std::cout << "  " << Color::Green << "history" << Color::Reset
              << "           Show task history\n";
    std::cout << "  " << Color::Green << "history <task-id>" << Color::Reset << " Show one task\n";
    std::cout << "  " << Color::Green << "history clear" << Color::Reset
              << "     Clear task history\n";
    std::cout << "  " << Color::Green << "context" << Color::Reset
              << "           Show saved conversation context\n";
    std::cout << "  " << Color::Green << "context clear" << Color::Reset
              << "     Clear saved conversation context\n";
    std::cout << "  " << Color::Green << "skill <name>" << Color::Reset
              << "      Execute a registered skill\n";
    std::cout << "  " << Color::Green << "replay <task-id>" << Color::Reset
              << "  View recorded task\n";
    std::cout << "  " << Color::Green << "rerun <task-id>" << Color::Reset
              << "   Execute task again\n";
    std::cout << "  " << Color::Green << "pwd" << Color::Reset
              << "               Show current working directory\n";
    std::cout << "  " << Color::Green << "web search <query>" << Color::Reset
              << " Search the web\n";
    std::cout << "  " << Color::Green << "mcp tools" << Color::Reset
              << "         List available MCP tools\n";
    std::cout << "  " << Color::Green << "mcp servers" << Color::Reset
              << "       List configured MCP servers\n";
    std::cout << "  " << Color::Green << "mcp call <tool> [args]" << Color::Reset
              << " Call an MCP tool\n";
    std::cout << "  " << Color::Green << "exit / quit" << Color::Reset
              << "      Quit application\n";
    std::cout << "  " << Color::Green << "list <path>" << Color::Reset
              << "     List directory contents\n";
    std::cout << "\n" << Color::Gray << "Examples:" << Color::Reset << "\n";
    std::cout << "  " << Color::Gray << "read src/tools/ShellTool.cpp\n" << Color::Reset;

    std::cout << "  " << Color::Gray << "shell ls -la\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "skill build_project\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "skill web_search CMake build\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "history\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "replay task-1\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "rerun task-1\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "web search CMake build\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "mcp servers\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "mcp tools\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "mcp call list_allowed_directories\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "mcp call read_file path=README.md\n" << Color::Reset;
}

void TuiApp::PrintHelp(const std::string& command) const {
    using namespace devops::tui;
    if (command == "skill") {
        devops::skills::SkillRegistry registry;
        // 假设构造函数已经加载了 skills.json，如果没有，手动调用 LoadFromFile

        std::cout << "\n";
        std::cout << Color::BrightGreen << Color::Bold << "  skill" << Color::Reset;
        std::cout << Color::Gray << " - Execute a registered skill." << Color::Reset << "\n";
        std::cout << "\n";

        std::cout << Color::Yellow << "  Usage:" << Color::Reset << "\n";
        std::cout << "    skill <name> [arguments]\n";
        std::cout << "\n";

        std::cout << Color::Yellow << "  Available Skills:" << Color::Reset << "\n";
        auto skills = registry.List();
        if (skills.empty()) {
            std::cout << "    " << Color::Gray << "(No skills available)" << Color::Reset << "\n";
        } else {
            for (const auto& skill : skills) {
                if (!skill.enabled) continue;
                std::cout << "    " << Color::Green << skill.name << Color::Reset;
                if (!skill.description.empty()) {
                    std::cout << " - " << Color::Gray << skill.description << Color::Reset;
                }
                if (skill.arguments_required) {
                    std::cout << " " << Color::Yellow << "<args>" << Color::Reset;
                }
                std::cout << "\n";
            }
        }
        std::cout << "\n";

        std::cout << Color::Yellow << "  Examples:" << Color::Reset << "\n";
        std::cout << "    " << Color::Gray << "skill build_project" << Color::Reset << "\n";
        std::cout << "    " << Color::Gray << "skill file_summary README.md" << Color::Reset
                  << "\n";
        std::cout << "    " << Color::Gray << "skill web_search CMake build" << Color::Reset
                  << "\n";
        std::cout << "    " << Color::Gray << "skill list" << Color::Reset << "\n";
        std::cout << "\n";
        return;
    }

    // 定义每个命令的帮助信息
    struct HelpEntry {
        std::string name;
        std::string usage;
        std::string description;
        std::vector<std::string> examples;
        std::vector<std::string> aliases;
    };

    std::vector<HelpEntry> help_map = {
        {"skill",
         "skill <name> [arguments]",
         "Execute a registered skill. Use 'skill list' to see all available skills.",
         {"skill build_project", "skill file_summary README.md", "skill web_search CMake build",
          "skill list"},
         {}},
        {"read",
         "read<path>",
         "Reads the entire content of a file and displays it.",
         {"read README.md", "read src/tools/ShellTool.cpp"},
         {"cat"}},
        {"write",
         "write <path> <text>",
         "Writes the given text to a file. Creates the file if it doesn't exist.",
         {"write output.txt Hello World", "write data.txt 'Hello, AI Agent!'"},
         {}},
        {"edit",
         "edit <path> <old> => <new>",
         "Replaces the first occurrence of <old> with <new> in the file.",
         {"edit output.txt hello => goodbye"},
         {}},
        {"shell",
         "shell <command>",
         "Executes a system shell command and displays the output.",
         {"shell ls -la", "shell pwd", "shell git status"},
         {"run"}},
        {"history",
         "history",
         "Shows all recorded tasks. Use 'replay <task-id>' to view details.",
         {"history"},
         {}},
        {"replay",
         "replay <task-id>",
         "Displays the full execution log of a previous task.",
         {"replay task-1", "replay task-42"},
         {}},
        {"rerun",
         "rerun <task-id>",
         "Re-executes a previous task with the same input.",
         {"rerun task-1"},
         {}},
        {"web",
         "web search <query>",
         "Searches for relevant sources. The current provider is an offline mock catalog.",
         {"web search CMake build", "web search MCP stdio transport"},
         {"web search"}},
        {"mcp",
         "mcp servers | mcp tools | mcp call <tool> [args]",
         "Lists MCP servers, lists discoverable tools, or calls one MCP tool.",
         {"mcp servers", "mcp tools", "mcp call list_allowed_directories",
          "mcp call read_file path=README.md"},
         {"mcp_tools", "mcp_servers"}},
        {"exit", "exit", "Exits the AI Coding Agent application.", {"exit", "quit"}, {"quit"}},
        {"help",
         "help [command]",
         "Shows this help overview or detailed help for a specific command.",
         {"help", "help read", "help shell"},
         {}}};

    const HelpEntry* found = nullptr;

    for (const auto& entry : help_map) {
        if (entry.name == command) {
            found = &entry;
            break;
        }
        for (const auto& alias : entry.aliases) {
            if (alias == command) {
                found = &entry;
                break;
            }
        }
        if (found) break;
    }

    if (!found) {
        std::cout << Color::BrightRed << "Unknown command: " << command << Color::Reset << "\n";
        std::cout << Color::Gray << "Try 'help' to see all available commands." << Color::Reset
                  << "\n";
        return;
    }

    std::cout << "\n";
    std::cout << Color::BrightGreen << Color::Bold << "  " << found->name << Color::Reset;
    std::cout << Color::Gray << " - " << found->description << Color::Reset << "\n";
    std::cout << "\n";

    std::cout << Color::Yellow << "  Usage:" << Color::Reset << "\n";
    std::cout << "    " << found->usage << "\n";
    std::cout << "\n";

    std::cout << Color::Yellow << "  Description:" << Color::Reset << "\n";
    std::cout << "    " << found->description << "\n";
    std::cout << "\n";

    if (!found->examples.empty()) {
        std::cout << Color::Yellow << "  Examples:" << Color::Reset << "\n";
        for (const auto& ex : found->examples) {
            std::cout << "    " << Color::Gray << ex << Color::Reset << "\n";
        }
        std::cout << "\n";
    }

    if (!found->aliases.empty()) {
        std::cout << Color::Yellow << "  Aliases:" << Color::Reset << "\n";
        std::cout << "    ";
        for (size_t i = 0; i < found->aliases.size(); ++i) {
            std::cout << found->aliases[i];
            if (i + 1 < found->aliases.size()) std::cout << ", ";
        }
        std::cout << "\n\n";
    }
}

}  // namespace devops::tui
