#include <tui/TuiApp.h>

#include <iostream>
#include <string>

#include "agent/Task.h"
#include "permission/RiskLevel.h"
#include "tui/Colors.h"

namespace {

bool IsApprovedAnswer(const std::string& answer) {
    return answer == "y" || answer == "Y" || answer == "yes" || answer == "Yes";
}

}  // namespace

namespace devops::tui {
int TuiApp::Run() {
    (void)Color::EnableVirtualTerminalColors();
    PrintWelcome();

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

        auto task = agent_.CreateTask(input);

        std::cout << Color::Gray << "\n[" << task.id << "] "
                  << "status = " << agent::ToString(task.status) << ", input = \"" << task.input
                  << "\"" << Color::Reset << std::endl;

        // 执行任务
        std::cout << Color::Yellow << "-> Planning..." << Color::Reset << "\n";
        task = agent_.RunTask(task);

        if (task.status == agent::TaskStatus::NeedPermission) {
            const auto& request = task.permission_request;

            std::cout << "\n"
                      << Color::BrightRed << "=== Permission Required ===" << Color::Reset << "\n";
            std::cout << Color::Cyan << "Action:     " << Color::Reset << request.action << "\n";
            std::cout << Color::Cyan << "Target:     " << Color::Reset << request.target << "\n";
            std::cout << Color::Cyan << "Risk Level: " << Color::Reset;

            // 风险等级用不同颜色(红绿黄)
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

        // 展示结果
        if (task.status == agent::TaskStatus::Failed) {
            std::cout << Color::BrightRed << "Error: " << Color::Reset << task.error << std::endl;
        } else {
            std::cout << Color::Cyan << "--- Output ---" << Color::Reset << "\n";
            std::cout << task.result << std::endl;
            std::cout << Color::Gray << "--- End ---" << Color::Reset << std::endl;
        }
    }
    return 0;
}

void TuiApp::PrintWelcome() const {
    using namespace devops::tui;

    std::cout << "\n";
    std::cout << Color::BrightYellow << "                   ⣡⣾⣿⣿⡿⠿⠆\n" << Color::Reset;
    std::cout << Color::BrightYellow << "                ⣩⣶⣿⡿⢋⣵⣾⣿⣿⣿⣿⣿⣿⣶⣄\n" << Color::Reset;
    std::cout << Color::BrightYellow << "                ⣿⣿⡿⢱⣿⣿⣿⣟⣩⡝⣿⣿⣿⣿⣿⣿⣄⢠⣤⣤⣄\n" << Color::Reset;
    std::cout << Color::BrightYellow << "                ⠈⠉⠀⣿⣿⣿⣿⡿⣿⠚⠻⣟⣩⡝⣿⣿⣿⡎⢿⣿⣿⣷\n" << Color::Reset;
    std::cout << Color::BrightYellow << "                ⠀⠀⢀⢻⣿⣿⣿⣷⡙⢢⣤⣼⣿⣶⣿⣿⣿⣿⢸⣿⣿⡿\n" << Color::Reset;
    std::cout << Color::BrightYellow << "                    ⡻⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⣿⢨⣿⣿⣧\n" << Color::Reset;
    std::cout << Color::BrightYellow << "         ⠀⠀⢠⣤⣠⣤⣶⣶⣶⣍⡻⣿⣮⡻⢿⣿⣿⣿⣿⣿⣿⣿⣿⣿⡟⣸⣿⣿⣿\n" << Color::Reset;
    std::cout << Color::BrightYellow << "           ⠈⠻⢛⣙⡻⣿⣿⣿⣷⣿⣿⣿⣶⣍⡛⠿⣿⣿⣿⣿⣿⠟⠀⠻⠿⠿⠃\n" << Color::Reset;
    std::cout << Color::BrightYellow << "            ⢠⣿⣿⡷⠙⣿⣿⣿⣿⣿⣿⡿⠻⠿⠷⠶⠬⠉⠉\n" << Color::Reset;
    std::cout << Color::BrightYellow << "           ⠀⢶⣶⣾⠁⠀⠀⠈⠉⠉⠉\n" << Color::Reset;
    std::cout << "\n";
    std::cout << Color::Gray << "    ───  AI Coding Agent v1.0  ───\n" << Color::Reset;
    std::cout << Color::Gray << "    ───  C++17  |  TUI  |  DevOps  ───\n" << Color::Reset;
    std::cout << "\n";
    std::cout << Color::Yellow << "    read  write  edit  shell  history  context  replay  help  exit\n" << Color::Reset;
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
    std::cout << "  " << Color::Green << "history <task-id>" << Color::Reset
              << " Show one task\n";
    std::cout << "  " << Color::Green << "history clear" << Color::Reset
              << "     Clear task history\n";
    std::cout << "  " << Color::Green << "context" << Color::Reset
              << "           Show saved conversation context\n";
    std::cout << "  " << Color::Green << "context clear" << Color::Reset
              << "     Clear saved conversation context\n";
    std::cout << "  " << Color::Green << "replay <task-id>" << Color::Reset
              << "  View recorded task\n";
    std::cout << "  " << Color::Green << "rerun <task-id>" << Color::Reset
              << "   Execute task again\n";
    std::cout << "  " << Color::Green << "exit / quit" << Color::Reset
              << "      Quit application\n";
    std::cout << "\n" << Color::Gray << "Examples:" << Color::Reset << "\n";
    std::cout << "  " << Color::Gray << "read src/tools/ShellTool.cpp\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "shell ls -la\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "history\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "replay task-1\n" << Color::Reset;
    std::cout << "  " << Color::Gray << "rerun task-1\n" << Color::Reset;
}

}  // namespace devops::tui
