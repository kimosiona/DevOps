#include "permission/RiskLevel.h"

namespace devops::permission {

std::string ToString(RiskLevel level) {
    switch (level) {
        case RiskLevel::Low:
            return "low";
        case RiskLevel::Medium:
            return "medium";
        case RiskLevel::High:
            return "high";
    }
    return "unknown";
}

}  // namespace devops::permission
