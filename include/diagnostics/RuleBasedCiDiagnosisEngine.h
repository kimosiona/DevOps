#pragma once

#include <string>

#include "diagnostics/CiDiagnosis.h"

namespace devops::diagnostics {

// Deterministic, side-effect-free diagnosis for common GitLab/CMake/CTest
// failures. The engine only inspects CiEvidence supplied by the caller.
class RuleBasedCiDiagnosisEngine final : public CiDiagnosisEngine {
   public:
    std::string Name() const override;
    CiDiagnosisReport Diagnose(const CiDiagnosisRequest& request) const override;
};

std::string ToString(CiRunStatus status);
std::string ToString(FindingSeverity severity);
std::string FormatCiDiagnosisReport(const CiDiagnosisReport& report,
                                    const CiDiagnosisRequest& request);

}  // namespace devops::diagnostics
