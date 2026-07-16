#include "McpStdioTransport.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace devops::mcp::internal {
namespace {
using namespace std::chrono_literals;

constexpr auto kIoPollInterval = std::chrono::milliseconds(20);
constexpr auto kRequestTimeout = std::chrono::milliseconds(30000);

std::string Trim(const std::string& value) {
    const auto begin = value.find_first_not_of(" \t\n\r\f\v");
    if (begin == std::string::npos) {
        return "";
    }
    const auto end = value.find_last_not_of(" \t\r\n\f\v");
    return value.substr(begin, end - begin + 1);
}

void AppendCapturedStderr(McpClient::SessionState& session, const char* data, std::size_t size) {
    constexpr std::size_t kMaxCapturedStderr = 16 * 1024;
    session.pending_stderr.append(data, size);
    if (session.pending_stderr.size() > kMaxCapturedStderr) {
        session.pending_stderr.erase(0, session.pending_stderr.size() - kMaxCapturedStderr);
    }
}

void DrainAvailableStderr(McpClient::SessionState& session) {
#ifdef _WIN32
    if (session.stderr_read == nullptr) {
        return;
    }

    while (true) {
        DWORD available = 0;
        if (!PeekNamedPipe(session.stderr_read, nullptr, 0, nullptr, &available, nullptr) ||
            available == 0) {
            return;
        }

        char buffer[512];
        DWORD bytes_read = 0;
        const DWORD requested = std::min<DWORD>(available, sizeof(buffer));
        if (!ReadFile(session.stderr_read, buffer, requested, &bytes_read, nullptr) ||
            bytes_read == 0) {
            return;
        }
        AppendCapturedStderr(session, buffer, bytes_read);
    }
#else
    if (session.stderr_read == -1) {
        return;
    }

    while (true) {
        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(session.stderr_read, &read_set);
        timeval timeout{0, 0};
        const int ready = select(session.stderr_read + 1, &read_set, nullptr, nullptr, &timeout);
        if (ready <= 0) {
            return;
        }

        char buffer[512];
        const ssize_t bytes_read = read(session.stderr_read, buffer, sizeof(buffer));
        if (bytes_read > 0) {
            AppendCapturedStderr(session, buffer, static_cast<std::size_t>(bytes_read));
            continue;
        }
        if (bytes_read == 0) {
            close(session.stderr_read);
            session.stderr_read = -1;
        }
        return;
    }
#endif
}

void AppendServerStderrToError(McpClient::SessionState& session, std::string& error) {
    DrainAvailableStderr(session);
    const std::string stderr_output = Trim(session.pending_stderr);
    if (!stderr_output.empty()) {
        error += "\nMCP server stderr:\n" + stderr_output;
    }
}

}  // namespace

void CloseSessionHandles(McpClient::SessionState& session) {
#ifdef _WIN32
    if (session.stdin_write != nullptr) {
        CloseHandle(session.stdin_write);
        session.stdin_write = nullptr;
    }
    if (session.stdout_read != nullptr) {
        CloseHandle(session.stdout_read);
        session.stdout_read = nullptr;
    }
    if (session.stderr_read != nullptr) {
        CloseHandle(session.stderr_read);
        session.stderr_read = nullptr;
    }
    if (session.thread_handle != nullptr) {
        CloseHandle(session.thread_handle);
        session.thread_handle = nullptr;
    }
    if (session.process_handle != nullptr) {
        const DWORD wait_result = WaitForSingleObject(session.process_handle, 1000);
        if (wait_result == WAIT_TIMEOUT) {
            TerminateProcess(session.process_handle, 1);
            WaitForSingleObject(session.process_handle, INFINITE);
        }
        CloseHandle(session.process_handle);
        session.process_handle = nullptr;
    }
#else
    if (session.stdin_write != -1) {
        close(session.stdin_write);
        session.stdin_write = -1;
    }
    if (session.stdout_read != -1) {
        close(session.stdout_read);
        session.stdout_read = -1;
    }
    if (session.stderr_read != -1) {
        close(session.stderr_read);
        session.stderr_read = -1;
    }
    if (session.process_id > 0) {
        int status = 0;
        if (waitpid(session.process_id, &status, WNOHANG) == 0) {
            kill(session.process_id, SIGTERM);
            std::this_thread::sleep_for(100ms);
            if (waitpid(session.process_id, &status, WNOHANG) == 0) {
                kill(session.process_id, SIGKILL);
                waitpid(session.process_id, &status, 0);
            }
        }
        session.process_id = -1;
    }
#endif

    session.launched = false;
    session.initialized = false;
    session.tools_loaded = false;
    session.cached_tools.clear();
    session.negotiated_protocol_version.clear();
    session.http_session_id.clear();
    session.pending_stdout.clear();
    session.pending_stderr.clear();
}

bool LaunchStdioServer(const McpServerConfig& server, McpClient::SessionState& session,
                       std::string& error) {
    if (server.command.empty()) {
        error = "Missing stdio command in config.";
        return false;
    }

#ifdef _WIN32
    SECURITY_ATTRIBUTES security_attributes;
    security_attributes.nLength = sizeof(SECURITY_ATTRIBUTES);
    security_attributes.bInheritHandle = TRUE;
    security_attributes.lpSecurityDescriptor = nullptr;

    HANDLE child_stdout_read = nullptr;
    HANDLE child_stdout_write = nullptr;
    HANDLE child_stdin_read = nullptr;
    HANDLE child_stdin_write = nullptr;
    HANDLE child_stderr_read = nullptr;
    HANDLE child_stderr_write = nullptr;

    if (!CreatePipe(&child_stdout_read, &child_stdout_write, &security_attributes, 0)) {
        error = "Failed to create MCP stdout pipe.";
        return false;
    }
    if (!CreatePipe(&child_stdin_read, &child_stdin_write, &security_attributes, 0)) {
        CloseHandle(child_stdout_read);
        CloseHandle(child_stdout_write);
        error = "Failed to create MCP stdin pipe.";
        return false;
    }
    if (!CreatePipe(&child_stderr_read, &child_stderr_write, &security_attributes, 0)) {
        CloseHandle(child_stdout_read);
        CloseHandle(child_stdout_write);
        CloseHandle(child_stdin_read);
        CloseHandle(child_stdin_write);
        error = "Failed to create MCP stderr pipe.";
        return false;
    }

    SetHandleInformation(child_stdout_read, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(child_stdin_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(child_stderr_read, HANDLE_FLAG_INHERIT, 0);

    std::string command_line = "cmd.exe /c " + server.command;
    std::string working_directory = std::filesystem::current_path().string();

    STARTUPINFOA startup_info;
    PROCESS_INFORMATION process_info;
    ZeroMemory(&startup_info, sizeof(startup_info));
    ZeroMemory(&process_info, sizeof(process_info));

    startup_info.cb = sizeof(startup_info);
    startup_info.dwFlags = STARTF_USESTDHANDLES;
    startup_info.hStdInput = child_stdin_read;
    startup_info.hStdOutput = child_stdout_write;
    startup_info.hStdError = child_stderr_write;

    const BOOL created =
        CreateProcessA(nullptr, command_line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                       nullptr, working_directory.c_str(), &startup_info, &process_info);
    const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();

    CloseHandle(child_stdin_read);
    CloseHandle(child_stdout_write);
    CloseHandle(child_stderr_write);

    if (!created) {
        CloseHandle(child_stdout_read);
        CloseHandle(child_stdin_write);
        CloseHandle(child_stderr_read);
        error = "Failed to launch MCP stdio server: " + std::to_string(create_error);
        return false;
    }

    session.process_handle = process_info.hProcess;
    session.thread_handle = process_info.hThread;
    session.stdin_write = child_stdin_write;
    session.stdout_read = child_stdout_read;
    session.stderr_read = child_stderr_read;
#else
    int stdin_pipe[2];
    int stdout_pipe[2];
    int stderr_pipe[2];

    if (pipe(stdin_pipe) == -1) {
        error = "Failed to create MCP stdin pipe.";
        return false;
    }
    if (pipe(stdout_pipe) == -1) {
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);
        error = "Failed to create MCP stdout pipe.";
        return false;
    }
    if (pipe(stderr_pipe) == -1) {
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        error = "Failed to create MCP stderr pipe.";
        return false;
    }

    const pid_t pid = fork();
    if (pid == -1) {
        close(stdin_pipe[0]);
        close(stdin_pipe[1]);
        close(stdout_pipe[0]);
        close(stdout_pipe[1]);
        close(stderr_pipe[0]);
        close(stderr_pipe[1]);
        error = "Failed to fork MCP stdio server.";
        return false;
    }

    if (pid == 0) {
        close(stdin_pipe[1]);
        close(stdout_pipe[0]);
        close(stderr_pipe[0]);

        dup2(stdin_pipe[0], STDIN_FILENO);
        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stderr_pipe[1], STDERR_FILENO);

        close(stdin_pipe[0]);
        close(stdout_pipe[1]);
        close(stderr_pipe[1]);

        execl("/bin/sh", "sh", "-c", server.command.c_str(), nullptr);
        _exit(127);
    }

    close(stdin_pipe[0]);
    close(stdout_pipe[1]);
    close(stderr_pipe[1]);

    session.process_id = pid;
    session.stdin_write = stdin_pipe[1];
    session.stdout_read = stdout_pipe[0];
    session.stderr_read = stderr_pipe[0];
    signal(SIGPIPE, SIG_IGN);
#endif

    session.launched = true;
    session.runtime_error.clear();
    session.pending_stdout.clear();
    session.pending_stderr.clear();
    session.tools_loaded = false;
    session.cached_tools.clear();
    return true;
}

bool WriteToServer(McpClient::SessionState& session, const std::string& message,
                   std::string& error) {
    std::string line = message;
    if (line.find('\n') != std::string::npos) {
        error = "MCP JSON message must not contain embedded newlines.";
        return false;
    }
    line.push_back('\n');

#ifdef _WIN32
    DWORD total_written = 0;
    while (total_written < line.size()) {
        DWORD bytes_written = 0;
        if (!WriteFile(session.stdin_write, line.data() + total_written,
                       static_cast<DWORD>(line.size() - total_written), &bytes_written, nullptr)) {
            error = "Failed to write to MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        total_written += bytes_written;
    }
#else
    std::size_t total_written = 0;
    while (total_written < line.size()) {
        const ssize_t bytes_written =
            write(session.stdin_write, line.data() + total_written, line.size() - total_written);
        if (bytes_written <= 0) {
            error = "Failed to write to MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        total_written += static_cast<std::size_t>(bytes_written);
    }
#endif

    return true;
}

bool ReadLineFromServer(McpClient::SessionState& session, std::string& line, std::string& error) {
    const auto deadline = std::chrono::steady_clock::now() + kRequestTimeout;

    while (std::chrono::steady_clock::now() < deadline) {
        const auto newline = session.pending_stdout.find('\n');
        if (newline != std::string::npos) {
            line = session.pending_stdout.substr(0, newline);
            session.pending_stdout.erase(0, newline + 1);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            return true;
        }

#ifdef _WIN32
        DrainAvailableStderr(session);
        DWORD available = 0;
        if (!PeekNamedPipe(session.stdout_read, nullptr, 0, nullptr, &available, nullptr)) {
            if (!session.pending_stdout.empty()) {
                line = session.pending_stdout;
                session.pending_stdout.clear();
                return true;
            }
            error = "Failed to read from MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }

        if (available == 0) {
            std::this_thread::sleep_for(kIoPollInterval);
            continue;
        }

        std::string buffer;
        buffer.resize(available);
        DWORD bytes_read = 0;
        if (!ReadFile(session.stdout_read, buffer.data(), available, &bytes_read, nullptr)) {
            error = "Failed to read from MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        session.pending_stdout.append(buffer.data(), bytes_read);
#else
        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(session.stdout_read, &read_set);
        if (session.stderr_read != -1) {
            FD_SET(session.stderr_read, &read_set);
        }

        timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = static_cast<suseconds_t>(kIoPollInterval.count() * 1000);

        const int highest_fd = session.stderr_read == -1
                                   ? session.stdout_read
                                   : std::max(session.stdout_read, session.stderr_read);
        const int ready = select(highest_fd + 1, &read_set, nullptr, nullptr, &timeout);
        if (ready < 0) {
            error = "Failed to read from MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        if (ready == 0) {
            continue;
        }
        if (session.stderr_read != -1 && FD_ISSET(session.stderr_read, &read_set)) {
            DrainAvailableStderr(session);
        }
        if (!FD_ISSET(session.stdout_read, &read_set)) {
            continue;
        }

        char buffer[512];
        const ssize_t bytes_read = read(session.stdout_read, buffer, sizeof(buffer));
        if (bytes_read < 0) {
            error = "Failed to read from MCP stdio server.";
            AppendServerStderrToError(session, error);
            return false;
        }
        if (bytes_read == 0) {
            if (!session.pending_stdout.empty()) {
                line = session.pending_stdout;
                session.pending_stdout.clear();
                return true;
            }
            error = "MCP stdio server closed the output pipe.";
            AppendServerStderrToError(session, error);
            return false;
        }
        session.pending_stdout.append(buffer, static_cast<std::size_t>(bytes_read));
#endif
    }

    error = "Timed out while waiting for MCP server response.";
    AppendServerStderrToError(session, error);
    return false;
}

}  // namespace devops::mcp::internal
