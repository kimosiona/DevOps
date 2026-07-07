#pragma once

#include <string>

#include "PermissionDecision.h"
#include "PermissionRequest.h"
#include "RiskLevel.h"

namespace devops::permission {

class PermissionManager {
public:
    // 根据动作和目标评估风险等级，返回 PermissionRequest
    PermissionRequest EvaluateRisk(const std::string& action, const std::string& target) const;

    // 向用户展示风险并请求确认，返回 PermissionDecision
    PermissionDecision RequestConfirmation(const PermissionRequest& request) const;

private:
    bool IsSensitivePath(const std::string& target) const;
    bool IsDangerousCommand(const std::string& target) const;
    bool FileExists(const std::string& path) const;
};

}  // namespace devops::permission
