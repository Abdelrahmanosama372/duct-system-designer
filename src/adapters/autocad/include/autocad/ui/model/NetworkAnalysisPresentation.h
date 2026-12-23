#pragma once
#include "application/network_analyzer.hpp"
#include "autocad/ui/platform/Mfc.h"
#include <algorithm>
#include <array>
#include <vector>

// Transient, per-drawing presentation state; never persisted as network/domain data.
struct NetworkAnalysisPresentation {
    enum class Phase { Hidden, Running, Passed, Failed, Outdated };
    enum class Check { Pending, Checking, Passed, Failed, NotRun };
    static constexpr const wchar_t *Labels[] = {L"Duct segments",
                                                L"Root segment",
                                                L"Network topology",
                                                L"Terminal coverage",
                                                L"Flow or dimensions",
                                                L"Duct elevations",
                                                L"Minimum duct length",
                                                L"Elevation transitions",
                                                L"Terminal neck dimensions",
                                                L"Terminal elevation clearance",
                                                L"Registration readiness",
                                                L"Sizing configuration"};
    static constexpr std::size_t SizingConfigurationIndex =
        static_cast<std::size_t>(dsd::application::NetworkAnalysisCheck::Count);
    static_assert(sizeof(Labels) / sizeof(Labels[0]) == SizingConfigurationIndex + 1);
    Phase phase = Phase::Hidden;
    std::array<Check, SizingConfigurationIndex + 1> checks{};
    CString explanation;
    enum class Severity { Error, Warning };

    struct Issue {
        CString elementId;
        CString message;
        Severity severity = Severity::Error;
    };

    struct ElementIssues {
        CString elementId;
        std::vector<CString> messages;
        Severity severity = Severity::Error;
    };

    // Full presentation snapshot, retained after edits; never used to authorize registration.
    std::vector<Issue> issues;
    static constexpr std::size_t CardLimit = 50;

    std::size_t PassedCount() const {
        return static_cast<std::size_t>(std::count(checks.begin(), checks.end(), Check::Passed));
    }

    std::size_t IssueCount(Severity severity) const {
        return static_cast<std::size_t>(std::count_if(
            issues.begin(), issues.end(), [severity](const auto &issue) { return issue.severity == severity; }));
    }

    std::vector<ElementIssues> Elements() const {
        std::vector<ElementIssues> elements;
        for (const auto &issue : issues) {
            auto found = std::find_if(elements.begin(), elements.end(),
                                      [&](const auto &element) { return element.elementId == issue.elementId; });
            if (found == elements.end())
                elements.push_back({issue.elementId, {issue.message}, issue.severity});
            else {
                found->messages.push_back(issue.message);
                if (issue.severity == Severity::Error)
                    found->severity = Severity::Error;
            }
        }
        std::stable_partition(elements.begin(), elements.end(),
                              [](const auto &element) { return element.severity == Severity::Error; });
        return elements;
    }

    bool Visible() const {
        return phase != Phase::Hidden;
    }

    bool Running() const {
        return phase == Phase::Running;
    }
};
