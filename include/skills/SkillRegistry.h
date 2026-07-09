#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace devops::skills {

class SkillExecutor;

struct Skill {
    std::string name;
    std::string description;
    std::string command;
    bool enabled = true;
};

struct SkillInvocation {
    bool success = false;
    std::string command;
    std::string error;
};

class SkillRegistry {
   public:
    SkillRegistry();
    ~SkillRegistry();

    bool Register(const Skill& skill);
    bool RegisterExecutor(std::unique_ptr<SkillExecutor> executor);
    bool LoadFromFile(const std::string& path);

    const std::vector<Skill>& List() const;
    const Skill* Find(const std::string& name) const;
    SkillInvocation Invoke(const std::string& name, const std::string& arguments) const;
    const std::string& LastError() const;

   private:
    std::vector<Skill> skills_;
    std::unordered_map<std::string, std::unique_ptr<SkillExecutor>> executors_;
    std::string last_error_;
};

}  // namespace devops::skills
