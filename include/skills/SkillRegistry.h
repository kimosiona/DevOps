#pragma once

#include <string>
#include <vector>

namespace devops::skills {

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

    bool Register(const Skill& skill);
    bool LoadFromFile(const std::string& path);

    const std::vector<Skill>& List() const;
    const Skill* Find(const std::string& name) const;
    SkillInvocation Invoke(const std::string& name, const std::string& arguments) const;
    const std::string& LastError() const;

   private:
    std::vector<Skill> skills_;
    std::string last_error_;
};

}  // namespace devops::skills
