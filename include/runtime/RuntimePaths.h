#pragma once

#include <filesystem>
#include <string>

namespace devops::runtime {

void InitializeRuntimePaths(const std::string& argv0);
bool RuntimePathsInitialized();

std::filesystem::path ExecutablePath();
std::filesystem::path ConfigDirectory();
std::filesystem::path StateDirectory();

std::filesystem::path ResolveConfigFile(const std::string& file_name,
                                        const std::filesystem::path& fallback = {});
std::filesystem::path ResolveStateFile(const std::string& file_name,
                                       const std::filesystem::path& fallback = {});

}  // namespace devops::runtime
