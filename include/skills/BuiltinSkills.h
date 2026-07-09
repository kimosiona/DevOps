#pragma once

#include <string>

#include "skills/SkillRegistry.h"

namespace devops::skills {

class SkillExecutor {
   public:
    virtual ~SkillExecutor() = default;

    virtual std::string Key() const = 0;
    virtual std::string Description() const = 0;
    virtual SkillInvocation Invoke(const std::string& arguments) const = 0;
};

class CommandSkillExecutor final : public SkillExecutor {
   public:
    CommandSkillExecutor(std::string key, std::string description, std::string command_prefix,
                         bool arguments_required = true);

    std::string Key() const override;
    std::string Description() const override;
    SkillInvocation Invoke(const std::string& arguments) const override;

   private:
    std::string key_;
    std::string description_;
    std::string command_prefix_;
    bool arguments_required_;
};

}  // namespace devops::skills
