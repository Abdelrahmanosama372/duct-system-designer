#include "pressureloss/pressure_loss_tree.hpp"
#include "ductsystem/models/rectangular/rectangular_endcap.hpp"
#include "ductsystem/models/rectangular/rectangular_shoe_takeoff.hpp"
#include <algorithm>
#include <functional>
#include <set>
namespace dsd::pressureloss {
PressureLossTree
PressureLossTree::build(std::shared_ptr<const ductsystem::DuctSystem> system,
                        const std::map<int, std::vector<ComponentPressureLoss>> &losses,
                        const std::map<int, std::string> &endpoints) {
    if (!system || endpoints.empty())
        throw std::invalid_argument("Pressure-loss tree requires a model and terminal endpoints");
    PressureLossTree tree;
    tree.system_ = std::move(system);
    std::set<int> visited_endpoints;
    std::set<std::string> terminal_ids;
    for (const auto &[id, name] : endpoints) {
        (void)id;
        if (name.empty() || !terminal_ids.insert(name).second)
            throw std::invalid_argument("Terminal endpoint IDs must be unique and nonempty");
    }
    const auto append = [&](const ComponentPressureLoss &loss) {
        if (!std::isfinite(loss.pressure_loss_pa))
            throw std::invalid_argument("Nonfinite tree pressure loss");
        tree.nodes_.push_back({loss, {}, {}});
        return tree.nodes_.size() - 1;
    };
    std::function<std::size_t(const ductsystem::SheetMetalNode &)> visit =
        [&](const auto &source) -> std::size_t {
        const auto id = source.component().id;
        const auto &values = losses.at(id);
        if (values.empty())
            throw std::invalid_argument("Component pressure-loss result is missing");
        const bool shoe = dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(
                              &source.component()) != nullptr;
        if (values.front().component_id != id ||
            values.front().flow_path != (shoe ? FlowPath::Branch : FlowPath::Component))
            throw std::invalid_argument(
                "Pressure-loss result does not match its component or path");
        if (values.size() > (shoe ? 2u : 1u) ||
            (values.size() == 2 &&
             (values[1].component_id != id || values[1].flow_path != FlowPath::Straight)))
            throw std::invalid_argument("Invalid component pressure-loss paths");
        const auto index = append(values.front());
        if (const auto terminal = endpoints.find(id); terminal != endpoints.end()) {
            if (std::any_of(source.children().begin(),source.children().end(),[](const auto& child) {
                return !dynamic_cast<const ductsystem::RectangularEndcap*>(&child->component());
            }))
                throw std::invalid_argument("Route endpoint must have no downstream components other than end caps");
            tree.nodes_[index].terminal_id = terminal->second;
            visited_endpoints.insert(id);
        }
        // Main-path penalties are route nodes, not branch penalties charged to every child.
        std::vector<ComponentPressureLoss> main_losses;
        for (const auto &child : source.children())
            if (dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(&child->component()))
                for (const auto &loss : losses.at(child->component().id))
                    if (loss.flow_path == FlowPath::Straight)
                        main_losses.push_back(loss);
        for (const auto &child : source.children()) {
            if (dynamic_cast<const ductsystem::RectangularEndcap *>(&child->component()))
                continue;
            auto tail = index;
            if (!dynamic_cast<const ductsystem::RectangularShoeTakeoff *>(&child->component()))
                for (const auto &loss : main_losses) {
                    const auto next = append(loss);
                    tree.nodes_[tail].children.push_back(next);
                    tail = next;
                }
            const auto next = visit(*child);
            tree.nodes_[tail].children.push_back(next);
        }
        return index;
    };
    if (dynamic_cast<const ductsystem::RectangularEndcap *>(
            &tree.system_->dftree().root().component()))
        throw std::invalid_argument("Pressure-loss root cannot be an end cap");
    (void)visit(tree.system_->dftree().root());
    if (visited_endpoints.size() != endpoints.size())
        throw std::invalid_argument("Terminal neck endpoint was not found in pressure-loss tree");
    return tree;
}
const ductsystem::SheetMetalComponent &PressureLossTree::component(int id) const {
    for (const auto *node : system_->preorder_traversal())
        if (node->component().id == id)
            return node->component();
    throw std::invalid_argument("Pressure-loss component ID not found");
}
std::vector<PressureLossRoute> PressureLossTree::terminal_routes() const {
    std::vector<PressureLossRoute> result;
    if (nodes_.empty())
        return result;
    PressureLossRoute path;
    std::function<void(std::size_t)> visit = [&](std::size_t index) {
        const auto &node = nodes_.at(index);
        path.node_indices.push_back(index);
        path.component_ids.push_back(node.loss.component_id);
        const double previous = path.pressure_loss_pa;
        path.pressure_loss_pa += node.loss.pressure_loss_pa;
        if (!std::isfinite(path.pressure_loss_pa))
            throw std::invalid_argument("Route pressure loss exceeds numeric range");
        if (node.terminal_id) {
            path.terminal_id = *node.terminal_id;
            result.push_back(path);
        }
        for (auto child : node.children)
            visit(child);
        path.pressure_loss_pa = previous;
        path.node_indices.pop_back();
        path.component_ids.pop_back();
    };
    visit(0);
    return result;
}
PressureLossRoute PressureLossTree::maximum_pressure_route() const {
    auto routes = terminal_routes();
    if (routes.empty())
        throw std::invalid_argument("No terminal routes in pressure-loss tree");
    return *std::max_element(routes.begin(), routes.end(), [](const auto &a, const auto &b) {
        return a.pressure_loss_pa < b.pressure_loss_pa;
    });
}
} // namespace dsd::pressureloss
