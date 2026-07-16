#include "permission/PermissionManager.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "runtime/RuntimePaths.h"

namespace fs = std::filesystem;

namespace devops::permission {

namespace {

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string Trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) {
        return "";
    }
    const auto end = text.find_last_not_of(" \t\n\r");
    return text.substr(start, end - start + 1);
}

std::string NormalizeSeparators(std::string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    return value;
}

std::string StripTrailingSlash(std::string value) {
    while (value.size() > 1 && value.back() == '/') {
        value.pop_back();
    }
    return value;
}

bool IsTokenCharacter(char c) {
    const auto value = static_cast<unsigned char>(c);
    return std::isalnum(value) || c == '_' || c == '-' || c == '.';
}

bool ContainsCommandToken(const std::string& command, const std::string& token) {
    std::size_t position = 0;
    while ((position = command.find(token, position)) != std::string::npos) {
        const bool left_boundary = position == 0 || !IsTokenCharacter(command[position - 1]);
        const std::size_t right = position + token.size();
        const bool right_boundary = right >= command.size() || !IsTokenCharacter(command[right]);
        if (left_boundary && right_boundary) {
            return true;
        }
        ++position;
    }
    return false;
}

std::string UnescapeJsonString(const std::string& value) {
    std::string output;
    bool escaping = false;
    for (char c : value) {
        if (escaping) {
            switch (c) {
                case 'n':
                    output.push_back('\n');
                    break;
                case 'r':
                    output.push_back('\r');
                    break;
                case 't':
                    output.push_back('\t');
                    break;
                default:
                    output.push_back(c);
                    break;
            }
            escaping = false;
        } else if (c == '\\') {
            escaping = true;
        } else {
            output.push_back(c);
        }
    }
    return output;
}

std::vector<std::string> ParseStringArray(const std::string& json, const std::string& key) {
    const std::string quoted_key = "\"" + key + "\"";
    const auto key_position = json.find(quoted_key);
    if (key_position == std::string::npos) {
        return {};
    }

    const auto array_start = json.find('[', key_position + quoted_key.size());
    if (array_start == std::string::npos) {
        return {};
    }
    const auto array_end = json.find(']', array_start + 1);
    if (array_end == std::string::npos) {
        return {};
    }

    std::vector<std::string> values;
    bool in_string = false;
    bool escaping = false;
    std::string current;
    for (std::size_t i = array_start + 1; i < array_end; ++i) {
        const char c = json[i];
        if (!in_string) {
            if (c == '"') {
                in_string = true;
                current.clear();
            }
            continue;
        }

        if (escaping) {
            current.push_back('\\');
            current.push_back(c);
            escaping = false;
        } else if (c == '\\') {
            escaping = true;
        } else if (c == '"') {
            const std::string value = Trim(UnescapeJsonString(current));
            if (!value.empty()) {
                values.push_back(value);
            }
            in_string = false;
        } else {
            current.push_back(c);
        }
    }
    return values;
}

std::string FindConfigPath(const std::string& requested_path) {
    if (!requested_path.empty() && fs::exists(requested_path)) {
        return requested_path;
    }

    const fs::path packaged_config = runtime::ResolveConfigFile("permissions.json", fs::path());
    if (!packaged_config.empty()) {
        return packaged_config.string();
    }

    std::error_code ec;
    fs::path current = fs::current_path(ec);
    while (!ec && !current.empty()) {
        const fs::path candidate = current / "config" / "permissions.json";
        if (fs::exists(candidate, ec)) {
            return candidate.string();
        }

        const fs::path parent = current.parent_path();
        if (parent == current) {
            break;
        }
        current = parent;
    }

    return requested_path;
}

bool IsActionListed(const std::vector<std::string>& actions, const std::string& action) {
    return std::find(actions.begin(), actions.end(), action) != actions.end();
}

}  // namespace

PermissionManager::PermissionManager() : PermissionManager("config/permissions.json") {}

PermissionManager::PermissionManager(std::string config_path)
    : rules_(LoadRules(std::move(config_path))) {}

PermissionManager::PermissionRules PermissionManager::DefaultRules() {
    PermissionRules rules;
    rules.dangerous_commands = {"rm",     "rmdir",    "del",    "rd",         "sudo",
                                "chmod",  "chown",    "mkfs",   "dd",         "diskpart",
                                "format", "shutdown", "reboot", "Remove-Item"};
    rules.protected_paths = {"/etc",
                             "/sys",
                             "/proc",
                             "/boot",
                             "/System",
                             "/Library",
                             "/private",
                             "~/.ssh",
                             "C:/Windows",
                             "C:/Program Files",
                             "C:/Program Files (x86)",
                             "C:/Users/*/.ssh"};
    rules.require_confirmation_for = {"file_delete", "overwrite_file", "execute_shell",
                                      "write_protected_path", "edit_file"};
    return rules;
}

PermissionManager::PermissionRules PermissionManager::LoadRules(const std::string& config_path) {
    PermissionRules rules = DefaultRules();
    const std::string resolved_path = FindConfigPath(config_path);

    std::ifstream file(resolved_path);
    if (!file) {
        return rules;
    }

    const std::string json((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());

    auto dangerous_commands = ParseStringArray(json, "dangerous_commands");
    auto protected_paths = ParseStringArray(json, "protected_paths");
    auto confirmation_actions = ParseStringArray(json, "require_confirmation_for");

    if (!dangerous_commands.empty()) {
        rules.dangerous_commands = dangerous_commands;
    }
    if (!protected_paths.empty()) {
        rules.protected_paths = protected_paths;
    }
    if (!confirmation_actions.empty()) {
        rules.require_confirmation_for = confirmation_actions;
    }

    return rules;
}

bool PermissionManager::IsSensitivePath(const std::string& target) const {
    const std::string normalized_target =
        StripTrailingSlash(ToLower(NormalizeSeparators(Trim(target))));

    for (const auto& protected_path : rules_.protected_paths) {
        std::string normalized_prefix =
            StripTrailingSlash(ToLower(NormalizeSeparators(Trim(protected_path))));
        if (normalized_prefix.empty()) {
            continue;
        }

        const bool contains_wildcard = normalized_prefix.find('*') != std::string::npos;
        if (contains_wildcard) {
            const auto wildcard = normalized_prefix.find('*');
            const std::string before = normalized_prefix.substr(0, wildcard);
            const std::string after = normalized_prefix.substr(wildcard + 1);
            if (normalized_target.rfind(before, 0) == 0 &&
                normalized_target.size() >= after.size() &&
                normalized_target.compare(normalized_target.size() - after.size(), after.size(),
                                          after) == 0) {
                return true;
            }
            continue;
        }

        if (normalized_target == normalized_prefix ||
            normalized_target.rfind(normalized_prefix + "/", 0) == 0) {
            return true;
        }
    }
    return false;
}

bool PermissionManager::MentionsSensitivePath(const std::string& text) const {
    const std::string normalized_text =
        StripTrailingSlash(ToLower(NormalizeSeparators(Trim(text))));

    for (const auto& protected_path : rules_.protected_paths) {
        const std::string normalized_path =
            StripTrailingSlash(ToLower(NormalizeSeparators(Trim(protected_path))));
        if (normalized_path.empty() || normalized_path.find('*') != std::string::npos) {
            continue;
        }

        if (ContainsCommandToken(normalized_text, normalized_path)) {
            return true;
        }
    }
    return false;
}

bool PermissionManager::IsDangerousCommand(const std::string& command) const {
    const std::string normalized_command = ToLower(command);
    for (const auto& pattern : rules_.dangerous_commands) {
        const std::string normalized_pattern = ToLower(Trim(pattern));
        if (normalized_pattern.empty()) {
            continue;
        }

        const bool token_like =
            normalized_pattern.find_first_of(" \t/\\><|&;") == std::string::npos;
        if (token_like && ContainsCommandToken(normalized_command, normalized_pattern)) {
            return true;
        }
        if (!token_like && normalized_command.find(normalized_pattern) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool PermissionManager::RequiresConfirmation(const std::string& action) const {
    return IsActionListed(rules_.require_confirmation_for, action);
}

bool PermissionManager::FileExists(const std::string& path) const {
    std::error_code ec;
    return fs::exists(path, ec) && fs::is_regular_file(path, ec);
}

PermissionRequest PermissionManager::EvaluateRisk(const std::string& action,
                                                  const std::string& target) const {
    PermissionRequest request;
    request.action = action;
    request.target = target;

    if (action == "file_read") {
        if (IsSensitivePath(target)) {
            request.risk_level = RiskLevel::Medium;
            request.reason = "Reading from a protected path configured in permissions.json.";
        } else {
            request.risk_level = RiskLevel::Low;
            request.reason = "Reading a file is safe.";
        }
        return request;
    }

    if (action == "file_write") {
        if (IsSensitivePath(target)) {
            request.risk_level = RiskLevel::High;
            request.reason = "Writing to a protected path configured in permissions.json.";
        } else if (FileExists(target)) {
            request.risk_level = RiskLevel::High;
            request.reason = "File already exists and will be overwritten.";
        } else {
            request.risk_level = RiskLevel::Medium;
            request.reason = "Creating a new file.";
        }
        return request;
    }

    if (action == "file_edit") {
        request.risk_level = RiskLevel::High;
        if (IsSensitivePath(target)) {
            request.reason = "Editing a protected path configured in permissions.json.";
        } else if (!FileExists(target)) {
            request.reason = "The file to edit does not exist.";
        } else {
            request.reason = "Editing changes an existing file.";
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
            request.reason = "Shell command matches permissions.json dangerous command rules.";
        } else if (MentionsSensitivePath(target)) {
            request.risk_level = RiskLevel::High;
            request.reason = "Shell command references a protected path.";
        } else if (RequiresConfirmation("execute_shell")) {
            request.risk_level = RiskLevel::Medium;
            request.reason = "Shell command, please review before execution.";
        } else {
            request.risk_level = RiskLevel::Low;
            request.reason = "Shell command does not match configured risky rules.";
        }
        return request;
    }

    request.risk_level = RiskLevel::High;
    request.reason = "Unknown action, treating as high risk by default.";
    return request;
}

bool PermissionManager::IsAutoApproved(const PermissionRequest& request) const {
    return request.risk_level == RiskLevel::Low || request.risk_level == RiskLevel::Medium;
}

}  // namespace devops::permission
