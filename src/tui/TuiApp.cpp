#include <tui/TuiApp.h>

#include <iostream>
#include <string>

#include "agent/Task.h"

namespace devops::tui
{
    int TuiApp::Run()
    {
        PrintWelcome();

        std::string input;

        while(1)
        {
            std::cout << "\nagent> ";

            if(!std::getline(std::cin, input))
            {
                std::cout << "\nInput closed. Bye.\n";
                break;
            }
            if(input.empty())
            {
                continue;
            }
            if(input == "exit" || input == "quit")
            {
                std::cout << "Bye.\n";
                break;
            }
            if(input == "help")
            {
                PrintHelp();
                continue;
            }


        auto task = agent_.CreateTask(input);

        std::cout << "\n[" << task.id << "] "
                  << "status = " << agent::ToString(task.status)
                  << ", input = \"" << task.input << "\"" << std::endl;

        // 执行任务
        std::cout << "-> Planning...\n";
        task = agent_.RunTask(task);

        // 展示结果
        std::cout << "[" << task.id << "] "
                  << "status = " << agent::ToString(task.status) << std::endl;

        if (task.status == agent::TaskStatus::Failed) {
            std::cout << "Error: " << task.result << std::endl;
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
    std::cout << "║  Tools: read | write | shell | search   ║\n";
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
    std::cout << "  search <query>    Search the web (placeholder)\n";
    std::cout << "\nExamples:\n";
    std::cout << "  read README.md\n";
    std::cout << "  write output.txt Hello, world!\n";
    std::cout << "  shell ls -la\n";
    std::cout << "  search how to sort in C++\n";
}





}   //namespace devops::tui
