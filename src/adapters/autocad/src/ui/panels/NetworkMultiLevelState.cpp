#include "application/network_input_resolver.hpp"
#include "application/riser_flow_summary.hpp"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/NetworkActions.h"
#include "autocad/ui/model/NetworkSession.h"
#include "autocad/ui/panels/NetworkMultiLevelUi.h"
#include <algorithm>
#include <set>

namespace {
std::wstring wide(const std::string &text) {
    return {text.begin(), text.end()};
}

std::string id(const std::wstring &text) {
    return {text.begin(), text.end()};
}
} // namespace

void NetworkMultiLevelUi::Request(const Action &action) {
    using Kind = NetworkActions::MultiLevelRequest::Kind;
    NetworkActions::MultiLevelRequest request{Kind::AddRiser};
    if (action.kind == Action::PickTerminal || action.kind == Action::PickDamper) {
        request.kind = action.kind == Action::PickTerminal ? Kind::PickTerminal : Kind::PickDamper;
        request.level_id = m_data.levels.at(action.item).id;
    } else {
        const auto &riser = m_data.risers.at(action.item);
        request.riser_id = id(riser.name);
        switch (action.kind) {
        case Action::RemoveRiser:
            request.kind = Kind::RemoveRiser;
            break;
        case Action::AddConnection:
            request.kind = Kind::AddConnection;
            break;
        case Action::RemoveConnection:
            request.kind = Kind::RemoveConnection;
            break;
        case Action::EditConnection:
            request.kind = Kind::ReplaceConnection;
            break;
        default:
            return;
        }
        if (action.kind == Action::RemoveConnection || action.kind == Action::EditConnection)
            request.connection_id = id(riser.connections.at(action.connection).id);
    }
    NetworkActions::RequestMultiLevel(request, m_parent->GetSafeHwnd());
}

void NetworkMultiLevelUi::Synchronize() {
    const auto &session = NetworkSession::Current();
    const auto *network = session.network.get();
    const bool multi = network && network->multi_level.has_value();
    DuctUi::MultiLevelPresentation data;
    const auto &project = DuctUi::Application().project_information();
    if (multi && project) {
        data.available_level_count = project->building_levels.size();
        std::set<std::string> connected_levels;
        for (const auto &riser : network->multi_level->risers)
            for (const auto &connection : riser.connections)
                connected_levels.insert(connection.level_id);
        for (const auto &level : project->building_levels) {
            if (!connected_levels.contains(level.id))
                continue;
            DuctUi::MultiLevelPresentation::Level view;
            view.id = level.id;
            view.name = level.name;
            const auto previous = std::find_if(m_data.levels.begin(), m_data.levels.end(),
                                               [&](const auto &l) { return l.id == view.id; });
            if (previous != m_data.levels.end())
                view.expanded = previous->expanded;
            for (const auto &group : network->multi_level->levels) {
                if (group.level_id != level.id)
                    continue;
                const auto belongs = [&](const auto &b) {
                    return std::find(group.item_ids.begin(), group.item_ids.end(), b.id) != group.item_ids.end();
                };
                view.terminals = static_cast<int>(std::count_if(network->air_terminal_blocks_infos.begin(),
                                                                network->air_terminal_blocks_infos.end(), belongs));
                view.dampers = static_cast<int>(
                    std::count_if(network->damper_blocks_infos.begin(), network->damper_blocks_infos.end(), belongs));
                view.terminal_selected = !group.air_terminal_block_names.empty();
                view.damper_selected = group.damper_block_name.has_value();
            }
            data.levels.push_back(view);
        }
        const auto flows = dsd::application::riser_connection_flows(*network);
        for (const auto &riser : network->multi_level->risers) {
            DuctUi::MultiLevelPresentation::Riser view;
            view.name = wide(riser.id);
            const auto previous = std::find_if(m_data.risers.begin(), m_data.risers.end(),
                                               [&](const auto &r) { return r.name == view.name; });
            if (previous != m_data.risers.end())
                view.expanded = previous->expanded;
            for (const auto &connection : riser.connections) {
                const auto level = std::find_if(data.levels.begin(), data.levels.end(),
                                                [&](const auto &l) { return l.id == connection.level_id; });
                auto label = level == data.levels.end() ? wide(connection.level_id) : level->name;
                const auto flow = flows.at(connection.id);
                label += L" · " + wide(dsd::application::network_flow_text(flow)) + (flow ? L" CFM" : L"");
                view.connections.push_back({wide(connection.id), std::move(label)});
            }
            data.risers.push_back(std::move(view));
        }
    }
    if (multi != m_multi || data != m_data) {
        if (multi != m_multi)
            m_view = multi ? View::Risers : View::Main;
        m_multi = multi;
        m_data = std::move(data);
        if (m_view != View::Main)
            BuildDetails();
        else
            ClearDetails();
        UpdateSummaries();
        UpdateVisibility();
    }
    const bool can_edit = !session.busy && network && network->root && !session.analysisUi.Running();
    for (const auto &[control, action] : m_actions)
        if (action.kind != Action::ToggleRiser && action.kind != Action::ToggleLevel)
            m_parent->GetDlgItem(control)->EnableWindow(
                can_edit && (action.kind != Action::AddConnection ||
                             m_data.risers[action.item].connections.size() < m_data.available_level_count));
    if (m_view == View::Risers && m_addRiser)
        m_addRiser->EnableWindow(can_edit);
}
