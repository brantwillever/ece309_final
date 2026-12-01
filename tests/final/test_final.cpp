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
#include <cstdint>
#include <iostream>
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

TEST(pol_allowlist_exact_program_match) {
    AllowlistPolicy policy({"ls", "git"});
    CommandRequest req;
    req.program = "git";
    Decision decision = policy.evaluate(req);
    CHECK(decision.kind == Decision::Kind::Allow);
    CHECK_EQ(decision.policy, std::string("allowlist"));
    CHECK(!decision.reason.empty());

    req.program = "Git";
    decision = policy.evaluate(req);
    CHECK(decision.kind == Decision::Kind::Deny);
    CHECK_EQ(decision.policy, std::string("allowlist"));
    CHECK(!decision.reason.empty());
}

TEST(pol_argument_patterns_match_command_line) {
    ArgumentPatternPolicy policy({"", ";", "rm -rf"});
    CommandRequest req;
    req.program = "cat";
    req.args = {"notes.txt; rm", "other"};
    Decision decision = policy.evaluate(req);
    CHECK(decision.kind == Decision::Kind::Deny);
    CHECK_EQ(decision.policy, std::string("patterns"));
    CHECK(!decision.reason.empty());

    req.program = "grep";
    req.args = {"notes.txt"};
    decision = policy.evaluate(req);
    CHECK(decision.kind == Decision::Kind::Allow);
    CHECK_EQ(decision.policy, std::string("patterns"));
    CHECK(!decision.reason.empty());

    ArgumentPatternPolicy starts_with_command({"cat"});
    req.program = "cat";
    req.args.clear();
    decision = starts_with_command.evaluate(req);
    CHECK(decision.kind == Decision::Kind::Deny);
}

TEST(pol_confirm_listed_programs) {
    ConfirmPolicy policy({"git", "make"});
    CommandRequest req;
    req.program = "git";
    Decision decision = policy.evaluate(req);
    CHECK(decision.kind == Decision::Kind::Ask);
    CHECK_EQ(decision.policy, std::string("confirm"));
    CHECK(!decision.reason.empty());

    req.program = "ls";
    decision = policy.evaluate(req);
    CHECK(decision.kind == Decision::Kind::Allow);
    CHECK_EQ(decision.policy, std::string("confirm"));
    CHECK(!decision.reason.empty());
}

TEST(pol_rate_limit_zero_and_denials_are_not_recorded) {
    ManualClock clock(10);
    RateLimitPolicy no_commands(0, 10.0, clock);
    RateLimitPolicy limited(1, 10.0, clock);
    CommandRequest req;
    req.program = "ls";

    CHECK(no_commands.evaluate(req).kind == Decision::Kind::Deny);
    CHECK_EQ(no_commands.tracked(), std::size_t{0});
    CHECK(limited.evaluate(req).kind == Decision::Kind::Allow);
    CHECK(limited.evaluate(req).kind == Decision::Kind::Deny);
    CHECK_EQ(limited.tracked(), std::size_t{1});
    clock.advance(10);
    CHECK(limited.evaluate(req).kind == Decision::Kind::Allow);
    CHECK_EQ(limited.tracked(), std::size_t{1});
}

TEST(pol_chain_empty_null_and_nested) {
    CommandRequest req;
    req.program = "ls";
    PolicyChain empty;
    Decision decision = empty.evaluate(req);
    CHECK(decision.kind == Decision::Kind::Deny);
    CHECK_EQ(decision.policy, std::string("chain"));
    CHECK(!decision.reason.empty());
    CHECK(!empty.add(nullptr));
    CHECK_EQ(empty.size(), std::size_t{0});

    PolicyChain inner;
    REQUIRE(inner.add(std::make_unique<FixedPolicy>(Decision::Kind::Deny, "leaf")));
    PolicyChain outer;
    REQUIRE(outer.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "before")));
    REQUIRE(outer.add(std::make_unique<PolicyChain>(std::move(inner))));
    decision = outer.evaluate(req);
    CHECK(decision.kind == Decision::Kind::Deny);
    CHECK_EQ(decision.policy, std::string("leaf"));
    CHECK_EQ(decision.reason, std::string("fixed deny"));
}

TEST(pol_chain_three_child_combinations) {
    const Decision::Kind kinds[] = {
        Decision::Kind::Allow,
        Decision::Kind::Ask,
        Decision::Kind::Deny
    };
    CommandRequest req;
    req.program = "ls";

    for (Decision::Kind first : kinds) {
        for (Decision::Kind second : kinds) {
            for (Decision::Kind third : kinds) {
                const Decision::Kind decisions[] = {first, second, third};
                PolicyChain chain;
                FixedPolicy* policies[3];
                for (std::size_t i = 0; i < 3; ++i) {
                    auto policy = std::make_unique<FixedPolicy>(
                        decisions[i], "child" + std::to_string(i));
                    policies[i] = policy.get();
                    REQUIRE(chain.add(std::move(policy)));
                }

                Decision::Kind expected = Decision::Kind::Allow;
                std::string expected_policy = "chain";
                std::size_t evaluated = 3;
                bool has_ask = false;
                for (std::size_t i = 0; i < 3; ++i) {
                    if (decisions[i] == Decision::Kind::Deny) {
                        expected = Decision::Kind::Deny;
                        expected_policy = "child" + std::to_string(i);
                        evaluated = i + 1;
                        break;
                    }
                    if (decisions[i] == Decision::Kind::Ask && !has_ask) {
                        expected = Decision::Kind::Ask;
                        expected_policy = "child" + std::to_string(i);
                        has_ask = true;
                    }
                }

                Decision result = chain.evaluate(req);
                CHECK(result.kind == expected);
                CHECK_EQ(result.policy, expected_policy);
                CHECK(!result.reason.empty());
                for (std::size_t i = 0; i < 3; ++i) {
                    CHECK_EQ(policies[i]->calls, i < evaluated ? 1 : 0);
                }
            }
        }
    }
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

TEST(graph_add_nodes_edges_and_order_chain) {
    DepGraph graph;
    REQUIRE(graph.add_node("a"));
    REQUIRE(graph.add_node("b"));
    REQUIRE(graph.add_node("c"));
    CHECK(!graph.add_node("a"));
    CHECK(!graph.add_edge("missing", "a"));
    REQUIRE(graph.add_edge("a", "b"));
    CHECK(!graph.add_edge("a", "b"));
    REQUIRE(graph.add_edge("b", "c"));
    CHECK_EQ(graph.node_count(), std::size_t{3});
    CHECK(graph.has_node("b"));
    CHECK(!graph.has_node("missing"));
    CHECK_EQ(graph.requirements("a"), (std::vector<std::string>{"b"}));
    CHECK(graph.requirements("unknown").empty());

    std::vector<std::string> order{"old"};
    std::string error = "unchanged";
    REQUIRE(graph.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"c", "b", "a"}));
    CHECK_EQ(error, std::string("unchanged"));
}

TEST(graph_self_cycle_three_cycle_and_missing_errors) {
    DepGraph self_loop;
    REQUIRE(self_loop.add_node("a"));
    REQUIRE(self_loop.add_edge("a", "a"));
    std::vector<std::string> order;
    std::string error;
    CHECK(!self_loop.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> a"));

    DepGraph cycle;
    for (const char* name : {"a", "b", "c"}) REQUIRE(cycle.add_node(name));
    REQUIRE(cycle.add_edge("a", "b"));
    REQUIRE(cycle.add_edge("b", "c"));
    REQUIRE(cycle.add_edge("c", "a"));
    CHECK(!cycle.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> b -> c -> a"));

    DepGraph missing;
    REQUIRE(missing.add_node("a"));
    REQUIRE(missing.add_node("b"));
    REQUIRE(missing.add_edge("a", "b"));
    REQUIRE(missing.add_edge("b", "gone"));
    CHECK(!missing.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("missing: gone (required by b)"));
    CHECK(!missing.order_from("unknown", &order, &error));
    CHECK_EQ(error, std::string("unknown: unknown"));
}

TEST(graph_dependents_breadth_first_and_cycles) {
    DepGraph graph;
    for (const char* name : {"core", "zeta", "beta", "alpha", "delta", "charlie", "aardvark"}) {
        REQUIRE(graph.add_node(name));
    }
    REQUIRE(graph.add_edge("alpha", "core"));
    REQUIRE(graph.add_edge("beta", "core"));
    REQUIRE(graph.add_edge("zeta", "core"));
    REQUIRE(graph.add_edge("delta", "alpha"));
    REQUIRE(graph.add_edge("charlie", "beta"));
    REQUIRE(graph.add_edge("aardvark", "delta"));
    REQUIRE(graph.add_edge("core", "alpha"));
    CHECK_EQ(graph.dependents("core"),
             (std::vector<std::string>{"alpha", "beta", "zeta", "charlie", "delta", "aardvark"}));

    DepGraph missing;
    REQUIRE(missing.add_node("requires-missing"));
    REQUIRE(missing.add_edge("requires-missing", "not-a-node"));
    CHECK_EQ(missing.dependents("not-a-node"),
             (std::vector<std::string>{"requires-missing"}));
}

TEST(graph_handles_five_thousand_node_chain) {
    DepGraph graph;
    const std::size_t count = 5000;
    for (std::size_t i = 0; i < count; ++i) {
        REQUIRE(graph.add_node(std::to_string(i)));
    }
    for (std::size_t i = 1; i < count; ++i) {
        REQUIRE(graph.add_edge(std::to_string(i), std::to_string(i - 1)));
    }

    std::vector<std::string> order;
    std::string error;
    REQUIRE(graph.order_from(std::to_string(count - 1), &order, &error));
    CHECK_EQ(order.size(), count);
    CHECK_EQ(order.front(), std::string("0"));
    CHECK_EQ(order.back(), std::to_string(count - 1));
}

TEST(index_postings_once_and_empty_cases) {
    SkillIndex index;
    index.add(2, "CSV csv, Table!");
    index.add(7, "csv report");
    CHECK_EQ(index.word_count(), std::size_t{3});
    REQUIRE(index.postings("csv") != nullptr);
    CHECK_EQ(*index.postings("csv"), (std::vector<std::size_t>{2, 7}));
    REQUIRE(index.postings("table") != nullptr);
    CHECK_EQ(*index.postings("table"), (std::vector<std::size_t>{2}));
    CHECK(index.postings("missing") == nullptr);
    CHECK_EQ(index.search("", 5), (std::vector<std::size_t>{}));
    CHECK_EQ(index.search("missing", 5), (std::vector<std::size_t>{}));
    CHECK_EQ(index.search("csv", 0), (std::vector<std::size_t>{}));
}

TEST(index_matches_linear_search_on_generated_documents) {
    const std::vector<std::string> words{
        "format", "numbers", "csv", "table", "report", "sales",
        "quarter", "summary", "chart", "region", "total", "average"
    };
    std::mt19937 rng(309);
    std::uniform_int_distribution<std::size_t> pick(0, words.size() - 1);
    std::vector<std::string> docs;
    SkillIndex index;
    docs.reserve(3000);
    for (std::size_t id = 0; id < 3000; ++id) {
        std::string text;
        for (int i = 0; i < 12; ++i) {
            if (!text.empty()) text += ' ';
            text += words[pick(rng)];
        }
        docs.push_back(text);
        index.add(id, docs.back());
    }

    for (const char* query : {"csv table csv", "average report region", "missing", ""}) {
        CHECK_EQ(index.search(query, 25), linear_search(docs, query, 25));
    }
}

TEST(index_search_timing_measurements) {
    const std::size_t repetitions = 20;
    const std::string query = "common term3 group2";
    for (std::size_t count : {100u, 1000u, 5000u}) {
        std::vector<std::string> docs;
        SkillIndex index;
        docs.reserve(count);
        for (std::size_t id = 0; id < count; ++id) {
            std::string text = "common words term" + std::to_string(id % 37) +
                               " group" + std::to_string(id % 13) +
                               " filler" + std::to_string(id % 7);
            docs.push_back(text);
            index.add(id, text);
        }

        CHECK_EQ(index.search(query, 20), linear_search(docs, query, 20));
        std::size_t indexed_total = 0;
        auto start = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < repetitions; ++i) {
            const std::vector<std::size_t> result = index.search(query, 20);
            indexed_total += result.size();
            if (!result.empty()) indexed_total += result.front();
        }
        const double indexed_ms =
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count() / repetitions;

        std::size_t linear_total = 0;
        start = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < repetitions; ++i) {
            const std::vector<std::size_t> result = linear_search(docs, query, 20);
            linear_total += result.size();
            if (!result.empty()) linear_total += result.front();
        }
        const double linear_ms =
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count() / repetitions;

        CHECK_EQ(indexed_total, linear_total);
        std::cout << "SkillIndex vs linear_search, " << count
                  << " docs (average ms/query): " << indexed_ms
                  << " vs " << linear_ms << '\n';
    }
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================

TEST(heap_empty_operations_throw) {
    MinHeap<int> h;
    CHECK_THROWS(h.top(), std::out_of_range);
    CHECK_THROWS(h.pop(), std::out_of_range);
}

TEST(heap_top_k_edge_cases) {
    std::vector<int> items{5, 1, 9, 3, 7};
    CHECK_EQ(top_k(items, 0), (std::vector<int>{}));
    CHECK_EQ(top_k(items, 10), (std::vector<int>{9, 7, 5, 3, 1}));

    std::vector<int> empty;
    CHECK_EQ(top_k(empty, 3), (std::vector<int>{}));
}

TEST(heap_top_k_matches_sort_random) {
    std::mt19937 rng(309);
    std::vector<int> items(1000);
    for (int& item : items) {
        item = static_cast<int>(rng() % 10000);
    }

    std::vector<int> sorted = items;
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    sorted.resize(25);

    CHECK_EQ(top_k(items, 25), sorted);
}

TEST(heap_top_k_custom_comparator) {
    std::vector<std::string> items{"aa", "bbb", "c", "dddd", "eeeee"};
    auto shorter_first = [](const std::string& a, const std::string& b) {
        return a.size() < b.size();
    };
    CHECK_EQ(top_k(items, 3, shorter_first),
             (std::vector<std::string>{"eeeee", "dddd", "bbb"}));
}

TEST(heap_top_k_measurement) {
    std::mt19937 rng(309);
    std::vector<int> items(100000);
    for (int& item : items) {
        item = static_cast<int>(rng());
    }

    const auto heap_start = std::chrono::steady_clock::now();
    std::vector<int> heap_result = top_k(items, 10);
    const auto heap_end = std::chrono::steady_clock::now();

    std::vector<int> sorted = items;
    const auto sort_start = std::chrono::steady_clock::now();
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    sorted.resize(10);
    const auto sort_end = std::chrono::steady_clock::now();

    CHECK_EQ(heap_result, sorted);
    std::cout << "top_k(k=10, 100000 items): "
              << std::chrono::duration<double, std::milli>(heap_end - heap_start).count()
              << " ms\n";
    std::cout << "std::sort(100000 items): "
              << std::chrono::duration<double, std::milli>(sort_end - sort_start).count()
              << " ms\n";
}

TEST(lru_capacity_zero) {
    LruCache<std::string, int> c(0);
    c.put("a", 1);
    CHECK_EQ(c.size(), std::size_t{0});
    CHECK(c.get("a") == nullptr);
    CHECK_EQ(c.stats().misses, std::size_t{1});
    CHECK_EQ(c.stats().evictions, std::size_t{0});
}

TEST(lru_capacity_one_and_update) {
    LruCache<std::string, int> c(1);
    c.put("a", 1);
    c.put("a", 2);
    const int* value = c.get("a");
    REQUIRE(value != nullptr);
    CHECK_EQ(*value, 2);
    CHECK_EQ(c.stats().hits, std::size_t{1});
    CHECK_EQ(c.stats().evictions, std::size_t{0});

    c.put("b", 3);
    CHECK(!c.contains("a"));
    value = c.get("b");
    REQUIRE(value != nullptr);
    CHECK_EQ(*value, 3);
    CHECK_EQ(c.stats().hits, std::size_t{2});
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

TEST(lru_get_refreshes_recency) {
    LruCache<std::string, int> c(3);
    c.put("a", 1);
    c.put("b", 2);
    c.put("c", 3);
    REQUIRE(c.get("a") != nullptr);
    CHECK_EQ(c.keys_mru_to_lru(),
             (std::vector<std::string>{"a", "c", "b"}));
    c.put("d", 4);
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(),
             (std::vector<std::string>{"d", "a", "c"}));
}

TEST(lru_erase_head_middle_and_tail) {
    LruCache<std::string, int> c(4);
    c.put("a", 1);
    c.put("b", 2);
    c.put("c", 3);
    c.put("d", 4);

    REQUIRE(c.erase("d"));
    CHECK_EQ(c.keys_mru_to_lru(),
             (std::vector<std::string>{"c", "b", "a"}));

    REQUIRE(c.erase("b"));
    CHECK_EQ(c.keys_mru_to_lru(),
             (std::vector<std::string>{"c", "a"}));

    REQUIRE(c.erase("a"));
    CHECK_EQ(c.keys_mru_to_lru(),
             (std::vector<std::string>{"c"}));

    REQUIRE(c.erase("c"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{}));
}

TEST(lru_contains_misses_and_clear) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    CHECK(c.contains("a"));
    CHECK(!c.contains("missing"));
    CHECK(c.get("missing") == nullptr);
    CHECK_EQ(c.stats().hits, std::size_t{0});
    CHECK_EQ(c.stats().misses, std::size_t{1});

    c.clear();
    CHECK_EQ(c.size(), std::size_t{0});
    CHECK_EQ(c.stats().hits, std::size_t{0});
    CHECK_EQ(c.stats().misses, std::size_t{1});
}

TEST(lru_erase_absent_and_clear_reuse) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);

    CHECK(!c.erase("missing"));
    CHECK_EQ(c.size(), std::size_t{2});

    c.clear();
    c.put("c", 3);
    CHECK(c.contains("c"));
    CHECK_EQ(c.keys_mru_to_lru(),
             (std::vector<std::string>{"c"}));
}

TEST(bst_insert_find_duplicate_and_order) {
    MemoryIndex tree;
    for (std::uint64_t id : {50, 30, 70, 20, 40, 60, 80}) {
        REQUIRE(tree.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    }

    CHECK(!tree.insert(MemoryRecord{40, "duplicate"}));
    REQUIRE(tree.find(40) != nullptr);
    CHECK_EQ(tree.find(40)->text, std::string("m40"));
    CHECK(tree.find(99) == nullptr);
    CHECK_EQ(tree.height(), std::size_t{3});

    std::vector<std::uint64_t> ids;
    tree.for_each_in_order([&](const MemoryRecord& record) {
        ids.push_back(record.id);
    });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{20, 30, 40, 50, 60, 70, 80}));
}

TEST(bst_remove_leaf_and_one_child) {
    MemoryIndex tree;
    for (std::uint64_t id : {50, 30, 70, 20, 40, 60, 80}) {
        REQUIRE(tree.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    }

    REQUIRE(tree.remove(20));
    CHECK(tree.find(20) == nullptr);
    CHECK(!tree.remove(20));
    CHECK_EQ(tree.size(), std::size_t{6});

    REQUIRE(tree.remove(30));
    CHECK(tree.find(30) == nullptr);
    REQUIRE(tree.find(40) != nullptr);
    CHECK_EQ(tree.size(), std::size_t{5});

    std::vector<std::uint64_t> ids;
    tree.for_each_in_order([&](const MemoryRecord& record) {
        ids.push_back(record.id);
    });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{40, 50, 60, 70, 80}));
}

TEST(bst_remove_root_with_successor_child) {
    MemoryIndex tree;
    for (std::uint64_t id : {50, 30, 70, 60, 65}) {
        REQUIRE(tree.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    }

    REQUIRE(tree.remove(50));
    CHECK(tree.find(50) == nullptr);
    REQUIRE(tree.find(60) != nullptr);
    REQUIRE(tree.find(65) != nullptr);
    CHECK_EQ(tree.size(), std::size_t{4});

    std::vector<std::uint64_t> ids;
    tree.for_each_in_order([&](const MemoryRecord& record) {
        ids.push_back(record.id);
    });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 60, 65, 70}));
}

TEST(bst_sequential_and_shuffled_heights) {
    MemoryIndex sequential;
    for (std::uint64_t id = 1; id <= 1000; ++id) {
        REQUIRE(sequential.insert(MemoryRecord{id, std::to_string(id)}));
    }

    std::vector<std::uint64_t> ids;
    for (std::uint64_t id = 1; id <= 1000; ++id) {
        ids.push_back(id);
    }
    std::mt19937 rng(309);
    std::shuffle(ids.begin(), ids.end(), rng);

    MemoryIndex shuffled;
    for (std::uint64_t id : ids) {
        REQUIRE(shuffled.insert(MemoryRecord{id, std::to_string(id)}));
    }

    CHECK_EQ(sequential.height(), std::size_t{1000});
    CHECK(shuffled.height() < sequential.height());
    std::cout << "BST height, sequential ids 1..1000: "
              << sequential.height() << '\n';
    std::cout << "BST height, shuffled ids 1..1000: "
              << shuffled.height() << '\n';
}

TEST(bst_handles_five_thousand_sequential_ids) {
    MemoryIndex tree;
    for (std::uint64_t id = 1; id <= 5000; ++id) {
        REQUIRE(tree.insert(MemoryRecord{id, std::to_string(id)}));
    }

    CHECK_EQ(tree.size(), std::size_t{5000});
    CHECK_EQ(tree.height(), std::size_t{5000});
    REQUIRE(tree.find(5000) != nullptr);
    CHECK_EQ(tree.find(5000)->text, std::string("5000"));
}

TEST(bst_clear_and_reuse) {
    MemoryIndex tree;
    REQUIRE(tree.insert(MemoryRecord{2, "two"}));
    REQUIRE(tree.insert(MemoryRecord{1, "one"}));
    REQUIRE(tree.insert(MemoryRecord{3, "three"}));

    tree.clear();
    CHECK_EQ(tree.size(), std::size_t{0});
    CHECK_EQ(tree.height(), std::size_t{0});
    CHECK(tree.find(2) == nullptr);
    REQUIRE(tree.insert(MemoryRecord{4, "four"}));
    CHECK_EQ(tree.size(), std::size_t{1});
}

TEST(ctx_keeps_protected_and_drops_in_priority_order) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},
        {Role::User, 12, true},
        {Role::Assistant, 11, false},
        {Role::Tool, 8, false},
        {Role::User, 9, false},
        {Role::Assistant, 7, false}};

    ContextPlan plan = select_context(items, 29, 1);
    CHECK_EQ(plan.keep, (std::vector<std::size_t>{0, 1, 5}));
    CHECK_EQ(plan.total_tokens, std::size_t{29});
    CHECK(!plan.over_budget);
}

TEST(ctx_over_budget_keeps_protected_items) {
    std::vector<ContextItem> items{
        {Role::System, 12, false},
        {Role::Assistant, 9, true},
        {Role::Tool, 100, false},
        {Role::User, 5, false}};

    ContextPlan plan = select_context(items, 10, 1);
    CHECK_EQ(plan.keep, (std::vector<std::size_t>{0, 1, 3}));
    CHECK_EQ(plan.total_tokens, std::size_t{26});
    CHECK(plan.over_budget);
}

TEST(ctx_all_fit_and_keep_recent_larger_than_size) {
    std::vector<ContextItem> items{
        {Role::User, 3, false},
        {Role::Assistant, 4, false}};

    ContextPlan fits = select_context(items, 7, 0);
    CHECK_EQ(fits.keep, (std::vector<std::size_t>{0, 1}));
    CHECK_EQ(fits.total_tokens, std::size_t{7});
    CHECK(!fits.over_budget);

    ContextPlan all_recent = select_context(items, 6, 5);
    CHECK_EQ(all_recent.keep, (std::vector<std::size_t>{0, 1}));
    CHECK_EQ(all_recent.total_tokens, std::size_t{7});
    CHECK(all_recent.over_budget);
}

int main(int argc, char** argv) { return mt::run_all(argc, argv); }
