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

            std::cout << "[task] id = " << task.id << std::endl
                    << "status = " << agent::ToString(task.status) << std::endl;

            task = agent_.RunTask(task);

            std::cout << "[task] id = " << task.id << std::endl
                    << "status = " << agent::ToString(task.status) << std::endl;

            std::cout << task.result << std::endl;
        }
        return 0;
    }

    void TuiApp::PrintWelcome() const
    {
        std::cout << "AI Coding Agent\n";
        std::cout << "Type a programming task, or type 'help' / 'exit' or 'quit'.\n";
    }

    void TuiApp::PrintHelp()    const
    {
        std::cout << "Commands:\n";
        std::cout << "  help    Show help\n";
        std::cout << "  exit    Quit application\n";
        std::cout << "\n";
        std::cout << "Example:\n";
        std::cout << "read README.md and summarize it\n";
    }

}   //namespace devops::tui
