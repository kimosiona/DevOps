#pragma once

#include <string>

#include "RiskLevel.h"

namespace devops::permission {

struct PermissionRequest {
    std::string action;
    std::string target;
    RiskLevel risk_level;
    std::string reason;
};

}  // namespace devops::permission
