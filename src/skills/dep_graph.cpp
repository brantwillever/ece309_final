// src/skills/dep_graph.cpp — YOU IMPLEMENT. Spec §6.2.

#include "skills/dep_graph.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

bool DepGraph::add_node(const std::string& name) {
    return requires_.emplace(name, std::vector<std::string>{}).second;
}

bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    auto from_it = requires_.find(from);
    if (from_it == requires_.end()) {
        return false;
    }

    if (std::find(from_it->second.begin(), from_it->second.end(), to) != from_it->second.end()) {
        return false;
    }

    from_it->second.push_back(to);
    required_by_[to].push_back(from);
    return true;
}

bool DepGraph::has_node(const std::string& name) const {
    return requires_.find(name) != requires_.end();
}

std::size_t DepGraph::node_count() const noexcept {
    return requires_.size();
}

const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    const auto it = requires_.find(name);
    if (it != requires_.end()) {
        return it->second;
    }
    static const std::vector<std::string> kNone;
    return kNone;
}

bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    enum class Color { Gray, Black };

    if (!has_node(root)) {
        *error = "unknown: " + root;
        return false;
    }
    out->clear();

    struct Frame {
        std::string name;
        std::size_t next_requirement;
    };

    std::unordered_map<std::string, Color> color;
    std::vector<std::string> path{root};
    std::vector<Frame> stack{{root, 0}};
    color[root] = Color::Gray;

    while (!stack.empty()) {
        Frame& frame = stack.back();
        const auto requirements_it = requires_.find(frame.name);
        const std::vector<std::string>& node_requirements = requirements_it->second;

        if (frame.next_requirement == node_requirements.size()) {
            out->push_back(frame.name);
            color[frame.name] = Color::Black;
            path.pop_back();
            stack.pop_back();
            continue;
        }

        const std::string requirement = node_requirements[frame.next_requirement++];
        if (!has_node(requirement)) {
            *error = "missing: " + requirement + " (required by " + frame.name + ")";
            return false;
        }

        const auto color_it = color.find(requirement);
        if (color_it != color.end() && color_it->second == Color::Gray) {
            const auto cycle_start = std::find(path.begin(), path.end(), requirement);
            std::string cycle = "cycle: ";
            for (auto it = cycle_start; it != path.end(); ++it) {
                if (it != cycle_start) {
                    cycle += " -> ";
                }
                cycle += *it;
            }
            cycle += " -> " + requirement;
            *error = std::move(cycle);
            return false;
        }
        if (color_it == color.end()) {
            color[requirement] = Color::Gray;
            path.push_back(requirement);
            stack.push_back({requirement, 0});
        }
    }
    return true;
}

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    std::vector<std::string> result;
    std::vector<std::string> level{name};
    std::unordered_set<std::string> seen{name};

    while (!level.empty()) {
        std::vector<std::string> next_level;
        for (const std::string& current : level) {
            const auto dependents_it = required_by_.find(current);
            if (dependents_it == required_by_.end()) {
                continue;
            }
            for (const std::string& dependent : dependents_it->second) {
                if (seen.find(dependent) == seen.end()) {
                    next_level.push_back(dependent);
                }
            }
        }

        std::sort(next_level.begin(), next_level.end());
        next_level.erase(std::unique(next_level.begin(), next_level.end()), next_level.end());
        for (const std::string& dependent : next_level) {
            seen.insert(dependent);
            result.push_back(dependent);
        }
        level = std::move(next_level);
    }
    return result;
}
