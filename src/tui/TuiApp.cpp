#include <tui/TuiApp.h>

#include <iostream>
#include <string>

#include "agent/Task.h"
#include "permission/RiskLevel.h"

namespace {

bool IsApprovedAnswer(const std::string& answer) {
    return answer == "y" || answer == "Y" || answer == "yes" || answer == "Yes";
}

}  // namespace

namespace devops::tui {
int TuiApp::Run() {
    PrintWelcome();

    std::string input;

    while (1) {
        std::cout << "\nagent> ";

        if (!std::getline(std::cin, input)) {
            std::cout << "\nInput closed. Bye.\n";
            break;
        }
        if (input.empty()) {
            continue;
        }
        if (input == "exit" || input == "quit") {
            std::cout << "Bye.\n";
            break;
        }
        if (input == "help") {
            PrintHelp();
            continue;
        }

        auto task = agent_.CreateTask(input);

        std::cout << "\n[" << task.id << "] "
                  << "status = " << agent::ToString(task.status) << ", input = \"" << task.input
                  << "\"" << std::endl;

        // 执行任务
        std::cout << "-> Planning...\n";
        task = agent_.RunTask(task);

        if (task.status == agent::TaskStatus::NeedPermission) {
            const auto& request = task.permission_request;

            std::cout << "\n=== Permission Required ===\n";
            std::cout << "Action:     " << request.action << "\n";
            std::cout << "Target:     " << request.target << "\n";
            std::cout << "Risk Level: " << permission::ToString(request.risk_level) << "\n";
            std::cout << "Reason:     " << request.reason << "\n";
            std::cout << "Allow this operation? [y/N]: ";

            std::string answer;
            if (std::getline(std::cin, answer) && IsApprovedAnswer(answer)) {
                task = agent_.RunTask(task, true);
            } else {
                task.status = agent::TaskStatus::Failed;
                task.need_permission = false;
                task.error = "Permission denied by user.";
            }
        }

        // 展示结果
        std::cout << "[" << task.id << "] "
                  << "status = " << agent::ToString(task.status) << std::endl;

        if (task.status == agent::TaskStatus::Failed) {
            std::cout << "Error: " << task.error << std::endl;
        } else {
            std::cout << "--- Output ---\n";
            std::cout << task.result << std::endl;
            std::cout << "--- End ---" << std::endl;
        }
    }
    return 0;
}

void TuiApp::PrintWelcome() const {
    std::cout << "╔═════════════════════════════════════════╗\n";
    std::cout << "║         AI Coding Agent v0.2            ║\n";
    std::cout << "╠═════════════════════════════════════════╣\n";
    std::cout << "║  Tools: read | write | shell            ║\n";
    std::cout << "║  Type 'help' for usage info.            ║\n";
    std::cout << "╚═════════════════════════════════════════╝\n";
}

void TuiApp::PrintHelp() const {
    std::cout << "\nCommands:\n";
    std::cout << "  help              Show this help\n";
    std::cout << "  exit / quit       Quit application\n";
    std::cout << "\nTool commands:\n";
    std::cout << "  read <path>       Read a file\n";
    std::cout << "  write <path> <text>  Write text to a file\n";
    std::cout << "  shell <command>   Execute a shell command\n";
    std::cout << "  run <command>     Execute a shell command\n";
    std::cout << "\nExamples:\n";
    std::cout << "  read README.md\n";
    std::cout << "  write output.txt Hello, world!\n";
    std::cout << "  shell pwd\n";
}

}  // namespace devops::tui
