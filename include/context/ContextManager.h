#pragma once

#include <string>
#include <vector>

namespace devops::context
{
    class ContextManager
    {
        public:
            void AddUserInput(const std::string & input);
            void AddAgentOutput(const std::string & output);
            std::vector<std::string> GetMessages()const;
            void Clear();

        private:
            std::vector<std::string> messages_;
    };

}   // namespace devops:context