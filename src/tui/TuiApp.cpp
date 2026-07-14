#include "tui/TuiApp.h"

#include <chrono>
#include <iostream>
#include <string>
#include <vector>
#include <filesystem>

#include "agent/Task.h"
#include "permission/RiskLevel.h"
#include "skills/SkillRegistry.h"
#include "storage/HistoryStorage.h"
#include "tui/Colors.h"
#include "tui/TuiRenderer.h"  
#include "tui/TuiViewModel.h"

namespace {

bool IsApprovedAnswer(const std::string& answer) {
    return answer == "y" || answer == "Y" || answer == "yes" || answer == "Yes";
}

}  // namespace

namespace devops::tui {
int TuiApp::Run() {
    (void)Color::EnableVirtualTerminalColors();
    PrintWelcome();  // ← 保留原来的欢迎界面

    std::string input;

    while (1) {
        std::cout << "\n" << Color::BrightGreen << "agent> " << Color::Reset;

        if (!std::getline(std::cin, input)) {
            std::cout << "\nInput closed. Bye.\n";
            break;
        }
        if (input.empty()) {
            continue;
        }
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

        // 执行任务
        auto task = agent_.CreateTask(input);
        auto start = std::chrono::steady_clock::now();
        task = agent_.RunTask(task);
        auto end = std::chrono::steady_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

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
                auto start2 = std::chrono::steady_clock::now();
                task = agent_.RunTask(task, true);
                auto end2 = std::chrono::steady_clock::now();
                duration = std::chrono::duration_cast<std::chrono::milliseconds>(end2 - start2);
            } else {
                task = agent_.DenyPermission(task);
            }
        }

        TuiViewModel vm;
        vm.project.name = "AI Agent";
        vm.project.path = std::filesystem::current_path().string();

        // 从 Task 构建 Plan 步骤
        for (const auto& step : task.steps) {
            PlanStepView plan_step;
            plan_step.title = step;
            if (task.status == agent::TaskStatus::Done) {
                plan_step.status = ViewStatus::Done;
            } else if (task.status == agent::TaskStatus::Failed) {
                plan_step.status = ViewStatus::Failed;
            } else if (task.status == agent::TaskStatus::Running) {
                plan_step.status = ViewStatus::Running;
            } else {
                plan_step.status = ViewStatus::Pending;
            }
            vm.plan_steps.push_back(plan_step);
        }

        if (vm.plan_steps.empty()) {
            PlanStepView placeholder;
            placeholder.title = "Task executed";
            placeholder.status = (task.status == agent::TaskStatus::Done) ? ViewStatus::Done
                                 : (task.status == agent::TaskStatus::Failed) ? ViewStatus::Failed
                                 : ViewStatus::Pending;
            vm.plan_steps.push_back(placeholder);
        }

        // 从 task.steps 提取 Tool Calls
        for (const auto& step : task.steps) {
            if (step.find("Tool executed:") != std::string::npos) {
                ToolCallView call;
                size_t start = step.find("Tool executed:") + 14;
                size_t end = step.find(" (", start);
                if (end == std::string::npos) {
                    call.tool_name = step.substr(start);
                } else {
                    call.tool_name = step.substr(start, end - start);
                }
                long long tool_duration = 0;
                size_t dur_start = step.find("duration_ms=");
                if (dur_start != std::string::npos) {
                    dur_start += 12;
                    size_t dur_end = step.find(")", dur_start);
                    if (dur_end != std::string::npos) {
                        try {
                            tool_duration = std::stoll(step.substr(dur_start, dur_end - dur_start));
                        } catch (...) {
                            tool_duration = 0;
                        }
                    }
                }
                call.duration_ms = tool_duration;
                call.status = (task.status == agent::TaskStatus::Done) ? ViewStatus::Done
                              : (task.status == agent::TaskStatus::Failed) ? ViewStatus::Failed
                              : ViewStatus::Pending;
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
