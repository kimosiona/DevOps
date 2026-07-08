#pragma once

#include <string>

#include "PermissionRequest.h"
#include "RiskLevel.h"

namespace devops::permission {

class PermissionManager {
   public:
    PermissionRequest EvaluateRisk(const std::string& action, const std::string& target) const;

    bool IsAutoApproved(const PermissionRequest& request) const;

   private:
    bool IsSensitivePath(const std::string& target) const;
    bool FileExists(const std::string& path) const;
};

}  // namespace devops::permission
