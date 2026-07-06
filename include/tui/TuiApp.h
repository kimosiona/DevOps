#pragma once

#include "agent/Agent.h"

namespace devops::tui
{
    class TuiApp
    {
        public:
            int Run();

        private:
            agent::Agent agent_;

            void PrintWelcome() const;
            void PrintHelp()    const;
    };

}  //namespace devops::tui