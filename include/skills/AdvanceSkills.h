#pragma once

#include "skills/BuiltinSkills.h"

namespace devops::skills {
class CodeSearchSkillExecutor final : public SkillExecutor {
   public:
    std::string Key() const override;
    std::string Description() const override;
    SkillInvocation Invoke(const std::string& arguments) const override;
};

class ProjectSummarySkillExecutor final : public SkillExecutor {
   public:
    std::string Key() const override;
    std::string Description() const override;
    SkillInvocation Invoke(const std::string& arguments) const override;
};

class FixCompileErrorSkillExecutor final : public SkillExecutor {
   public:
    std::string Key() const override;
    std::string Description() const override;
    SkillInvocation Invoke(const std::string& arguments) const override;
};

class WebSearchSkillExecutor final : public SkillExecutor {
   public:
    std::string Key() const override;
    std::string Description() const override;
    SkillInvocation Invoke(const std::string& arguments) const override;
};

class McpToolSkillExecutor final : public SkillExecutor {
   public:
    std::string Key() const override;
    std::string Description() const override;
    SkillInvocation Invoke(const std::string& arguments) const override;
};
}  // namespace devops::skills
