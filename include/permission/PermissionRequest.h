#pragma once

#include <string>

#include "RiskLevel.h"

namespace devops::permission {

struct PermissionRequest {
    std::string action;      // 动作描述，如 "file_write", "shell_exec", "file_delete"
    std::string target;      // 操作目标，如文件路径或命令字符串
    RiskLevel risk_level;    // 风险等级
    std::string reason;      // 风险评估原因
};

}  // namespace devops::permission
