#pragma once

#include <string>

namespace devops::permission {

enum class RiskLevel {
    Low,
    Medium,
    High
};

std::string ToString(RiskLevel level);

}  // namespace devops::permission
