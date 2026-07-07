#include "tools/ShellTool.h"

#include <windows.h>
#include <process.h>
#include <cstdio>
#include <sstream>
#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>
#include <string>
#include <array>
#include <memory>

namespace devops::tools {

namespace {

const std::vector<std::string> DANGEROUS_PATTERNS = {
    "rm -rf", "rm -fr", "rm -r", "rm -f",
    "del /f", "del /s", "rd /s", "rd /q",
    "format", "diskpart",
    "shutdown", "restart",
    "curl.*|.*sh", "wget.*|.*sh",
    "powershell -c", "cmd /c",
    ">\\\\.\\", "> /dev",
};

bool IsSubstringMatch(const std::string& text, const std::string& pattern) {
    std::string lower_text = text;
    std::transform(lower_text.begin(), lower_text.end(), lower_text.begin(), ::tolower);
    std::string lower_pattern = pattern;
    std::transform(lower_pattern.begin(), lower_pattern.end(), lower_pattern.begin(), ::tolower);
    return lower_text.find(lower_pattern) != std::string::npos;
}

std::string Trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\n\r\f\v");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\n\r\f\v");
    return s.substr(start, end - start + 1);
}

std::string ReadPipe(HANDLE hPipe) {
    std::string output;
    std::array<char, 4096> buffer;
    DWORD bytesRead = 0;
    
    while (true) {
        if (!ReadFile(hPipe, buffer.data(), buffer.size(), &bytesRead, nullptr)) {
            break;
        }
        if (bytesRead == 0) {
            break;
        }
        output.append(buffer.data(), bytesRead);
    }
    return output;
}

}  // anonymous namespace

bool ShellTool::IsDangerous(const std::string& command) {
    for (const auto& pattern : DANGEROUS_PATTERNS) {
        if (IsSubstringMatch(command, pattern)) {
            return true;
        }
    }
    return false;
}

bool ShellTool::IsPathSafe(const std::string& path) {
    if (path.empty()) return true;
    if (path.find("..") != std::string::npos) return false;
    return true;
}

const std::vector<std::string>& ShellTool::GetDangerousPatterns() {
    return DANGEROUS_PATTERNS;
}

ShellResult ShellTool::Execute(const std::string& command,
                               const ShellOptions& options) {
    ShellResult result;
    
    if (command.empty()) {
        result.error = "Empty command";
        return result;
    }
    
    if (IsDangerous(command)) {
        result.error = "Dangerous command blocked: " + command;
        result.exitCode = -1;
        return result;
    }
    
    return ExecuteImpl(command, options);
}

ShellResult ShellTool::Execute(const std::vector<std::string>& args,
                               const ShellOptions& options) {
    if (args.empty()) {
        ShellResult result;
        result.error = "Empty command arguments";
        return result;
    }
    
    std::ostringstream cmd;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i > 0) cmd << " ";
        const std::string& arg = args[i];
        if (arg.find_first_of(" \t\n\r\"'\\$`(){}[];|&<>") != std::string::npos) {
            std::string escaped = arg;
            size_t pos = 0;
            while ((pos = escaped.find("\"", pos)) != std::string::npos) {
                escaped.replace(pos, 1, "\\\"");
                pos += 2;
            }
            cmd << "\"" << escaped << "\"";
        } else {
            cmd << arg;
        }
    }
    
    return Execute(cmd.str(), options);
}

ShellResult ShellTool::ExecuteImpl(const std::string& command,
                                   const ShellOptions& options) {
    ShellResult result;
    auto start_time = std::chrono::steady_clock::now();
    
    HANDLE hStdoutRead = nullptr, hStdoutWrite = nullptr;
    HANDLE hStderrRead = nullptr, hStderrWrite = nullptr;
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;
    
    if (!CreatePipe(&hStdoutRead, &hStdoutWrite, &sa, 0)) {
        result.error = "Failed to create stdout pipe";
        return result;
    }
    
    if (!options.redirectStderr) {
        if (!CreatePipe(&hStderrRead, &hStderrWrite, &sa, 0)) {
            CloseHandle(hStdoutRead);
            CloseHandle(hStdoutWrite);
            result.error = "Failed to create stderr pipe";
            return result;
        }
    }
    
    std::string cmdLine = "cmd.exe /c " + command;
    
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = hStdoutWrite;
    si.hStdError = options.redirectStderr ? hStdoutWrite : hStderrWrite;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    
    std::string workingDir = options.workingDirectory.empty() ? "." : options.workingDirectory;
    
    BOOL success = CreateProcessA(
        nullptr,
        const_cast<char*>(cmdLine.c_str()),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        workingDir.c_str(),
        &si,
        &pi
    );
    
    CloseHandle(hStdoutWrite);
    if (!options.redirectStderr) {
        CloseHandle(hStderrWrite);
    }
    
    if (!success) {
        CloseHandle(hStdoutRead);
        if (!options.redirectStderr) {
            CloseHandle(hStderrRead);
        }
        result.error = "Failed to create process: " + std::to_string(GetLastError());
        return result;
    }
    
    DWORD waitResult = WaitForSingleObject(pi.hProcess, 
        static_cast<DWORD>(options.timeout.count()));
    
    DWORD exitCode = 0;
    if (waitResult == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &exitCode);
        result.exitCode = static_cast<int>(exitCode);
        result.success = (exitCode == 0);
    } else if (waitResult == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, INFINITE);
        result.error = "Command timed out after " + 
                       std::to_string(options.timeout.count()) + "ms";
        result.exitCode = -1;
        result.success = false;
    } else {
        result.error = "Wait failed: " + std::to_string(GetLastError());
        result.exitCode = -1;
        result.success = false;
    }
    
    result.output = ReadPipe(hStdoutRead);
    if (!options.redirectStderr) {
        result.errorOutput = ReadPipe(hStderrRead);
    } else {
        result.errorOutput = "";
    }
    
    CloseHandle(hStdoutRead);
    if (!options.redirectStderr) {
        CloseHandle(hStderrRead);
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    
    auto end_time = std::chrono::steady_clock::now();
    result.duration = std::chrono::duration_cast<std::chrono::milliseconds>(
        end_time - start_time);
    
    return result;
}

std::string ShellTool::SanitizeCommand(const std::string& command) {
    return command;
}

std::string ShellTool::BuildFullCommand(const std::string& command,
                                        const ShellOptions& options) {
    return command;
}

}  // namespace devops::tools