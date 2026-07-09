#include "skills/BuiltinSkills.h"

#include <utility>

namespace devops::skills {

CommandSkillExecutor::CommandSkillExecutor(std::string key, std::string description,
                                           std::string command_prefix, bool arguments_required)
    : key_(std::move(key)),
      description_(std::move(description)),
      command_prefix_(std::move(command_prefix)),
      arguments_required_(arguments_required) {}

std::string CommandSkillExecutor::Key() const {
    return key_;
}

std::string CommandSkillExecutor::Description() const {
    return description_;
}

SkillInvocation CommandSkillExecutor::Invoke(const std::string& arguments) const {
    SkillInvocation result;
    if (arguments_required_ && arguments.empty()) {
        result.error = "Skill arguments are required";
        return result;
    }

    result.success = true;
    result.command = command_prefix_ + arguments;
    return result;
}

}  // namespace devops::skills
