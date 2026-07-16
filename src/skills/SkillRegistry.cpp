#include "skills/SkillRegistry.h"

#include <fstream>
#include <iterator>
#include <memory>
#include <regex>
#include <string>
#include <utility>

#include "runtime/RuntimePaths.h"
#include "skills/BuiltinSkills.h"
#include "skills/WebSearchSkillExecutor.h"

namespace {

std::string ExtractStringField(const std::string& object, const std::string& field) {
    const std::regex pattern("\"" + field + "\"\\s*:\\s*\"([^\"]*)\"");
    std::smatch match;
    if (std::regex_search(object, match, pattern)) {
        return match[1].str();
    }
    return "";
}

bool ExtractBoolField(const std::string& object, const std::string& field, bool default_value) {
    const std::regex pattern("\"" + field + R"("\s*:\s*(true|false))");
    std::smatch match;
    if (std::regex_search(object, match, pattern)) {
        return match[1].str() == "true";
    }
    return default_value;
}

}  // namespace

namespace devops::skills {

SkillRegistry::SkillRegistry() {
    RegisterExecutor(std::make_unique<CommandSkillExecutor>(
        "builtin:file_summary", "Read a local source or document file.", "read "));
    RegisterExecutor(std::make_unique<CommandSkillExecutor>(
        "builtin:shell", "Run a shell command through permission checks.", "shell "));
    RegisterExecutor(std::make_unique<CommandSkillExecutor>(
        "builtin:build_project", "Configure and build the project.",
        "shell cmake -S . -B build && cmake --build build", false));
    RegisterExecutor(std::make_unique<CommandSkillExecutor>(
        "builtin:run_tests", "Run project tests.",
        "shell ctest --test-dir build --output-on-failure", false));
    RegisterExecutor(std::make_unique<CommandSkillExecutor>(
        "builtin:format_code", "Format project source code.", "shell ./scripts/format.sh", false));
    RegisterExecutor(
        std::make_unique<CommandSkillExecutor>("builtin:git_status", "Show the current Git status.",
                                               "shell git status --short --branch", false));
    RegisterExecutor(std::make_unique<WebSearchSkillExecutor>());
    std::vector<std::string> paths;
    const auto packaged_config = runtime::ResolveConfigFile("skills.json");
    if (!packaged_config.empty()) {
        paths.push_back(packaged_config.string());
    }
    paths.insert(paths.end(),
                 {"config/skills.json", "../config/skills.json", "../../config/skills.json"});

    for (const auto& path : paths) {
        if (LoadFromFile(path)) {
            return;
        }
    }

    last_error_ = "Unable to load config/skills.json";
}

SkillRegistry::~SkillRegistry() = default;

bool SkillRegistry::LoadFromFile(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        last_error_ = "Unable to open skill configuration: " + path;
        return false;
    }

    const std::string json((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());

    const std::regex skill_pattern(R"skill(\{[^{}]*"name"\s*:\s*"[^"]+"[^{}]*\})skill");

    std::vector<Skill> loaded_skills;

    for (std::sregex_iterator iterator(json.begin(), json.end(), skill_pattern);
         iterator != std::sregex_iterator(); ++iterator) {
        const std::string object = iterator->str();

        Skill skill;
        skill.name = ExtractStringField(object, "name");
        skill.description = ExtractStringField(object, "description");
        skill.enabled = ExtractBoolField(object, "enabled", true);
        skill.command = ExtractStringField(object, "command");
        skill.usage = ExtractStringField(object, "usage");
        skill.arguments_required = ExtractBoolField(object, "arguments_required", false);

        if (skill.name.empty() || skill.command.empty()) {
            continue;
        }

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

bool SkillRegistry::RegisterExecutor(std::unique_ptr<SkillExecutor> executor) {
    if (executor == nullptr || executor->Key().empty()) {
        last_error_ = "Skill executor key cannot be empty";
        return false;
    }

    const std::string key = executor->Key();
    if (executors_.find(key) != executors_.end()) {
        last_error_ = "Skill executor already registered: " + key;
        return false;
    }

    executors_.emplace(key, std::move(executor));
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

bool SkillRegistry::ValidateArguments(const Skill& skill, const std::string& arguments,
                                      std::string& error) const {
    const bool arguments_empty = arguments.find_first_not_of(" \t\n\r") == std::string::npos;

    if (skill.arguments_required && arguments_empty) {
        if (!skill.usage.empty()) {
            error = "Usage: " + skill.usage;
        } else {
            error = "Skill arguments are required: " + skill.name;
        }
        return false;
    }

    error.clear();
    return true;
}

SkillInvocation SkillRegistry::Invoke(const std::string& name, const std::string& arguments) const {
    SkillInvocation result;

    const Skill* skill = Find(name);

    if (skill == nullptr) {
        result.error = "Unknown skill: " + name;
        result.success = false;
        return result;
    }

    if (!skill->enabled) {
        result.error = "Skill is disabled: " + skill->name;
        result.success = false;
        return result;
    }

    std::string validation_error;
    if (!ValidateArguments(*skill, arguments, validation_error)) {
        result.error = validation_error;
        return result;
    }

    const auto executor = executors_.find(skill->command);
    if (executor == executors_.end()) {
        result.error = "No executor registered for: " + skill->command;
        result.success = false;
        return result;
    }

    result = executor->second->Invoke(arguments);
    if (!result.success && result.error == "Skill arguments are required") {
        result.error += ": " + name;
    }
    return result;
}

const std::string& SkillRegistry::LastError() const {
    return last_error_;
}

}  // namespace devops::skills
