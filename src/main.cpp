#include <filesystem>
#include <iostream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

#include "runtime/RuntimePaths.h"
#include "tui/TuiApp.h"

namespace {

void PrintUsage(const char* program) {
    std::cout << "AI Coding Agent " << DEVOPS_AGENT_VERSION << "\n\n"
              << "Usage:\n"
              << "  " << program << " [--project <directory>]\n"
              << "  " << program << " --doctor [--project <directory>]\n"
              << "  " << program << " --version\n\n"
              << "Options:\n"
              << "  --project <directory>  Use a project as the tool working directory.\n"
              << "  --doctor               Show portable installation paths and configuration.\n"
              << "  --help                  Show this help.\n"
              << "  --version               Show the application version.\n";
}

int PrintDoctor() {
    namespace fs = std::filesystem;
    const fs::path config_directory = devops::runtime::ConfigDirectory();
    const fs::path state_directory = devops::runtime::StateDirectory();
    const fs::path project_directory = fs::current_path();

    std::cout << "AI Coding Agent doctor\n"
              << "Version: " << DEVOPS_AGENT_VERSION << "\n"
              << "Executable: " << devops::runtime::ExecutablePath().string() << "\n"
              << "Project: " << project_directory.string() << "\n"
              << "Config: " << config_directory.string() << "\n"
              << "State: " << state_directory.string() << "\n";

    bool ready = true;
    for (const char* file_name : {"permissions.json", "skills.json", "mcp_servers.json"}) {
        const fs::path path = config_directory / file_name;
        const bool exists = fs::is_regular_file(path);
        std::cout << (exists ? "[ok] " : "[missing] ") << path.string() << "\n";
        ready = ready && exists;
    }
    std::cout << "DeepSeek API: "
              << (std::getenv("DEEPSEEK_API_KEY") == nullptr ? "not configured (optional)"
                                                             : "configured")
              << "\n";
    return ready ? 0 : 1;
}

}  // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
#endif
    namespace fs = std::filesystem;
    devops::runtime::InitializeRuntimePaths(argc > 0 ? argv[0] : "devops_app");

    fs::path project_directory;
    bool run_doctor = false;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        if (argument == "--help" || argument == "-h") {
            PrintUsage(argv[0]);
            return 0;
        }
        if (argument == "--version") {
            std::cout << "AI Coding Agent " << DEVOPS_AGENT_VERSION << "\n";
            return 0;
        }
        if (argument == "--doctor") {
            run_doctor = true;
            continue;
        }
        if (argument == "--project") {
            if (index + 1 >= argc) {
                std::cerr << "Missing directory after --project.\n";
                return 2;
            }
            project_directory = argv[++index];
            continue;
        }
        if (argument.rfind("--project=", 0) == 0) {
            project_directory = argument.substr(10);
            continue;
        }

        std::cerr << "Unknown option: " << argument << "\n";
        PrintUsage(argv[0]);
        return 2;
    }

    if (!project_directory.empty()) {
        std::error_code error;
        if (!fs::is_directory(project_directory, error) || error) {
            std::cerr << "Project directory does not exist: " << project_directory.string() << "\n";
            return 2;
        }
        fs::current_path(project_directory, error);
        if (error) {
            std::cerr << "Unable to enter project directory: " << error.message() << "\n";
            return 2;
        }
    }

    if (run_doctor) {
        return PrintDoctor();
    }

    devops::tui::TuiApp app;

    return app.Run();
}
