#include "skills/WebSearchSkillExecutor.h"

#include "tools/WebSearchTool.h"

namespace {

std::string Trim(const std::string& text) {
    const auto start = text.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) {
        return "";
    }

    const auto end = text.find_last_not_of(" \t\n\r");
    return text.substr(start, end - start + 1);
}

}  // namespace

namespace devops::skills {

std::string WebSearchSkillExecutor::Key() const {
    return kWebSearchSkillExecutorKey;
}

std::string WebSearchSkillExecutor::Description() const {
    return "Search for relevant sources through the Web Search tool.";
}

SkillInvocation WebSearchSkillExecutor::Invoke(const std::string& arguments) const {
    SkillInvocation result;
    const std::string query = Trim(arguments);

    if (query.empty()) {
        result.error = "Usage: skill web_search <query>";
        return result;
    }

    result.success = true;
    result.command = std::string(devops::tools::kWebSearchCommandPrefix) + query;
    return result;
}

}  // namespace devops::skills
