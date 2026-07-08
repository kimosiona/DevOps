#include "tools/ShellTool.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <map>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace devops::tools {

namespace {

const std::vector<std::string> kDangerousPatterns = {
    "rm -rf", "rm -fr", "rm -r",    "rm -f",      "sudo ",    "chmod ",  "chown ",
    "mkfs",   "dd if=", "shutdown", "reboot",     "diskpart", "format ", "del /f",
    "del /s", "rd /s",  "rd /q",    "powershell", "cmd /c",   "> /dev",  ">\\\\.\\",
};

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string Trim(const std::string& value) {
    const auto begin = value.find_first_not_of(" \t\n\r\f\v");
    if (begin == std::string::npos) {
        return "";
    }

    const auto end = value.find_last_not_of(" \t\n\r\f\v");
    return value.substr(begin, end - begin + 1);
}

bool ContainsPattern(const std::string& text, const std::string& pattern) {
    return ToLower(text).find(ToLower(pattern)) != std::string::npos;
}

std::string QuoteArgument(const std::string& arg) {
    if (arg.empty()) {
        return "\"\"";
    }

    if (arg.find_first_of(" \t\n\r\"'\\$`(){}[];|&<>") == std::string::npos) {
        return arg;
    }

    std::string escaped = "\"";
    for (char c : arg) {
        if (c == '"' || c == '\\') {
            escaped.push_back('\\');
        }
        escaped.push_back(c);
    }
    escaped.push_back('"');
    return escaped;
}

#ifdef _WIN32

std::string TranslateCommand(const std::string& command) {
    const std::string trimmed = Trim(command);

    if (trimmed.rfind("touch ", 0) == 0) {
        const std::string filename = Trim(trimmed.substr(6));
        if (!filename.empty()) {
            return "type nul > " + filename;
        }
    }

    if (trimmed == "pwd") {
        return "cd";
    }

    std::istringstream iss(trimmed);
    std::string first_word;
    iss >> first_word;

    std::string rest;
    std::getline(iss, rest);
    rest = Trim(rest);

    static const std::map<std::string, std::string> kTranslationTable = {
        {"ls", "dir"},
        {"ll", "dir"},
        {"rm", "del"},
        {"cat", "type"},
        {"cp", "copy"},
        {"mv", "move"},
        {"clear", "cls"},
    };

    const auto it = kTranslationTable.find(first_word);
    if (it != kTranslationTable.end()) {
        if (rest.empty()) return it->second;
        return it->second + " " + rest;
    }

    return command;
}

std::string ReadPipe(HANDLE pipe) {
    std::string output;
    std::array<char, 4096> buffer{};
    DWORD bytes_read = 0;

    while (ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &bytes_read, nullptr) &&
           bytes_read > 0) {
        output.append(buffer.data(), bytes_read);
    }

    return output;
}

#else

void SetNonBlocking(int fd) {
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags != -1) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

void DrainPipe(int fd, std::string& output) {
    std::array<char, 4096> buffer{};

    while (true) {
        const ssize_t bytes_read = read(fd, buffer.data(), buffer.size());
        if (bytes_read > 0) {
            output.append(buffer.data(), static_cast<std::size_t>(bytes_read));
            continue;
        }
        break;
    }
}

#endif

}  // namespace

bool ShellTool::IsDangerous(const std::string& command) {
    for (const auto& pattern : kDangerousPatterns) {
        if (ContainsPattern(command, pattern)) {
            return true;
        }
    }
    return false;
}

bool ShellTool::IsPathSafe(const std::string& path) {
    if (path.empty()) {
        return true;
    }
    return path.find("..") == std::string::npos;
}

const std::vector<std::string>& ShellTool::GetDangerousPatterns() {
    return kDangerousPatterns;
}

ShellResult ShellTool::Execute(const std::string& command, const ShellOptions& options) const {
    ShellResult result;
    const std::string trimmed_command = Trim(command);

    if (trimmed_command.empty()) {
        result.error = "Empty command";
        return result;
    }

    return ExecuteImpl(trimmed_command, options);
}

ShellResult ShellTool::Execute(const std::vector<std::string>& args,
                               const ShellOptions& options) const {
    if (args.empty()) {
        ShellResult result;
        result.error = "Empty command arguments";
        return result;
    }

    std::ostringstream command;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0) {
            command << ' ';
        }
        command << QuoteArgument(args[i]);
    }

    return Execute(command.str(), options);
}

#ifdef _WIN32

ShellResult ShellTool::ExecuteImpl(const std::string& command, const ShellOptions& options) const {
    ShellResult result;
    const auto start_time = std::chrono::steady_clock::now();

    HANDLE stdout_read = nullptr;
    HANDLE stdout_write = nullptr;
    HANDLE stderr_read = nullptr;
    HANDLE stderr_write = nullptr;

    SECURITY_ATTRIBUTES security_attributes;
    security_attributes.nLength = sizeof(SECURITY_ATTRIBUTES);
    security_attributes.bInheritHandle = TRUE;
    security_attributes.lpSecurityDescriptor = nullptr;

    if (!CreatePipe(&stdout_read, &stdout_write, &security_attributes, 0)) {
        result.error = "Failed to create stdout pipe";
        return result;
    }

    if (!options.redirectStderr &&
        !CreatePipe(&stderr_read, &stderr_write, &security_attributes, 0)) {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
        result.error = "Failed to create stderr pipe";
        return result;
    }

    const std::string translated = TranslateCommand(command);
    std::string command_line = "cmd.exe /c " + translated;
    std::string working_directory =
        options.workingDirectory.empty() ? "." : options.workingDirectory;

    STARTUPINFOA startup_info;
    PROCESS_INFORMATION process_info;
    ZeroMemory(&startup_info, sizeof(startup_info));
    ZeroMemory(&process_info, sizeof(process_info));

    startup_info.cb = sizeof(startup_info);
    startup_info.dwFlags = STARTF_USESTDHANDLES;
    startup_info.hStdOutput = stdout_write;
    startup_info.hStdError = options.redirectStderr ? stdout_write : stderr_write;
    startup_info.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    const BOOL created =
        CreateProcessA(nullptr, command_line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                       nullptr, working_directory.c_str(), &startup_info, &process_info);

    CloseHandle(stdout_write);
    if (!options.redirectStderr) {
        CloseHandle(stderr_write);
    }

    if (!created) {
        CloseHandle(stdout_read);
        if (!options.redirectStderr) {
            CloseHandle(stderr_read);
        }
        result.error = "Failed to create process: " + std::to_string(GetLastError());
        return result;
    }

    const DWORD wait_result =
        WaitForSingleObject(process_info.hProcess, static_cast<DWORD>(options.timeout.count()));

    if (wait_result == WAIT_TIMEOUT) {
        TerminateProcess(process_info.hProcess, 1);
        WaitForSingleObject(process_info.hProcess, INFINITE);
        result.error = "Command timed out after " + std::to_string(options.timeout.count()) + "ms";
        result.exitCode = -1;
    } else if (wait_result == WAIT_OBJECT_0) {
        DWORD exit_code = 0;
        GetExitCodeProcess(process_info.hProcess, &exit_code);
        result.exitCode = static_cast<int>(exit_code);
        result.success = result.exitCode == 0;
    } else {
        result.error = "Wait failed: " + std::to_string(GetLastError());
        result.exitCode = -1;
    }

    result.output = ReadPipe(stdout_read);
    if (!options.redirectStderr) {
        result.errorOutput = ReadPipe(stderr_read);
    }

    CloseHandle(stdout_read);
    if (!options.redirectStderr) {
        CloseHandle(stderr_read);
    }
    CloseHandle(process_info.hProcess);
    CloseHandle(process_info.hThread);

    const auto end_time = std::chrono::steady_clock::now();
    result.duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    return result;
}

#else

ShellResult ShellTool::ExecuteImpl(const std::string& command, const ShellOptions& options) const {
    ShellResult result;
    const auto start_time = std::chrono::steady_clock::now();

    int stdout_pipe[2];
    int stderr_pipe[2];

    if (pipe(stdout_pipe) == -1) {
        result.error = "Failed to create stdout pipe";
        return result;
    }

    if (pipe(stderr_pipe) == -1) {
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        result.error = "Failed to create stderr pipe";
        return result;
    }

    const pid_t pid = fork();
    if (pid == -1) {
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        close(stderr_pipe[0]);
        close(stderr_pipe[1]);
        result.error = "Failed to fork process";
        return result;
    }

    if (pid == 0) {
        close(stdout_pipe[0]);
        close(stderr_pipe[0]);

        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(options.redirectStderr ? stdout_pipe[1] : stderr_pipe[1], STDERR_FILENO);

        close(stdout_pipe[1]);
        close(stderr_pipe[1]);

        if (!options.workingDirectory.empty() && chdir(options.workingDirectory.c_str()) != 0) {
            _exit(127);
        }

        for (const auto& env_var : options.envVars) {
            const auto equals = env_var.find('=');
            if (equals != std::string::npos) {
                const std::string name = env_var.substr(0, equals);
                const std::string value = env_var.substr(equals + 1);
                setenv(name.c_str(), value.c_str(), 1);
            }
        }

        execl("/bin/sh", "sh", "-c", command.c_str(), nullptr);
        _exit(127);
    }

    close(stdout_pipe[1]);
    close(stderr_pipe[1]);
    SetNonBlocking(stdout_pipe[0]);
    SetNonBlocking(stderr_pipe[0]);

    int status = 0;
    bool timed_out = false;

    while (true) {
        DrainPipe(stdout_pipe[0], result.output);
        if (!options.redirectStderr) {
            DrainPipe(stderr_pipe[0], result.errorOutput);
        }

        const pid_t wait_result = waitpid(pid, &status, WNOHANG);
        if (wait_result == pid) {
            break;
        }

        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start_time);
        if (elapsed >= options.timeout) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            timed_out = true;
            break;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    DrainPipe(stdout_pipe[0], result.output);
    if (!options.redirectStderr) {
        DrainPipe(stderr_pipe[0], result.errorOutput);
    }

    close(stdout_pipe[0]);
    close(stderr_pipe[0]);

    if (timed_out) {
        result.error = "Command timed out after " + std::to_string(options.timeout.count()) + "ms";
        result.exitCode = -1;
    } else if (WIFEXITED(status)) {
        result.exitCode = WEXITSTATUS(status);
        result.success = result.exitCode == 0;
    } else if (WIFSIGNALED(status)) {
        result.exitCode = 128 + WTERMSIG(status);
        result.error = "Command terminated by signal";
    } else {
        result.exitCode = -1;
        result.error = "Command terminated abnormally";
    }

    const auto end_time = std::chrono::steady_clock::now();
    result.duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    return result;
}

#endif

}  // namespace devops::tools