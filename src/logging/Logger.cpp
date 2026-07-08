#include "logging/Logger.h"

#include <chrono>
<<<<<<< Updated upstream
=======
#include <ctime>
>>>>>>> Stashed changes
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
<<<<<<< Updated upstream
}
=======

    std::ostringstream output;
    output << std::put_time(std::localtime(&time), "%Y-%m-%d %H:%M:%S");
    return output.str();
}

std::string EscaprJson(const std::string& value) {
    std::string escaped;
    for (char c : value) {
        switch (c) {
            case '\\':
                escaped += "\\\\";
                break;
            case '"':
                escaped += "\\\"";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                escaped += c;
                break;
        }
    }
    return escaped;
}

>>>>>>> Stashed changes
}  // namespace
}  // namespace devops::logging
