#include "permission/PermissionManager.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace devops::permission {

static const std::vector<std::string> kSensitivePrefixes = {
    "/etc",
    "/sys",
    "/proc",
    "/boot",
    "C:\\Windows",
    "C:\\WINDOWS",
    "c:\\windows",
    "C:\\Program Files",
    "c:\\program files",
    "C:\\Program Files (x86)",
    "c:\\program files (x86)",
};

static const std::vector<std::string> kDangerousCommandPatterns = {
    "rm -rf", "rm -fr", "rm -r",    "rm -f",  "sudo ",    "chmod ",  "chown ",
    "mkfs",   "dd if=", "shutdown", "reboot", "diskpart", "format ", "del /f",
    "del /s", "rd /s",  "rd /q",    "> /dev", ">\\\\.\\",
};

namespace {

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string Trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\n\r");
    return text.substr(start, end - start + 1);
}

}  // namespace

bool PermissionManager::IsSensitivePath(const std::string& target) const {
    std::string lower = ToLower(target);
    for (const auto& prefix : kSensitivePrefixes) {
        if (lower.rfind(ToLower(prefix), 0) == 0) {
            return true;
        }
    }
    return false;
}

bool PermissionManager::FileExists(const std::string& path) const {
    std::error_code ec;
    return fs::exists(path, ec) && fs::is_regular_file(path, ec);
}

bool IsDangerousCommand(const std::string& command) {
    const std::string lower_command = ToLower(command);
    for (const auto& pattern : kDangerousCommandPatterns) {
        if (lower_command.find(ToLower(pattern)) != std::string::npos) {
            return true;
        }
    }
    return false;
}

PermissionRequest PermissionManager::EvaluateRisk(const std::string& action,
                                                  const std::string& target) const {
    PermissionRequest request;
    request.action = action;
    request.target = target;

    if (action == "file_read") {
        if (IsSensitivePath(target)) {
            request.risk_level = RiskLevel::Medium;
            request.reason = "Reading from a sensitive system path.";
        } else {
            request.risk_level = RiskLevel::Low;
            request.reason = "Reading a file is safe.";
        }
        return request;
    }

    if (action == "file_write") {
        if (IsSensitivePath(target)) {
            request.risk_level = RiskLevel::High;
            request.reason = "Writing to a sensitive system path may damage the system.";
        } else if (FileExists(target)) {
            request.risk_level = RiskLevel::High;
            request.reason = "File already exists and will be overwritten.";
        } else {
            request.risk_level = RiskLevel::Medium;
            request.reason = "Creating a new file.";
        }
        return request;
    }

    if (action == "file_delete") {
        request.risk_level = RiskLevel::High;
        request.reason = "Deleting a file is irreversible.";
        return request;
    }

    if (action == "shell_exec") {
        if (IsDangerousCommand(target)) {
            request.risk_level = RiskLevel::High;
            request.reason = "Shell command matches a dangerous command pattern.";
        } else if (IsSensitivePath(target)) {
            request.risk_level = RiskLevel::High;
            request.reason = "Shell command may affect sensitive system paths.";
        } else {
            request.risk_level = RiskLevel::Medium;
            request.reason = "Shell command, please review before execution.";
        }
        return request;
    }

    request.risk_level = RiskLevel::High;
    request.reason = "Unknown action, treating as high risk by default.";
    return request;
}

PermissionDecision PermissionManager::RequestConfirmation(const PermissionRequest& request) const {
    PermissionDecision decision;

    if (request.risk_level == RiskLevel::Low || request.risk_level == RiskLevel::Medium) {
        decision.allowed = true;
        decision.message = ToString(request.risk_level) + " risk, auto-approved.";
        return decision;
    }

    std::cout << "\n=== Permission Required ===" << std::endl;
    std::cout << "Action:     " << request.action << std::endl;
    std::cout << "Target:     " << request.target << std::endl;
    std::cout << "Risk Level: " << ToString(request.risk_level) << std::endl;
    std::cout << "Reason:     " << request.reason << std::endl;
    std::cout << "============================" << std::endl;

    while (true) {
        std::cout << "Allow this operation? [y/N]: ";
        std::string response;
        if (!std::getline(std::cin, response)) {
            decision.allowed = false;
            decision.message = "Input closed, operation denied.";
            return decision;
        }

        response = Trim(response);
        if (response == "y" || response == "Y" || response == "yes" || response == "Yes") {
            decision.allowed = true;
            decision.message = "User approved.";
            return decision;
        }
        if (response.empty() || response == "n" || response == "N" || response == "no" ||
            response == "No") {
            decision.allowed = false;
            decision.message = "User denied.";
            return decision;
        }
        std::cout << "Please answer 'y' or 'n'." << std::endl;
    }
}

ConfirmResult PermissionManager::ConfirmAction(const std::string& action,
                                               const std::string& target) const {
    ConfirmResult result;
    auto request = EvaluateRisk(action, target);
    auto decision = RequestConfirmation(request);

    result.allowed = decision.allowed;
    result.message = decision.message;
    result.risk_level = request.risk_level;
    return result;
}

}  // namespace devops::permission
