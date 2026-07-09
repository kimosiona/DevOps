#include "skills/SkillRegistry.h"

#include <fstream>
#include <iterator>
#include <regex>
#include <utility>

namespace devops::skills {

SkillRegistry::SkillRegistry() {
    const std::vector<std::string> paths = {
        "config/skills.json",
        "../config/skills.json",
        "../../config/skills.json",
    };

    for (const auto& path : paths) {
        if (LoadFromFile(path)) {
            return;
        }
    }

    last_error_ = "Unable to load config/skills.json";
}

bool SkillRegistry::LoadFromFile(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        last_error_ = "Unable to open skill configuration: " + path;
        return false;
    }

    const std::string json((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());

    const std::regex skill_pattern(
        R"skill(\{\s*"name"\s*:\s*"([^"]+)"\s*,\s*"description"\s*:\s*"([^"]*)"\s*,\s*"enabled"\s*:\s*(true|false)\s*,\s*"command"\s*:\s*"([^"]+)"\s*\})skill");

    std::vector<Skill> loaded_skills;

    for (std::sregex_iterator iterator(json.begin(), json.end(), skill_pattern);
         iterator != std::sregex_iterator(); ++iterator) {
        const std::smatch& match = *iterator;

        Skill skill;
        skill.name = match[1].str();
        skill.description = match[2].str();
        skill.enabled = match[3].str() == "true";
        skill.command = match[4].str();
        loaded_skills.push_back(skill);
    }

    if (loaded_skills.empty()) {
        last_error_ = "No valid skills found in: " + path;
        return false;
    }

    skills_ = std::move(loaded_skills);

    last_error_.clear();
    return true;
}

bool SkillRegistry::Register(const Skill& skill) {
    if (skill.name.empty() || skill.command.empty()) {
        last_error_ = "Skill name and command cannot be empty";
        return false;
    }

    if (Find(skill.name) != nullptr) {
        last_error_ = "Skill already registered: " + skill.name;
        return false;
    }

    skills_.push_back(skill);
    last_error_.clear();
    return true;
}

const std::vector<Skill>& SkillRegistry::List() const {
    return skills_;
}

const Skill* SkillRegistry::Find(const std::string& name) const {
    for (const auto& skill : skills_) {
        if (skill.name == name) {
            return &skill;
        }
    }
    return nullptr;
}

SkillInvocation SkillRegistry::Invoke(const std::string& name, const std::string& arguments) const {
    SkillInvocation result;

    const Skill* skill = Find(name);

    if (skill == nullptr) {
        result.error = "Unknown skill: " + name;
        return result;
    }

    if (!skill->enabled) {
        result.error = "Skill is disabled: " + skill->name;
        return result;
    }

    if (arguments.empty()) {
        result.error = "Skill arguments are required: " + name;
        return result;
    }

    if (skill->command == "builtin:file_summary") {
        result.command = "read " + arguments;
    } else if (skill->command == "builtin:shell") {
        result.command = "shell " + arguments;
    } else {
        result.error = "Unsupported skill command: " + skill->command;
        return result;
    }

    result.success = true;
    return result;
}

const std::string& SkillRegistry::LastError() const {
    return last_error_;
}

}  // namespace devops::skills
