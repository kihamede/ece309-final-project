// src/skills/dep_graph.cpp — Spec §6.2.
//
// The graph is stored as adjacency lists:
//   requires_[x]    = the skills x requires (edges x -> y), in the order added
//   required_by_[y] = the skills that require y (the same edges, reversed)

#include "skills/dep_graph.h"

#include <algorithm>
#include <unordered_set>

bool DepGraph::add_node(const std::string& name) {
    if (requires_.find(name) != requires_.end()) return false;   // already there
    requires_[name] = std::vector<std::string>();                // new node, no edges yet
    return true;
}

bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    auto it = requires_.find(from);
    if (it == requires_.end()) return false;                     // "from" must be a node

    std::vector<std::string>& list = it->second;
    if (std::find(list.begin(), list.end(), to) != list.end()) return false;   // duplicate edge

    list.push_back(to);
    required_by_[to].push_back(from);                            // the reversed edge, for BFS
    return true;
}

bool DepGraph::has_node(const std::string& name) const {
    return requires_.find(name) != requires_.end();
}

std::size_t DepGraph::node_count() const noexcept {
    return requires_.size();
}

const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    static const std::vector<std::string> kNone;     // lives as long as the program
    auto it = requires_.find(name);
    if (it == requires_.end()) return kNone;
    return it->second;
}

// ---------------------------------------------------------------------------
// DFS with three colors
//   0 = white: not visited yet
//   1 = gray:  on the current DFS path (we are still working on it)
//   2 = black: finished
// ---------------------------------------------------------------------------

bool DepGraph::dfs(const std::string& node, std::unordered_map<std::string, int>& color,
                   std::vector<std::string>& path, std::vector<std::string>* out,
                   std::string* error) const {
    color[node] = 1;               // gray
    path.push_back(node);

    for (const std::string& req : requirements(node)) {
        // 1. the requirement is not a node at all
        if (!has_node(req)) {
            *error = "missing: " + req + " (required by " + node + ")";
            return false;
        }

        int c = color[req];        // a node we have not seen yet is 0 (white)

        // 2. gray: it is on the current path, so we found a cycle
        if (c == 1) {
            std::size_t start = 0;
            while (path[start] != req) ++start;          // where the cycle begins on the path
            std::string msg = "cycle: ";
            for (std::size_t i = start; i < path.size(); ++i) {
                msg += path[i];
                msg += " -> ";
            }
            msg += req;                                  // close the cycle
            *error = msg;
            return false;
        }

        // 3. white: go visit it
        if (c == 0) {
            if (!dfs(req, color, path, out, error)) return false;
        }

        // 4. black: already finished, nothing to do (NOT a cycle)
    }

    // all requirements are done, so this node is finished
    path.pop_back();
    color[node] = 2;               // black
    out->push_back(node);          // post-order: after everything it requires
    return true;
}

bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    if (!has_node(root)) {
        *error = "unknown: " + root;
        return false;
    }

    std::unordered_map<std::string, int> color;   // missing key = white
    std::vector<std::string> path;                // the gray nodes, in order
    std::vector<std::string> result;

    if (!dfs(root, color, path, &result, error)) return false;

    *out = result;
    return true;
}

// ---------------------------------------------------------------------------
// BFS over the reversed edges: who depends on `name`?
// ---------------------------------------------------------------------------

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    std::vector<std::string> result;

    std::unordered_set<std::string> seen;
    seen.insert(name);                    // so a cycle can never put `name` in the answer

    std::vector<std::string> level;       // the nodes at the current distance
    level.push_back(name);

    while (!level.empty()) {
        std::vector<std::string> next_level;

        for (const std::string& node : level) {
            auto it = required_by_.find(node);
            if (it == required_by_.end()) continue;      // nobody requires this node

            for (const std::string& parent : it->second) {
                if (seen.count(parent) == 0) {
                    seen.insert(parent);
                    next_level.push_back(parent);
                }
            }
        }

        // alphabetical inside one distance, but levels stay nearest first
        std::sort(next_level.begin(), next_level.end());
        for (const std::string& s : next_level) result.push_back(s);

        level = next_level;
    }
    return result;
}
