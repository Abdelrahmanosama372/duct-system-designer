#pragma once
#include "application/duct_network.hpp"
#include <set>

// Transient UI navigation state; metadata and persistence remain in the network.
class TerminalPropertySequence {
public:
    enum class Step { NotReady, Next, Completed, Cancelled };

    bool Start(const dsd::application::DuctNetwork &network) {
        Stop();
        if (network.air_terminal_blocks_infos.empty())
            return false;
        std::set<std::string> ids;
        for (const auto &terminal : network.air_terminal_blocks_infos) {
            if (terminal.id.empty() || !ids.insert(terminal.id).second) {
                Stop();
                return false;
            }
            terminals.push_back({terminal.id, terminal.raw_block.source_id});
        }
        networkId = network.id;
        documentKey = network.document_key;
        return true;
    }

    void Stop() {
        *this = {};
    }

    bool Active() const {
        return index < terminals.size();
    }

    bool ValidFor(const dsd::application::DuctNetwork &network) const {
        if (!Active() || network.id != networkId || network.document_key != documentKey ||
            network.air_terminal_blocks_infos.size() != terminals.size())
            return false;
        for (std::size_t i = 0; i < terminals.size(); ++i)
            if (network.air_terminal_blocks_infos[i].id != terminals[i].id ||
                network.air_terminal_blocks_infos[i].raw_block.source_id != terminals[i].source)
                return false;
        return true;
    }

    bool Matches(const std::string &network, dsd::application::NetworkItemType type,
                 const std::vector<std::string> &items) const {
        return Active() && network == networkId && type == dsd::application::NetworkItemType::AirTerminal &&
               items.size() == 1 && items.front() == CurrentId();
    }

    // Called only after metadata validation and mutation have succeeded. Navigation
    // waits for the host's Apply completion instead of racing its drawing command.
    void Applied(const std::string &network, dsd::application::NetworkItemType type,
                 const std::vector<std::string> &items) {
        if (Matches(network, type, items))
            pending = true;
        else
            Stop();
    }

    Step Advance(const dsd::application::DuctNetwork &network) {
        if (!Active() || !pending)
            return Step::NotReady;
        if (!ValidFor(network)) {
            Stop();
            return Step::Cancelled;
        }
        pending = false;
        if (++index == terminals.size()) {
            Stop();
            return Step::Completed;
        }
        return Step::Next;
    }

    std::string CurrentId() const {
        return Active() ? terminals[index].id : std::string{};
    }

    std::size_t Position() const {
        return Active() ? index + 1 : 0;
    }

    std::size_t Total() const {
        return terminals.size();
    }

private:
    struct Terminal {
        std::string id, source;
    };

    std::string networkId, documentKey;
    std::vector<Terminal> terminals;
    std::size_t index = 0;
    bool pending = false;
};
