#include "diagnostics/CiRescue.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace devops::diagnostics {
namespace {

std::string CombinedEvidence(const CiDiagnosisRequest& request) {
    std::ostringstream combined;
    for (const auto& evidence : request.evidence) {
        combined << evidence.content << '\n';
    }
    return combined.str();
}

std::string FindUnknownTarget(const std::string& evidence) {
    const std::vector<std::regex> patterns = {
        std::regex(R"(unknown target\s+[`'\"]?([A-Za-z0-9_.:+-]+))", std::regex_constants::icase),
        std::regex(R"(no rule to make target\s+[`'\"]([^`'\"]+)[`'\"])",
                   std::regex_constants::icase),
    };

    std::smatch match;
    for (const auto& pattern : patterns) {
        if (std::regex_search(evidence, match, pattern) && match.size() > 1) {
            return match[1].str();
        }
    }
    return "";
}

std::vector<std::string> ExtractCmakeTargets(const std::string& cmake_content) {
    const std::regex target_pattern(
        R"(add_(?:executable|library|custom_target)\s*\(\s*([A-Za-z0-9_.:+-]+))",
        std::regex_constants::icase);
    std::vector<std::string> targets;
    for (std::sregex_iterator it(cmake_content.begin(), cmake_content.end(), target_pattern), end;
         it != end; ++it) {
        const std::string target = (*it)[1].str();
        if (std::find(targets.begin(), targets.end(), target) == targets.end()) {
            targets.push_back(target);
        }
    }
    return targets;
}

std::size_t EditDistance(const std::string& left, const std::string& right) {
    std::vector<std::size_t> previous(right.size() + 1);
    std::vector<std::size_t> current(right.size() + 1);
    for (std::size_t index = 0; index <= right.size(); ++index) {
        previous[index] = index;
    }

    for (std::size_t left_index = 1; left_index <= left.size(); ++left_index) {
        current[0] = left_index;
        for (std::size_t right_index = 1; right_index <= right.size(); ++right_index) {
            const std::size_t substitution =
                previous[right_index - 1] +
                (left[left_index - 1] == right[right_index - 1] ? 0U : 1U);
            current[right_index] =
                std::min({previous[right_index] + 1, current[right_index - 1] + 1, substitution});
        }
        previous.swap(current);
    }
    return previous.back();
}

std::string ClosestTarget(const std::string& unknown_target,
                          const std::vector<std::string>& targets) {
    std::string closest;
    std::size_t best_distance = std::numeric_limits<std::size_t>::max();
    bool tied = false;
    for (const auto& target : targets) {
        const std::size_t distance = EditDistance(unknown_target, target);
        if (distance < best_distance) {
            closest = target;
            best_distance = distance;
            tied = false;
        } else if (distance == best_distance) {
            tied = true;
        }
    }

    const std::size_t maximum_distance = std::max<std::size_t>(2, unknown_target.size() / 3);
    if (closest.empty() || tied || best_distance == 0 || best_distance > maximum_distance) {
        return "";
    }
    return closest;
}

bool IsCmakeTargetCharacter(char character) {
    const auto value = static_cast<unsigned char>(character);
    return std::isalnum(value) || character == '_' || character == '.' || character == ':' ||
           character == '+' || character == '-';
}

std::size_t CountTargetOccurrences(const std::string& content, const std::string& value) {
    if (value.empty()) {
        return 0;
    }

    std::size_t count = 0;
    std::size_t position = 0;
    while ((position = content.find(value, position)) != std::string::npos) {
        const bool has_left_boundary =
            position == 0 || !IsCmakeTargetCharacter(content[position - 1]);
        const std::size_t end = position + value.size();
        const bool has_right_boundary =
            end == content.size() || !IsCmakeTargetCharacter(content[end]);
        if (has_left_boundary && has_right_boundary) {
            ++count;
        }
        position += value.size();
    }
    return count;
}

std::string BuildLineDiff(const std::string& path, const std::string& content,
                          const std::string& old_text, const std::string& new_text) {
    const std::size_t position = content.find(old_text);
    if (position == std::string::npos) {
        return "";
    }
    const std::size_t line_start = position == 0 ? 0 : content.rfind('\n', position - 1) + 1;
    const std::size_t line_end = content.find('\n', position);
    const std::string old_line = content.substr(
        line_start, line_end == std::string::npos ? std::string::npos : line_end - line_start);
    std::string new_line = old_line;
    new_line.replace(position - line_start, old_text.size(), new_text);

    const std::size_t separator = path.find_last_of("/\\");
    const std::string display_path =
        separator == std::string::npos ? path : path.substr(separator + 1);

    std::ostringstream diff;
    diff << "--- a/" << display_path << "\n";
    diff << "+++ b/" << display_path << "\n";
    diff << "@@ proposed CI repair @@\n";
    diff << "-" << old_line << "\n";
    diff << "+" << new_line << "\n";
    return diff.str();
}

bool HasFinding(const CiDiagnosisReport& report, const std::string& code) {
    return std::any_of(report.findings.begin(), report.findings.end(),
                       [&code](const CiFinding& finding) { return finding.code == code; });
}

bool HasLocallyReproducibleFinding(const CiDiagnosisReport& report) {
    static const std::vector<std::string> local_codes = {
        "cmake_build_target_missing", "missing_dependency", "cmake_configuration_failed",
        "compilation_failed",         "tests_failed",       "platform_toolchain_mismatch",
        "unclassified_failure"};
    return std::any_of(local_codes.begin(), local_codes.end(),
                       [&report](const std::string& code) { return HasFinding(report, code); });
}

}  // namespace

CiRescuePlan CiRescuePlanner::CreatePlan(const CiDiagnosisRequest& request,
                                         const CiDiagnosisReport& report,
                                         const CiRescueWorkspace& workspace) const {
    CiRescuePlan plan;
    const std::string unknown_target = FindUnknownTarget(CombinedEvidence(request));
    if (!unknown_target.empty() && !workspace.gitlab_ci_content.empty() &&
        CountTargetOccurrences(workspace.gitlab_ci_content, unknown_target) == 1) {
        const std::string replacement =
            ClosestTarget(unknown_target, ExtractCmakeTargets(workspace.cmake_content));
        if (!replacement.empty()) {
            plan.repair.available = true;
            plan.repair.path = workspace.gitlab_ci_path;
            plan.repair.old_text = unknown_target;
            plan.repair.new_text = replacement;
            plan.repair.reason = "The failed CI command references unknown CMake target '" +
                                 unknown_target + "'; the closest declared target is '" +
                                 replacement + "'.";
            plan.repair.diff = BuildLineDiff(workspace.gitlab_ci_path, workspace.gitlab_ci_content,
                                             unknown_target, replacement);
        }
    }

    const bool should_verify = !workspace.cmake_content.empty() &&
                               (plan.repair.available || HasLocallyReproducibleFinding(report));
    if (should_verify) {
        const std::string& build_directory = workspace.build_directory;
        const std::string build_title =
            plan.repair.available ? "Build the repaired CI target" : "Build all configured targets";
        const std::string build_command =
            "cmake --build " + build_directory +
            (plan.repair.available ? " --target " + plan.repair.new_text : "");
        plan.steps = {
            {"Configure the project", "cmake -S . -B " + build_directory},
            {build_title, build_command},
            {"Run CTest with failure output",
             "ctest --test-dir " + build_directory + " --output-on-failure"},
        };
    }

    if (plan.repair.available) {
        plan.summary = "Apply one deterministic CI target repair, then verify the project locally.";
    } else if (!plan.steps.empty()) {
        plan.summary = "Reproduce the failed build or test path and verify it locally.";
    } else if (HasFinding(report, "git_remote_ref_missing")) {
        const std::string ref = request.target.branch.empty()
                                    ? "the job source ref"
                                    : "ref '" + request.target.branch + "'";
        plan.summary = "GitLab could not fetch " + ref +
                       ". Restore or push the missing branch or tag, then retry the remote job; "
                       "no local code change or verification is appropriate.";
    } else {
        plan.summary =
            "No safe local execution plan was generated for this infrastructure-only failure.";
    }
    return plan;
}

std::string FormatCiRescuePlan(const CiRescuePlan& plan) {
    std::ostringstream output;
    output << "Rescue plan: " << plan.summary << "\n";
    if (plan.repair.available) {
        output << "Repair: " << plan.repair.reason << "\n";
    }
    output << "Verification steps:\n";
    if (plan.steps.empty()) {
        output << "  None. Follow the diagnosis actions for the remote runner or GitLab service.\n";
    } else {
        for (std::size_t index = 0; index < plan.steps.size(); ++index) {
            output << "  " << index + 1 << ". " << plan.steps[index].title << "\n";
            output << "     $ " << plan.steps[index].command << "\n";
        }
    }
    return output.str();
}

}  // namespace devops::diagnostics
