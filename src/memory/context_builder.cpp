// src/memory/context_builder.cpp — Spec §4.4.

#include "memory/context_builder.h"
#include "util/min_heap.h"

#include <utility>

ContextPlan select_context(const std::vector<ContextItem>& items,
                           std::size_t budget, std::size_t keep_recent) {
    ContextPlan plan;
    std::size_t n = items.size();

    // total tokens of everything
    std::size_t total = 0;
    for (const ContextItem& it : items) total += it.tokens;

    // index where the "recent" items start. Careful: n - keep_recent would
    // wrap around (unsigned) if keep_recent > n, so check that first.
    std::size_t first_recent = 0;
    if (keep_recent < n) first_recent = n - keep_recent;

    std::vector<bool> keep(n, true);

    // only bother dropping things if we are over budget
    if (total > budget) {
        // put every unprotected item into a min-heap of (rank, index).
        // pair compares .first and then .second, so the top is the lowest
        // rank and, among equal ranks, the oldest item.
        MinHeap<std::pair<int, std::size_t>> heap;
        for (std::size_t i = 0; i < n; ++i) {
            bool is_protected = (items[i].role == Role::System) ||
                                items[i].pinned ||
                                (i >= first_recent);
            if (!is_protected) heap.push(std::make_pair(drop_rank(items[i].role), i));
        }

        // drop items one at a time until we fit or run out of candidates
        while (total > budget && !heap.empty()) {
            std::pair<int, std::size_t> next = heap.pop();
            keep[next.second] = false;
            total -= items[next.second].tokens;
        }
    }

    // collect the indices that are still kept (ascending)
    for (std::size_t i = 0; i < n; ++i) {
        if (keep[i]) plan.keep.push_back(i);
    }
    plan.total_tokens = total;                 // total of the kept items
    plan.over_budget = (total > budget);
    return plan;
}
