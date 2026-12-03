// tests/final/test_final.cpp — YOUR TEST SUITE (spec §8).
//
// You need at least 20 tests. The 8 examples below are given and count:
//   Memory  (4): heap, lru, bst, ctx
//   Policy  (2): pol x2
//   Skills  (2): graph, index
// Write at least 12 more of your own, covering the list in spec §8.
// Name tests <area>_<what> with the areas heap, lru, bst, ctx, pol, graph,
// index, so the summary groups them.
//
//   ./build/test_final              run everything
//   ./build/test_final lru_         only tests whose names start with lru_
//   ./build/test_final =lru_evicts_least_recently_used    one test, exactly
//   ./build/test_final --list       list test names
//
// If a sanitizer error (ASan/UBSan) aborts the run, the tests after it do
// not run: rerun the failing test alone with =its_name and read the FIRST
// stack frame that is in your own file.
//
// CHECK_EQ(a, b) prints both values when it fails (vectors too), so prefer
// it over CHECK(a == b).
//
// Helpers you can use (tests/test_helpers.h): TempDir, write_text,
// write_skill, FixedPolicy, ScriptedConfirmer, LinesInput, StringOutput,
// parse_ok, args1. ManualClock is in policy/policy.h.

#include "../mini_test.h"
#include "../test_helpers.h"

#include "memory/context_builder.h"
#include "memory/memory_index.h"
#include "memory/memory_store.h"
#include "policy/policies.h"
#include "policy/policy_chain.h"
#include "skills/dep_graph.h"
#include "skills/skill_catalog.h"
#include "skills/skill_index.h"
#include "util/lru_cache.h"
#include "util/min_heap.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

// =========================================================================
// Memory — 4 examples
// =========================================================================

// Example 1 (heap): items come back smallest first, duplicates included.
TEST(heap_pops_in_order) {
    MinHeap<int> h;
    for (int x : {5, 1, 4, 1, 3}) h.push(x);
    CHECK_EQ(h.size(), std::size_t{5});
    CHECK_EQ(h.top(), 1);
    std::vector<int> got;
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, (std::vector<int>{1, 1, 3, 4, 5}));
}

// Example 2 (lru): the least recently USED entry is evicted, and get()
// counts as a use.
TEST(lru_evicts_least_recently_used) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    REQUIRE(c.get("a") != nullptr);   // "a" is now the most recent
    c.put("c", 3);                    // full: "b" must go
    CHECK(c.contains("a"));
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// Example 3 (bst): removing a node with two children keeps the tree sorted,
// keeps every other record, and lowers size() by exactly one.
TEST(bst_remove_two_children) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    REQUIRE(t.remove(70));
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 50, 60, 80}));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("m80"));
    CHECK_EQ(t.size(), std::size_t{4});
}

// Example 4 (ctx): the worked example in spec §4.4.
TEST(ctx_spec_example) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     // 0  protected
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},       // 3  dropped 1st
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  dropped 2nd
        {Role::User, 10, false},       // 6  recent: protected
        {Role::Assistant, 10, false}}; // 7  recent: protected
    ContextPlan p = select_context(items, 50, 2);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4, 6, 7}));
    CHECK_EQ(p.total_tokens, std::size_t{50});
    CHECK(!p.over_budget);
}

// =========================================================================
// Policy — 2 examples
// =========================================================================

// Example 5 (pol): the sliding window. A request exactly `window` seconds
// after an allowed one no longer counts it.
TEST(pol_rate_limit_window_boundary) {
    ManualClock clock(100);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 100
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 101
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 102: two in the window
    clock.advance(8);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 110: 100 has left (110 - 100 = 10)
    CHECK(p.tracked() <= 2u);
}

// Example 6 (pol): first Deny wins and later policies are not asked; with no
// Deny, the FIRST Ask is returned unchanged.
TEST(pol_chain_first_deny_stops_first_ask_wins) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain.add(std::move(deny)));
    REQUIRE(chain.add(std::move(after)));
    d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny
}

// =========================================================================
// Skills — 2 examples
// =========================================================================

// Example 7 (graph): post-order load order, and a cycle message that lists
// only the nodes still on the DFS path (b is already finished).
TEST(graph_order_and_cycle_message) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("a", "b");   // a requires b
    g.add_edge("a", "c");
    g.add_edge("b", "d");
    g.add_edge("c", "d");   // diamond: d is reached twice, but it is not a cycle
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"}));

    g.add_edge("c", "a");   // now a -> c -> a is a cycle
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> c -> a"));
}

// Example 8 (index): rank by number of distinct query words; ties go to the
// smaller doc id.
TEST(index_ranking_and_ties) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("csv table numbers", 10), (std::vector<std::size_t>{1, 0, 2}));
    CHECK_EQ(ix.search("format table", 1), (std::vector<std::size_t>{2}));
    REQUIRE(ix.postings("numbers") != nullptr);
    CHECK_EQ(*ix.postings("numbers"), (std::vector<std::size_t>{0, 1}));
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================

// small helper: milliseconds between two time points
static double ms_between(std::chrono::steady_clock::time_point a, std::chrono::steady_clock::time_point b) {
    return std::chrono::duration<double, std::milli>(b - a).count();
}

// =========================================================================
// HEAP
// =========================================================================

// popping or looking at an empty heap must throw
TEST(heap_empty_throws) {
    MinHeap<int> h;
    bool threw_top = false, threw_pop = false;
    try { h.top(); } catch (const std::out_of_range&) { threw_top = true; }
    try { h.pop(); } catch (const std::out_of_range&) { threw_pop = true; }
    CHECK(threw_top);
    CHECK(threw_pop);
}

// a max-heap (std::greater) and a heap with a lambda comparator
TEST(heap_custom_comparators) {
    MinHeap<int, std::greater<int>> maxheap;
    for (int x : {3, 9, 1, 9, 4}) maxheap.push(x);
    CHECK_EQ(maxheap.pop(), 9);
    CHECK_EQ(maxheap.pop(), 9);
    CHECK_EQ(maxheap.pop(), 4);

    // order strings by length
    auto by_len = [](const std::string& a, const std::string& b) { return a.size() < b.size(); };
    MinHeap<std::string, decltype(by_len)> h(by_len);
    h.push("ccc"); h.push("a"); h.push("bb");
    CHECK_EQ(h.pop(), std::string("a"));
    CHECK_EQ(h.pop(), std::string("bb"));
}

// k = 0, k bigger than n, empty input, and the example from the spec
TEST(heap_top_k_edge_cases) {
    std::vector<int> v{5, 1, 9, 3, 7};
    CHECK(top_k(v, 0).empty());
    CHECK(top_k(std::vector<int>{}, 3).empty());
    CHECK_EQ(top_k(v, 2), (std::vector<int>{9, 7}));
    CHECK_EQ(top_k(v, 5), (std::vector<int>{9, 7, 5, 3, 1}));
    CHECK_EQ(top_k(v, 100), (std::vector<int>{9, 7, 5, 3, 1}));
    CHECK_EQ(top_k(v, 1), (std::vector<int>{9}));
}

// compare top_k against a full sort on random data, many different k
TEST(heap_top_k_matches_full_sort) {
    std::mt19937 rng(12345);
    std::vector<int> v;
    for (int i = 0; i < 2000; ++i) v.push_back(static_cast<int>(rng() % 500));   // lots of duplicates
    std::vector<int> sorted = v;
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    for (std::size_t k : {1u, 2u, 10u, 100u, 1999u, 2000u}) {
        std::vector<int> want(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(k));
        CHECK_EQ(top_k(v, k), want);
    }
}

// timing: top_k with k = 10 vs std::sort on 100,000 random numbers (printed for the design log)
TEST(heap_timing_top_k_vs_sort) {
    std::mt19937 rng(2026);
    std::vector<int> v(100000);
    for (int& x : v) x = static_cast<int>(rng());

    auto t0 = std::chrono::steady_clock::now();
    std::vector<int> top = top_k(v, 10);
    auto t1 = std::chrono::steady_clock::now();
    std::vector<int> copy = v;
    std::sort(copy.begin(), copy.end(), std::greater<int>());
    auto t2 = std::chrono::steady_clock::now();

    std::printf("    [timing] n=100000: top_k(k=10) = %.3f ms, std::sort = %.3f ms\n",
                ms_between(t0, t1), ms_between(t1, t2));
    CHECK_EQ(top.size(), std::size_t{10});
    CHECK_EQ(top[0], copy[0]);
    CHECK_EQ(top[9], copy[9]);
}

// =========================================================================
// LRU CACHE
// =========================================================================

// put on an existing key changes the value and refreshes recency, with no eviction
TEST(lru_put_existing_updates_without_evicting) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    c.put("a", 10);                                   // update, "a" becomes newest
    CHECK_EQ(c.size(), std::size_t{2});
    CHECK_EQ(c.stats().evictions, std::size_t{0});
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"a", "b"}));
    REQUIRE(c.get("a") != nullptr);
    CHECK_EQ(*c.get("a"), 10);
}

// capacity 0 stores nothing, capacity 1 keeps only the newest
TEST(lru_capacity_zero_and_one) {
    LruCache<int, int> zero(0);
    zero.put(1, 1);
    CHECK_EQ(zero.size(), std::size_t{0});
    CHECK(zero.get(1) == nullptr);

    LruCache<int, int> one(1);
    one.put(1, 100);
    one.put(2, 200);                                  // evicts 1
    CHECK(!one.contains(1));
    CHECK(one.contains(2));
    CHECK_EQ(one.stats().evictions, std::size_t{1});
    CHECK_EQ(one.keys_mru_to_lru(), (std::vector<int>{2}));
}

// erase the head, a middle node and the tail, checking the order each time
TEST(lru_erase_head_middle_tail) {
    LruCache<int, int> c(5);
    for (int i = 1; i <= 5; ++i) c.put(i, i * 10);    // list: 5 4 3 2 1
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{5, 4, 3, 2, 1}));

    CHECK(c.erase(5));                                // head
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{4, 3, 2, 1}));
    CHECK(c.erase(2));                                // middle
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{4, 3, 1}));
    CHECK(c.erase(1));                                // tail
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{4, 3}));
    CHECK(!c.erase(99));                              // not present
    CHECK(c.erase(3));
    CHECK(c.erase(4));                                // the only node left
    CHECK_EQ(c.size(), std::size_t{0});
    CHECK(c.keys_mru_to_lru().empty());

    c.put(7, 70);                                     // still works after emptying it
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{7}));
    CHECK_EQ(c.stats().evictions, std::size_t{0});    // erase is not an eviction
}

// hit / miss / eviction counts, contains() does not count, clear keeps stats
TEST(lru_stats_counts) {
    LruCache<int, int> c(2);
    CHECK(c.get(1) == nullptr);                       // miss
    c.put(1, 1);
    c.put(2, 2);
    CHECK(c.get(1) != nullptr);                       // hit
    CHECK(c.contains(2));                             // no stats change
    c.put(3, 3);                                      // evicts 2
    CHECK(c.get(2) == nullptr);                       // miss
    CHECK_EQ(c.stats().hits, std::size_t{1});
    CHECK_EQ(c.stats().misses, std::size_t{2});
    CHECK_EQ(c.stats().evictions, std::size_t{1});
    c.clear();
    CHECK_EQ(c.size(), std::size_t{0});
    CHECK_EQ(c.stats().hits, std::size_t{1});         // stats are kept
}

// compare with a tiny slow model (a vector in recency order) on random operations
TEST(lru_matches_simple_model) {
    std::mt19937 rng(7);
    const std::size_t cap = 8;
    LruCache<int, int> c(cap);
    std::vector<int> model;                           // front = most recent
    for (int step = 0; step < 20000; ++step) {
        int key = static_cast<int>(rng() % 20);
        if (rng() % 2 == 0) {
            c.put(key, step);
            auto it = std::find(model.begin(), model.end(), key);
            if (it != model.end()) model.erase(it);
            model.insert(model.begin(), key);
            if (model.size() > cap) model.pop_back();
        } else {
            const int* got = c.get(key);
            auto it = std::find(model.begin(), model.end(), key);
            CHECK_EQ(got != nullptr, it != model.end());
            if (it != model.end()) { model.erase(it); model.insert(model.begin(), key); }
        }
    }
    CHECK_EQ(c.keys_mru_to_lru(), model);
}

// =========================================================================
// BST
// =========================================================================

static std::vector<std::uint64_t> ids_of(const MemoryIndex& t) {
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    return ids;
}

// duplicate insert is rejected and changes nothing; in-order is sorted
TEST(bst_duplicate_rejected_and_sorted) {
    MemoryIndex t;
    for (std::uint64_t id : {40, 20, 60, 10, 30, 50, 70}) REQUIRE(t.insert(MemoryRecord{id, "x"}));
    CHECK(!t.insert(MemoryRecord{30, "other"}));
    CHECK_EQ(t.size(), std::size_t{7});
    CHECK_EQ(t.find(30)->text, std::string("x"));     // old record is unchanged
    CHECK_EQ(ids_of(t), (std::vector<std::uint64_t>{10, 20, 30, 40, 50, 60, 70}));
}

// leaf, one child, and removing the root
TEST(bst_remove_leaf_one_child_and_root) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 20, 60}) REQUIRE(t.insert(MemoryRecord{id, "m"}));
    //        50
    //      30    70
    //    20     60
    CHECK(t.remove(20));                              // leaf
    CHECK_EQ(ids_of(t), (std::vector<std::uint64_t>{30, 50, 60, 70}));
    CHECK(t.remove(70));                              // one child (60 on its left)
    CHECK_EQ(ids_of(t), (std::vector<std::uint64_t>{30, 50, 60}));
    CHECK(t.remove(50));                              // the root, two children
    CHECK_EQ(ids_of(t), (std::vector<std::uint64_t>{30, 60}));
    CHECK(!t.remove(50));                             // already gone
    CHECK_EQ(t.size(), std::size_t{2});
    CHECK(t.remove(30));
    CHECK(t.remove(60));                              // empty it through the root
    CHECK_EQ(t.size(), std::size_t{0});
    CHECK_EQ(t.height(), std::size_t{0});
    CHECK(t.insert(MemoryRecord{5, "again"}));        // and it can be used again
}

// two children where the successor has a right child (the tricky case)
TEST(bst_remove_successor_with_right_child) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 80, 60, 90, 65}) REQUIRE(t.insert(MemoryRecord{id, "m"}));
    //      50
    //   30     80
    //        60   90
    //          65
    CHECK(t.remove(50));                              // successor is 60, which has right child 65
    CHECK_EQ(ids_of(t), (std::vector<std::uint64_t>{30, 60, 65, 80, 90}));
    CHECK(t.find(65) != nullptr);
    CHECK_EQ(t.size(), std::size_t{5});
}

// height of shapes I drew by hand
TEST(bst_height_hand_drawn) {
    MemoryIndex empty;
    CHECK_EQ(empty.height(), std::size_t{0});

    MemoryIndex one;
    one.insert(MemoryRecord{1, "a"});
    CHECK_EQ(one.height(), std::size_t{1});

    MemoryIndex balanced;                             // 2 / 1 3  -> height 2
    for (std::uint64_t id : {2, 1, 3}) balanced.insert(MemoryRecord{id, "a"});
    CHECK_EQ(balanced.height(), std::size_t{2});

    // 1, 2, 3 in order used to be a line (height 3). With AVL balancing the
    // insert of 3 rotates the tree into 2 / 1 3, so the height is 2.
    MemoryIndex chain;
    for (std::uint64_t id : {1, 2, 3}) chain.insert(MemoryRecord{id, "a"});
    CHECK_EQ(chain.height(), std::size_t{2});
}

// AFTER adding AVL balancing: sequential ids no longer make a line. Before the
// change this test printed 1000 (sequential) vs 25 (shuffled).
TEST(bst_height_sequential_vs_shuffled) {
    MemoryIndex seq;
    for (std::uint64_t id = 1; id <= 1000; ++id) seq.insert(MemoryRecord{id, "x"});

    std::vector<std::uint64_t> ids;
    for (std::uint64_t id = 1; id <= 1000; ++id) ids.push_back(id);
    std::mt19937 rng(99);
    std::shuffle(ids.begin(), ids.end(), rng);
    MemoryIndex shuf;
    for (std::uint64_t id : ids) shuf.insert(MemoryRecord{id, "x"});

    std::printf("    [height] ids 1..1000 in order: %zu, shuffled: %zu\n", seq.height(), shuf.height());
    CHECK(seq.height() <= 14);      // 1.44 * log2(1002) is about 14.4
    CHECK(shuf.height() <= 14);
    CHECK_EQ(seq.size(), std::size_t{1000});
    CHECK_EQ(shuf.size(), std::size_t{1000});
}

// 6000 random inserts/removes checked against std::map (std::map is fine in a TEST)
TEST(bst_random_ops_match_std_map) {
    std::mt19937 rng(31337);
    MemoryIndex t;
    std::map<std::uint64_t, std::string> model;
    for (int step = 0; step < 6000; ++step) {
        std::uint64_t id = rng() % 300;
        int what = static_cast<int>(rng() % 3);
        if (what < 2) {
            bool added = t.insert(MemoryRecord{id, "v" + std::to_string(step)});
            bool model_added = model.emplace(id, "v" + std::to_string(step)).second;
            CHECK_EQ(added, model_added);
        } else {
            CHECK_EQ(t.remove(id), model.erase(id) == 1);
        }
        CHECK_EQ(t.size(), model.size());
    }
    std::vector<std::uint64_t> want;
    for (const auto& kv : model) want.push_back(kv.first);
    CHECK_EQ(ids_of(t), want);
    for (const auto& kv : model) {
        REQUIRE(t.find(kv.first) != nullptr);
        CHECK_EQ(t.find(kv.first)->text, kv.second);
    }
}

// 5000 sequential ids (the grader does this): still works, and the tree is short
TEST(bst_sequential_5000_works) {
    MemoryIndex t;
    for (std::uint64_t id = 1; id <= 5000; ++id) REQUIRE(t.insert(MemoryRecord{id, "x"}));
    CHECK(t.height() <= 18);                          // 1.44 * log2(5002) is about 17.7
    CHECK(t.find(4999) != nullptr);
    CHECK(t.remove(1));                               // remove the smallest ID
    CHECK(t.remove(2500));
    CHECK_EQ(t.size(), std::size_t{4998});
}

// =========================================================================
// AVL BALANCING (bonus, spec §9)
// =========================================================================

// the AVL height bound: height < 1.4405 * log2(n + 2) for n nodes
static std::size_t avl_bound(std::size_t n) {
    return static_cast<std::size_t>(1.4405 * std::log2(static_cast<double>(n) + 2.0));
}

// the four imbalance cases, each built from three ids. Without a rotation the
// tree would be a line of height 3; after the rotation it must have height 2
// and the ids must still come out sorted.
TEST(bst_avl_four_rotation_cases) {
    const std::vector<std::vector<std::uint64_t>> orders{
        {30, 20, 10},   // left-left   -> one right rotation
        {10, 20, 30},   // right-right -> one left rotation
        {30, 10, 20},   // left-right  -> left rotation, then right rotation
        {10, 30, 20}};  // right-left  -> right rotation, then left rotation
    for (const auto& order : orders) {
        MemoryIndex t;
        for (std::uint64_t id : order) REQUIRE(t.insert(MemoryRecord{id, "x"}));
        CHECK_EQ(t.height(), std::size_t{2});
        CHECK_EQ(ids_of(t), (std::vector<std::uint64_t>{10, 20, 30}));
        CHECK_EQ(t.size(), std::size_t{3});
    }
}

// the spec's example: 10,000 sequential inserts (ascending and descending) stay <= 20 high
TEST(bst_avl_sequential_10000_height_bound) {
    MemoryIndex up;
    for (std::uint64_t id = 1; id <= 10000; ++id) REQUIRE(up.insert(MemoryRecord{id, "x"}));
    MemoryIndex down;
    for (std::uint64_t id = 10000; id >= 1; --id) REQUIRE(down.insert(MemoryRecord{id, "x"}));
    std::printf("    [height] 10000 sequential inserts: ascending %zu, descending %zu (bound %zu)\n",
                up.height(), down.height(), avl_bound(10000));
    CHECK(up.height() <= 20);
    CHECK(down.height() <= 20);
    CHECK(up.height() <= avl_bound(10000));
    CHECK_EQ(up.size(), std::size_t{10000});
    std::vector<std::uint64_t> sorted_ids = ids_of(up);   // keep it in a variable (not a temporary)
    CHECK_EQ(sorted_ids.front(), std::uint64_t{1});
    CHECK_EQ(sorted_ids.back(), std::uint64_t{10000});
}

// a remove can unbalance the tree too: deleting 1 here makes the right side
// two levels taller than the left, so the remove must rotate
TEST(bst_avl_remove_triggers_rotation) {
    MemoryIndex t;
    for (std::uint64_t id : {2, 1, 3, 4}) REQUIRE(t.insert(MemoryRecord{id, "x"}));
    /*      2                  after remove(1):      3
           / \                                      / \
          1   3                                    2   4
               \
                4                                           */
    CHECK_EQ(t.height(), std::size_t{3});
    CHECK(t.remove(1));
    CHECK_EQ(t.height(), std::size_t{2});             // a plain BST would have height 3 here
    CHECK_EQ(ids_of(t), (std::vector<std::uint64_t>{2, 3, 4}));

    // removing the root of a bigger tree and the left-right case on delete
    MemoryIndex u;
    for (std::uint64_t id : {50, 20, 70, 10, 30, 60, 80, 25}) REQUIRE(u.insert(MemoryRecord{id, "x"}));
    CHECK(u.remove(80));
    CHECK(u.remove(60));                              // right side shrinks, left-right case
    CHECK(u.height() <= avl_bound(u.size()));
    CHECK_EQ(ids_of(u), (std::vector<std::uint64_t>{10, 20, 25, 30, 50, 70}));
}

// 10,000 sequential inserts, then 8,000 random removes (checked against a model
// every 500 removes): the height stays under the AVL bound the whole time
TEST(bst_avl_random_removes_keep_height_bound) {
    MemoryIndex t;
    std::vector<std::uint64_t> ids;
    for (std::uint64_t id = 1; id <= 10000; ++id) {
        REQUIRE(t.insert(MemoryRecord{id, "x"}));
        ids.push_back(id);
    }
    std::mt19937 rng(4242);
    std::shuffle(ids.begin(), ids.end(), rng);        // the order we remove them in

    std::size_t worst = 0;
    for (std::size_t i = 0; i < 8000; ++i) {
        REQUIRE(t.remove(ids[i]));
        CHECK(t.find(ids[i]) == nullptr);
        if (i % 500 == 0) {
            std::size_t h = t.height();
            if (h > worst) worst = h;
            CHECK(h <= avl_bound(t.size()));
        }
    }
    std::printf("    [height] after 8000 random removes from 10000: %zu (bound %zu)\n",
                t.height(), avl_bound(t.size()));
    CHECK_EQ(t.size(), std::size_t{2000});
    CHECK(t.height() <= avl_bound(2000));

    // the 2000 ids that are left must be exactly the unremoved ones, in order
    std::vector<std::uint64_t> left(ids.begin() + 8000, ids.end());
    std::sort(left.begin(), left.end());
    CHECK_EQ(ids_of(t), left);
}

// 30,000 random operations against std::map, and the height bound is checked along the way
TEST(bst_avl_random_ops_match_std_map_and_stay_balanced) {
    std::mt19937 rng(2718);
    MemoryIndex t;
    std::map<std::uint64_t, std::string> model;
    for (int step = 0; step < 30000; ++step) {
        std::uint64_t id = rng() % 2000;
        // mix in runs of increasing ids, the pattern that ruins a plain BST
        if (step % 7 == 0) id = static_cast<std::uint64_t>(step / 7);
        if (rng() % 3 != 0) {
            bool added = t.insert(MemoryRecord{id, "v" + std::to_string(step)});
            bool model_added = model.emplace(id, "v" + std::to_string(step)).second;
            CHECK_EQ(added, model_added);
        } else {
            CHECK_EQ(t.remove(id), model.erase(id) == 1);
        }
        CHECK_EQ(t.size(), model.size());
        if (step % 1000 == 0) CHECK(t.height() <= avl_bound(t.size()));
    }
    std::vector<std::uint64_t> want;
    for (const auto& kv : model) want.push_back(kv.first);
    CHECK_EQ(ids_of(t), want);
    CHECK(t.height() <= avl_bound(t.size()));
    for (const auto& kv : model) {
        REQUIRE(t.find(kv.first) != nullptr);
        CHECK_EQ(t.find(kv.first)->text, kv.second);
    }
}

// a failed duplicate insert must not rearrange or change anything, even after rotations
TEST(bst_avl_duplicate_insert_leaves_tree_unchanged) {
    MemoryIndex t;
    for (std::uint64_t id = 1; id <= 100; ++id) t.insert(MemoryRecord{id, "orig" + std::to_string(id)});
    std::size_t h = t.height();
    for (std::uint64_t id = 1; id <= 100; ++id) CHECK(!t.insert(MemoryRecord{id, "NEW"}));
    CHECK_EQ(t.size(), std::size_t{100});
    CHECK_EQ(t.height(), h);
    CHECK_EQ(t.find(57)->text, std::string("orig57"));
}

// =========================================================================
// CONTEXT
// =========================================================================

// system and pinned items survive even when they are huge and old
TEST(ctx_system_pinned_recent_survive) {
    std::vector<ContextItem> items{
        {Role::System, 100, false},    // 0 protected
        {Role::User, 20, false},       // 1
        {Role::Tool, 30, true},        // 2 pinned: protected
        {Role::Assistant, 20, false},  // 3
        {Role::User, 10, false},       // 4 recent
        {Role::Assistant, 10, false}}; // 5 recent
    ContextPlan p = select_context(items, 160, 2);
    // total = 190, must drop 30: Assistant(3) first (rank 1) -> 170, then User(1) -> 150
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 2, 4, 5}));
    CHECK_EQ(p.total_tokens, std::size_t{150});   // 190 - 20 - 20
    CHECK(!p.over_budget);
}

// tool results go first, then assistant, then user; oldest first inside a rank
TEST(ctx_drop_order_tool_then_oldest) {
    std::vector<ContextItem> items{
        {Role::User, 10, false},       // 0
        {Role::Tool, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2
        {Role::Tool, 10, false},       // 3
        {Role::User, 10, false}};      // 4
    ContextPlan p = select_context(items, 30, 1);     // drop two items
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 2, 4}));   // both tools dropped
    p = select_context(items, 20, 1);                 // drop three: tools, then assistant
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 4}));
}

// everything fits -> keep everything; over_budget when the protected items alone are too big
TEST(ctx_fits_and_over_budget) {
    std::vector<ContextItem> items{
        {Role::System, 60, false}, {Role::User, 30, false}, {Role::Assistant, 30, false}};
    ContextPlan all = select_context(items, 1000, 1);
    CHECK_EQ(all.keep, (std::vector<std::size_t>{0, 1, 2}));
    CHECK_EQ(all.total_tokens, std::size_t{120});
    CHECK(!all.over_budget);

    ContextPlan tight = select_context(items, 50, 1); // protected: system(60) + last(30) = 90 > 50
    CHECK_EQ(tight.keep, (std::vector<std::size_t>{0, 2}));
    CHECK_EQ(tight.total_tokens, std::size_t{90});
    CHECK(tight.over_budget);
}

// keep_recent bigger than the number of items must not wrap around
TEST(ctx_keep_recent_larger_than_size) {
    std::vector<ContextItem> items{{Role::User, 10, false}, {Role::Tool, 10, false}};
    ContextPlan p = select_context(items, 5, 10);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1}));
    CHECK(p.over_budget);
    ContextPlan q = select_context({}, 5, 3);
    CHECK(q.keep.empty());
    CHECK(!q.over_budget);
}

// =========================================================================
// POLICY
// =========================================================================

static CommandRequest cmd(const std::string& prog, std::vector<std::string> args = {}) {
    CommandRequest r;
    r.program = prog;
    r.args = std::move(args);
    return r;
}

// each policy: allow / deny / ask cases
TEST(pol_each_policy_cases) {
    AllowlistPolicy al({"ls", "git"});
    CHECK(al.evaluate(cmd("ls")).kind == Decision::Kind::Allow);
    CHECK(al.evaluate(cmd("rm")).kind == Decision::Kind::Deny);
    CHECK(al.evaluate(cmd("lsx")).kind == Decision::Kind::Deny);       // exact match only
    CHECK_EQ(al.evaluate(cmd("rm")).policy, std::string("allowlist"));

    ArgumentPatternPolicy pat({";", "rm -rf", ""});
    CHECK(pat.evaluate(cmd("ls", {"-l"})).kind == Decision::Kind::Allow);
    CHECK(pat.evaluate(cmd("cat", {"a;", "rm", "b"})).kind == Decision::Kind::Deny);
    CHECK(pat.evaluate(cmd("rm", {"-rf", "/"})).kind == Decision::Kind::Deny);   // across program + args
    CHECK_EQ(pat.evaluate(cmd("ls")).policy, std::string("patterns"));          // the empty pattern is ignored

    ConfirmPolicy conf({"git"});
    CHECK(conf.evaluate(cmd("git", {"status"})).kind == Decision::Kind::Ask);
    CHECK(conf.evaluate(cmd("ls")).kind == Decision::Kind::Allow);

    // reasons are never empty
    CHECK(!al.evaluate(cmd("ls")).reason.empty());
    CHECK(!pat.evaluate(cmd("ls")).reason.empty());
    CHECK(!conf.evaluate(cmd("ls")).reason.empty());
}

// denied requests are not recorded; max = 0 denies everything; memory stays small
TEST(pol_rate_limit_only_records_allowed) {
    ManualClock clock(0);
    RateLimitPolicy p(2, 10.0, clock);
    CHECK(p.evaluate(cmd("ls")).kind == Decision::Kind::Allow);   // t=0
    CHECK(p.evaluate(cmd("ls")).kind == Decision::Kind::Allow);   // t=0
    for (int i = 0; i < 50; ++i) CHECK(p.evaluate(cmd("ls")).kind == Decision::Kind::Deny);
    CHECK_EQ(p.tracked(), std::size_t{2});                        // denials were not stored
    clock.advance(10);                                            // both old ones leave the window
    CHECK(p.evaluate(cmd("ls")).kind == Decision::Kind::Allow);
    CHECK_EQ(p.tracked(), std::size_t{1});

    ManualClock clock2(0);
    RateLimitPolicy none(0, 10.0, clock2);
    CHECK(none.evaluate(cmd("ls")).kind == Decision::Kind::Deny);
    CHECK_EQ(none.tracked(), std::size_t{0});
}

// an empty chain denies; a nested chain returns the leaf policy's decision
TEST(pol_chain_empty_and_nested) {
    PolicyChain empty;
    Decision d = empty.evaluate(cmd("ls"));
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("chain"));
    CHECK(!empty.add(nullptr));
    CHECK_EQ(empty.size(), std::size_t{0});

    auto inner = std::make_unique<PolicyChain>();
    inner->add(std::make_unique<AllowlistPolicy>(std::vector<std::string>{"ls"}));
    PolicyChain outer;
    outer.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "first"));
    outer.add(std::move(inner));
    CHECK(outer.evaluate(cmd("ls")).kind == Decision::Kind::Allow);
    Decision denied = outer.evaluate(cmd("rm"));
    CHECK(denied.kind == Decision::Kind::Deny);
    CHECK_EQ(denied.policy, std::string("allowlist"));            // the leaf, not "chain"
    CHECK_EQ(outer.size(), std::size_t{2});

    PolicyChain allow_only;                                       // all Allow -> policy "chain"
    allow_only.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "a"));
    Decision ok = allow_only.evaluate(cmd("ls"));
    CHECK(ok.kind == Decision::Kind::Allow);
    CHECK_EQ(ok.policy, std::string("chain"));
    CHECK(!ok.reason.empty());
}

// the default chain from main.cpp: patterns, allowlist, confirm, rate limit (in that order)
TEST(pol_default_chain_end_to_end) {
    ManualClock clock(0);
    PolicyChain chain;
    chain.add(std::make_unique<ArgumentPatternPolicy>(std::vector<std::string>{";", "|", "rm -rf", "sudo"}));
    chain.add(std::make_unique<AllowlistPolicy>(std::vector<std::string>{"ls", "git", "python3"}));
    chain.add(std::make_unique<ConfirmPolicy>(std::vector<std::string>{"git", "python3"}));
    chain.add(std::make_unique<RateLimitPolicy>(2, 60.0, clock));

    CHECK(chain.evaluate(cmd("ls")).kind == Decision::Kind::Allow);              // 1st slot
    Decision d = chain.evaluate(cmd("rm", {"-rf", "/"}));
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("patterns"));                                 // stopped at the first policy
    CHECK_EQ(chain.evaluate(cmd("cat")).policy, std::string("allowlist"));       // not on the list
    CHECK(chain.evaluate(cmd("git", {"status"})).kind == Decision::Kind::Ask);   // 2nd slot (Ask uses one)
    Decision limited = chain.evaluate(cmd("ls"));
    CHECK(limited.kind == Decision::Kind::Deny);
    CHECK_EQ(limited.policy, std::string("ratelimit"));
    // the denied requests above never reached the rate limit, so only 2 slots were used
}

// =========================================================================
// GRAPH
// =========================================================================

static DepGraph make_graph(const std::vector<std::string>& nodes,
                           const std::vector<std::pair<std::string, std::string>>& edges) {
    DepGraph g;
    for (const std::string& n : nodes) g.add_node(n);
    for (const auto& e : edges) g.add_edge(e.first, e.second);
    return g;
}

// every shape from the spec table: chain, diamond, self loop, cycles, missing, unknown
TEST(graph_spec_table) {
    std::vector<std::string> out;
    std::string err;

    DepGraph chain = make_graph({"a", "b", "c"}, {{"a", "b"}, {"b", "c"}});
    REQUIRE(chain.order_from("a", &out, &err));
    CHECK_EQ(out, (std::vector<std::string>{"c", "b", "a"}));

    DepGraph diamond = make_graph({"a", "b", "c", "d"}, {{"a", "b"}, {"a", "c"}, {"b", "d"}, {"c", "d"}});
    REQUIRE(diamond.order_from("a", &out, &err));
    CHECK_EQ(out, (std::vector<std::string>{"d", "b", "c", "a"}));     // d only once

    DepGraph self = make_graph({"a"}, {{"a", "a"}});
    CHECK(!self.order_from("a", &out, &err));
    CHECK_EQ(err, std::string("cycle: a -> a"));

    DepGraph three = make_graph({"a", "b", "c"}, {{"a", "b"}, {"b", "c"}, {"c", "a"}});
    CHECK(!three.order_from("a", &out, &err));
    CHECK_EQ(err, std::string("cycle: a -> b -> c -> a"));

    DepGraph inner = make_graph({"a", "b", "c"}, {{"a", "b"}, {"b", "c"}, {"c", "b"}});   // cycle not through root
    CHECK(!inner.order_from("a", &out, &err));
    CHECK_EQ(err, std::string("cycle: b -> c -> b"));

    DepGraph missing = make_graph({"a", "b"}, {{"a", "b"}, {"b", "gone"}});
    CHECK(!missing.order_from("a", &out, &err));
    CHECK_EQ(err, std::string("missing: gone (required by b)"));

    CHECK(!chain.order_from("zzz", &out, &err));
    CHECK_EQ(err, std::string("unknown: zzz"));
}

// two colors would call the diamond a cycle: make sure we do not (and a finished node is not on the path)
TEST(graph_diamond_not_a_cycle_and_path_is_popped) {
    DepGraph g = make_graph({"a", "b", "c", "d"}, {{"a", "b"}, {"b", "d"}, {"a", "c"}, {"c", "d"}, {"d", "x"}});
    std::vector<std::string> out;
    std::string err;
    CHECK(!g.order_from("a", &out, &err));            // x is missing, but it must not be reported as a cycle
    CHECK_EQ(err, std::string("missing: x (required by d)"));

    DepGraph h = make_graph({"a", "b", "c"}, {{"a", "b"}, {"a", "c"}, {"c", "a"}});
    CHECK(!h.order_from("a", &out, &err));
    CHECK_EQ(err, std::string("cycle: a -> c -> a"));  // b finished earlier and is not on the path
}

// add_node / add_edge return values, requirements order
TEST(graph_add_and_requirements) {
    DepGraph g;
    CHECK(g.add_node("a"));
    CHECK(!g.add_node("a"));
    CHECK(g.add_node("b"));
    CHECK(g.add_edge("a", "b"));
    CHECK(!g.add_edge("a", "b"));                     // duplicate edge
    CHECK(!g.add_edge("nope", "b"));                  // from is not a node
    CHECK(g.add_edge("a", "later"));                  // to may not exist yet
    CHECK_EQ(g.requirements("a"), (std::vector<std::string>{"b", "later"}));
    CHECK(g.requirements("unknown").empty());
    CHECK_EQ(g.node_count(), std::size_t{2});
    CHECK(g.has_node("b"));
    CHECK(!g.has_node("later"));
}

// BFS: nearest first, alphabetical inside one distance, works with cycles and missing nodes
TEST(graph_dependents_order) {
    // top1, top2 -> mid -> base ;  other -> base
    DepGraph g = make_graph({"base", "mid", "top2", "top1", "other"},
                            {{"mid", "base"}, {"top1", "mid"}, {"top2", "mid"}, {"other", "base"}});
    CHECK_EQ(g.dependents("base"), (std::vector<std::string>{"mid", "other", "top1", "top2"}));
    CHECK_EQ(g.dependents("mid"), (std::vector<std::string>{"top1", "top2"}));
    CHECK(g.dependents("top1").empty());

    DepGraph cyc = make_graph({"a", "b"}, {{"a", "b"}, {"b", "a"}});
    CHECK_EQ(cyc.dependents("a"), (std::vector<std::string>{"b"}));            // never includes itself

    DepGraph miss = make_graph({"x"}, {{"x", "ghost"}});
    CHECK_EQ(miss.dependents("ghost"), (std::vector<std::string>{"x"}));       // "ghost" is not a node
    CHECK(miss.dependents("nobody").empty());
}

// a long chain (deep recursion) still works
TEST(graph_long_chain) {
    DepGraph g;
    const int n = 3000;
    for (int i = 0; i < n; ++i) g.add_node("n" + std::to_string(i));
    for (int i = 0; i + 1 < n; ++i) g.add_edge("n" + std::to_string(i), "n" + std::to_string(i + 1));
    std::vector<std::string> out;
    std::string err;
    REQUIRE(g.order_from("n0", &out, &err));
    CHECK_EQ(out.size(), static_cast<std::size_t>(n));
    CHECK_EQ(out.front(), std::string("n2999"));
    CHECK_EQ(out.back(), std::string("n0"));
}

// =========================================================================
// INDEX
// =========================================================================

// a repeated word posts the doc once; empty / no-match / k = 0 give nothing; repeated query words count once
TEST(index_postings_once_and_empty_cases) {
    SkillIndex ix;
    ix.add(0, "cat cat cat dog");
    ix.add(1, "dog");
    REQUIRE(ix.postings("cat") != nullptr);
    CHECK_EQ(*ix.postings("cat"), (std::vector<std::size_t>{0}));
    CHECK_EQ(*ix.postings("dog"), (std::vector<std::size_t>{0, 1}));
    CHECK(ix.postings("bird") == nullptr);
    CHECK_EQ(ix.word_count(), std::size_t{2});

    CHECK(ix.search("", 5).empty());
    CHECK(ix.search("bird", 5).empty());
    CHECK(ix.search("dog", 0).empty());
    CHECK_EQ(ix.search("dog dog dog", 5), (std::vector<std::size_t>{0, 1}));   // tie: smaller id first
    CHECK_EQ(ix.search("cat dog", 1), (std::vector<std::size_t>{0}));          // doc 0 has both words
    CHECK_EQ(ix.search("DOG!", 5), (std::vector<std::size_t>{0, 1}));          // tokenizing lowercases
}

// search must agree with the provided linear_search on generated documents
TEST(index_agrees_with_linear_search) {
    std::mt19937 rng(555);
    std::vector<std::string> vocab;
    for (int i = 0; i < 60; ++i) vocab.push_back("w" + std::to_string(i));
    std::vector<std::string> docs;
    SkillIndex ix;
    for (std::size_t id = 0; id < 400; ++id) {
        std::string text;
        for (int j = 0; j < 8; ++j) text += vocab[rng() % vocab.size()] + " ";
        docs.push_back(text);
        ix.add(id, text);
    }
    for (int q = 0; q < 50; ++q) {
        std::string query = vocab[rng() % 60] + " " + vocab[rng() % 60] + " " + vocab[rng() % 60];
        for (std::size_t k : {1u, 5u, 400u}) CHECK_EQ(ix.search(query, k), linear_search(docs, query, k));
    }
}

// timing table: inverted index vs linear scan at 100 / 1000 / 5000 documents (printed for the design log)
TEST(index_timing_table) {
    std::mt19937 rng(8);
    std::vector<std::string> vocab;
    for (int i = 0; i < 2000; ++i) vocab.push_back("word" + std::to_string(i));
    std::printf("    [timing] documents | index ms/query | linear ms/query\n");
    for (std::size_t n : {100u, 1000u, 5000u}) {
        std::vector<std::string> docs;
        SkillIndex ix;
        for (std::size_t id = 0; id < n; ++id) {
            std::string text;
            for (int j = 0; j < 12; ++j) text += vocab[rng() % vocab.size()] + " ";
            docs.push_back(text);
            ix.add(id, text);
        }
        std::vector<std::string> queries;
        for (int q = 0; q < 50; ++q)
            queries.push_back(vocab[rng() % 2000] + " " + vocab[rng() % 2000] + " " + vocab[rng() % 2000]);

        std::size_t sink = 0;                         // use the results so nothing is optimized away
        auto t0 = std::chrono::steady_clock::now();
        for (const std::string& q : queries) sink += ix.search(q, 5).size();
        auto t1 = std::chrono::steady_clock::now();
        for (const std::string& q : queries) sink += linear_search(docs, q, 5).size();
        auto t2 = std::chrono::steady_clock::now();
        std::printf("    [timing] %9zu | %14.4f | %15.4f\n", n,
                    ms_between(t0, t1) / 50.0, ms_between(t1, t2) / 50.0);
        CHECK(sink > 0);
    }
}

int main(int argc, char** argv) { return mt::run_all(argc, argv); }
