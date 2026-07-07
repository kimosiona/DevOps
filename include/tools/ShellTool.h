#pragma once

#include <chrono>
#include <string>
#include <vector>

namespace devops::tools {

struct ShellOptions {
    std::string workingDirectory;
    std::chrono::milliseconds timeout{30000};
    std::vector<std::string> envVars;
    bool redirectStderr = true;
};

struct ShellResult {
    bool success = false;
    int exitCode = -1;
    std::string output;
    std::string errorOutput;
    std::string error;
    std::chrono::milliseconds duration{0};
};

class ShellTool {
public:
    ShellResult Execute(const std::string& command,
                        const ShellOptions& options = {}) const;

    ShellResult Execute(const std::vector<std::string>& args,
                        const ShellOptions& options = {}) const;

    static bool IsDangerous(const std::string& command);
    static bool IsPathSafe(const std::string& path);
    static const std::vector<std::string>& GetDangerousPatterns();

private:
    ShellResult ExecuteImpl(const std::string& command,
                            const ShellOptions& options) const;
};

}  // namespace devops::tools
