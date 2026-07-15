#pragma once

#include <string>
#include <vector>

#include "diagnostics/CiDiagnosis.h"

namespace devops::diagnostics {

struct CiRescueWorkspace {
    std::string gitlab_ci_path = ".gitlab-ci.yml";
    std::string gitlab_ci_content;
    std::string cmake_content;
    std::string build_directory = "build-ci-rescue";
};

struct CiRescueStep {
    std::string title;
    std::string command;
};

struct CiRepairProposal {
    bool available = false;
    std::string path;
    std::string old_text;
    std::string new_text;
    std::string reason;
    std::string diff;
};

struct CiRescuePlan {
    std::string summary;
    std::vector<CiRescueStep> steps;
    CiRepairProposal repair;
};

// Creates a deterministic, side-effect-free rescue plan from diagnosis evidence
// and workspace text supplied by the controller.
class CiRescuePlanner {
   public:
    CiRescuePlan CreatePlan(const CiDiagnosisRequest& request, const CiDiagnosisReport& report,
                            const CiRescueWorkspace& workspace) const;
};

std::string FormatCiRescuePlan(const CiRescuePlan& plan);

}  // namespace devops::diagnostics
