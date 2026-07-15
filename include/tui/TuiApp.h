#pragma once

#include "agent/Agent.h"
#include"tui/TuiViewModel.h"

namespace devops::tui {
class TuiApp {
   public:
    int Run();

   private:
    agent::Agent agent_;

    void PrintWelcome() const;
    void PrintHelp() const;
    void PrintHelp(const std::string& command) const;

    std::vector<std::string> GetCommandSuggestions(const std::string& prefix) const;
    char GetChar() const;
};

}  // namespace devops::tui
