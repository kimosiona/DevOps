#pragma once

#include "skills/BuiltinSkills.h"

namespace devops::skills {

// Stable Skill boundary for the Web Search owner:
// - Key() returns "builtin:web_search".
// - Invoke(arguments) validates a non-empty query.
// - A successful invocation returns the internal command "web search <query>".
// - ToolDispatcher remains responsible for executing the command and recording the result.
inline constexpr char kWebSearchSkillExecutorKey[] = "builtin:web_search";

class WebSearchSkillExecutor final : public SkillExecutor {
   public:
    std::string Key() const override;
    std::string Description() const override;
    SkillInvocation Invoke(const std::string& arguments) const override;
};

}  // namespace devops::skills
