#include "logging/Logger.h"

#include <chrono>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>

#include "filesystem"

namespace devops::logging {
namespace {
std::string CurrentTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
}
}  // namespace
}  // namespace devops::logging
