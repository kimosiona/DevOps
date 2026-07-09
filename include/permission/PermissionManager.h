#pragma once

#include <string>
#include <vector>

#include "PermissionRequest.h"
#include "RiskLevel.h"

namespace devops::permission {

class PermissionManager {
   public:
    PermissionManager();
    explicit PermissionManager(std::string config_path);

    PermissionRequest EvaluateRisk(const std::string& action, const std::string& target) const;

    bool IsAutoApproved(const PermissionRequest& request) const;

   private:
    struct PermissionRules {
        std::vector<std::string> dangerous_commands;
        std::vector<std::string> protected_paths;
        std::vector<std::string> require_confirmation_for;
    };

    static PermissionRules LoadRules(const std::string& config_path);
    static PermissionRules DefaultRules();

    bool IsSensitivePath(const std::string& target) const;
    bool MentionsSensitivePath(const std::string& text) const;
    bool IsDangerousCommand(const std::string& command) const;
    bool RequiresConfirmation(const std::string& action) const;
    bool FileExists(const std::string& path) const;

    PermissionRules rules_;
};

}  // namespace devops::permission
