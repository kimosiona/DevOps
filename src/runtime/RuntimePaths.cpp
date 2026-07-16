#include "runtime/RuntimePaths.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace devops::runtime {
namespace {

struct RuntimePathState {
    bool initialized = false;
    fs::path executable_path;
    fs::path config_directory;
    fs::path state_directory;
};

RuntimePathState& State() {
    static RuntimePathState state;
    return state;
}

fs::path NormalizePath(const fs::path& path) {
    if (path.empty()) {
        return {};
    }

    std::error_code error;
    const fs::path canonical = fs::weakly_canonical(path, error);
    if (!error) {
        return canonical;
    }

    error.clear();
    const fs::path absolute = fs::absolute(path, error);
    return error ? path : absolute;
}

fs::path DetectExecutablePath(const std::string& argv0) {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD size =
        GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (size > 0 && size < buffer.size()) {
        buffer.resize(size);
        return NormalizePath(fs::path(buffer));
    }
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size > 0) {
        std::vector<char> buffer(size + 1, '\0');
        if (_NSGetExecutablePath(buffer.data(), &size) == 0) {
            return NormalizePath(fs::path(buffer.data()));
        }
    }
#else
    std::vector<char> buffer(4096, '\0');
    const ssize_t size = readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
    if (size > 0) {
        buffer[static_cast<std::size_t>(size)] = '\0';
        return NormalizePath(fs::path(buffer.data()));
    }
#endif

    return NormalizePath(fs::path(argv0));
}

fs::path FindConfigDirectory(const fs::path& executable_path) {
    if (const char* configured = std::getenv("DEVOPS_AGENT_CONFIG_DIR");
        configured != nullptr && *configured != '\0') {
        return NormalizePath(configured);
    }

    std::vector<fs::path> candidates;
    if (!executable_path.empty()) {
        const fs::path executable_directory = executable_path.parent_path();
        candidates.push_back(executable_directory / ".." / "config");
        candidates.push_back(executable_directory / "config");
    }
    candidates.push_back(fs::current_path() / "config");

    std::error_code error;
    for (const auto& candidate : candidates) {
        if (fs::is_directory(candidate, error) && !error) {
            return NormalizePath(candidate);
        }
        error.clear();
    }

    return NormalizePath(candidates.back());
}

fs::path FindStateDirectory() {
    if (const char* configured = std::getenv("DEVOPS_AGENT_STATE_DIR");
        configured != nullptr && *configured != '\0') {
        return NormalizePath(configured);
    }

#ifdef _WIN32
    if (const char* app_data = std::getenv("APPDATA"); app_data != nullptr && *app_data != '\0') {
        return NormalizePath(fs::path(app_data) / "DevOpsAgent");
    }
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        return NormalizePath(fs::path(home) / "Library" / "Application Support" / "DevOpsAgent");
    }
#else
    if (const char* state_home = std::getenv("XDG_STATE_HOME");
        state_home != nullptr && *state_home != '\0') {
        return NormalizePath(fs::path(state_home) / "devops-agent");
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        return NormalizePath(fs::path(home) / ".local" / "state" / "devops-agent");
    }
#endif

    return NormalizePath(fs::current_path() / ".devops-agent");
}

}  // namespace

void InitializeRuntimePaths(const std::string& argv0) {
    RuntimePathState& state = State();
    state.executable_path = DetectExecutablePath(argv0);
    state.config_directory = FindConfigDirectory(state.executable_path);
    state.state_directory = FindStateDirectory();
    state.initialized = true;
}

bool RuntimePathsInitialized() {
    return State().initialized;
}

fs::path ExecutablePath() {
    return State().executable_path;
}

fs::path ConfigDirectory() {
    return State().config_directory;
}

fs::path StateDirectory() {
    return State().state_directory;
}

fs::path ResolveConfigFile(const std::string& file_name, const fs::path& fallback) {
    if (RuntimePathsInitialized()) {
        const fs::path candidate = ConfigDirectory() / file_name;
        std::error_code error;
        if (fs::is_regular_file(candidate, error) && !error) {
            return candidate;
        }
    }
    return fallback;
}

fs::path ResolveStateFile(const std::string& file_name, const fs::path& fallback) {
    if (RuntimePathsInitialized()) {
        return StateDirectory() / file_name;
    }
    return fallback;
}

}  // namespace devops::runtime
