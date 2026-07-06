#pragma once

#include <string>

#include <string>

#include "agent/Task.h"

namespace devops::agent
{
    class Agent
    {
        public:
            Task CreateTask(const std::string & input);
            Task RunTask(Task task);

        private:
            int next_task_id = 1;
    };
} //namespace devops::agent

