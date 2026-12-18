#pragma once
#include "autocad/ui/model/AnalysisDemo.h"
#include <chrono>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace DuctUi::Demo {
enum class DetectionState { Ready, Running, Completed, Failed, Cancelled };
enum class DetectionStage { Preparing, Identifying, Comparing, Collecting };

// A bounded, UI-only sample-data operation. Counts describe records actually
// processed here; its percentage describes comparison work, not estimated time.
class CollisionSimulation {
    using Clock = std::chrono::steady_clock;
    DetectionState m_state = DetectionState::Ready;
    DetectionStage m_stage = DetectionStage::Preparing;
    Clock::time_point m_started{};
    std::chrono::milliseconds m_elapsed{};
    std::vector<Clash> m_input, m_pending, m_results;
    std::set<std::wstring> m_components, m_processed;
    std::size_t m_compared = 0;
    std::optional<std::size_t> m_failAt;
    std::wstring m_error;
    bool m_markers = false;

    void Stop(DetectionState state) {
        m_elapsed = Elapsed();
        m_state = state;
        m_pending.clear();
        m_input.clear();
    }

public:
    DetectionState State() const {
        return m_state;
    }

    DetectionStage Stage() const {
        return m_stage;
    }

    bool Running() const {
        return m_state == DetectionState::Running;
    }

    const std::vector<Clash> &Results() const {
        return m_results;
    }

    const std::wstring &Error() const {
        return m_error;
    }

    std::size_t TotalComponents() const {
        return m_components.size();
    }

    std::size_t ComponentsProcessed() const {
        return m_processed.size();
    }

    std::size_t ClashesFound() const {
        return Running() ? m_pending.size() : m_results.size();
    }

    bool MarkersVisible() const {
        return m_markers;
    }

    void ToggleMarkers() {
        if (!m_results.empty())
            m_markers = !m_markers;
    }

    std::chrono::milliseconds Elapsed() const {
        return Running() ? std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - m_started) : m_elapsed;
    }

    std::optional<int> Percentage() const {
        if (!Running() || m_stage != DetectionStage::Comparing || m_input.empty())
            return {};
        return static_cast<int>(m_compared * 100 / m_input.size());
    }

    void Start(std::optional<std::size_t> failAt = {}) {
        if (Running())
            return;
        m_state = DetectionState::Running;
        m_stage = DetectionStage::Preparing;
        m_started = Clock::now();
        m_elapsed = {};
        m_input.clear();
        m_pending.clear();
        m_components.clear();
        m_processed.clear();
        m_compared = 0;
        m_error.clear();
        m_failAt = failAt;
    }

    void Fail(std::wstring reason) {
        if (Running()) {
            m_error = std::move(reason);
            Stop(DetectionState::Failed);
        }
    }

    void Cancel() {
        if (Running())
            Stop(DetectionState::Cancelled);
    }

    void Advance() {
        if (!Running())
            return;
        switch (m_stage) {
        case DetectionStage::Preparing:
            m_input.assign(Clashes.begin(), Clashes.end());
            m_stage = DetectionStage::Identifying;
            break;
        case DetectionStage::Identifying:
            for (const auto &clash : m_input) {
                m_components.insert(clash.first.id);
                m_components.insert(clash.second.id);
            }
            m_stage = DetectionStage::Comparing;
            break;
        case DetectionStage::Comparing:
            if (m_failAt && m_compared == *m_failAt) {
                Fail(L"Simulation source could not read sample geometry for " + std::wstring(m_input[m_compared].id) +
                     L".");
                break;
            }
            if (m_compared < m_input.size()) {
                const auto &clash = m_input[m_compared++];
                m_processed.insert(clash.first.id);
                m_processed.insert(clash.second.id);
                m_pending.push_back(clash);
            }
            if (m_compared == m_input.size())
                m_stage = DetectionStage::Collecting;
            break;
        case DetectionStage::Collecting:
            m_results = std::move(m_pending);
            m_markers = !m_results.empty();
            Stop(DetectionState::Completed);
            break;
        }
    }
};
} // namespace DuctUi::Demo
