#pragma once

#include <string>

#include "PermissionDecision.h"
#include "PermissionRequest.h"
#include "RiskLevel.h"

namespace devops::permission {

struct ConfirmResult {
    bool allowed = false;
    std::string message;
    RiskLevel risk_level = RiskLevel::Low;
};

class PermissionManager {
public:
    PermissionRequest EvaluateRisk(const std::string& action,
                                   const std::string& target) const;

    PermissionDecision RequestConfirmation(const PermissionRequest& request) const;

    ConfirmResult ConfirmAction(const std::string& action,
                                const std::string& target) const;

private:
    bool IsSensitivePath(const std::string& target) const;
    bool FileExists(const std::string& path) const;
};

}  // namespace devops::permission
