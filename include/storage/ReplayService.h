#pragma once

#include <string>

namespace devops::storage {

struct ReplayResult {
    bool success = false;
    std::string output;
    std::string error;
};

class ReplayService {
   public:
    ReplayResult ReplayTask(const std::string& task_id) const;
};

}  // namespace devops::storage
