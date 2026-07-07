#pragma once

#include <string>

namespace devops::permission {

enum class RiskLevel {
    Low,     // 普通文件读取等安全操作
    Medium,  // 文件写入（创建新文件）
    High     // 覆盖已有文件、删除、sudo、chmod、敏感路径访问等危险操作
};

std::string ToString(RiskLevel level);

}  // namespace devops::permission
