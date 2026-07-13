#pragma once
#include "graph.h"
#include "bounds.h"
#include <unordered_set>
#include <vector>
#include <random>

// Greedy lower-bound heuristic for Maximum Clique. At each step it chooses a
// high-degree candidate in the current feasible set and returns the clique built
// by these choices.
struct GreedyMaxDegreeLowerBound : public CliqueLowerBound {
    #include <vector>
    #include <list>
    #include <cassert>
    struct DegreeBuckets {
        // Bucket queue for integer degrees. Keys are vertex ids in
        // [0, n_max - 1], and values are current induced degrees in [0, D].
        int D;                       // max_degree
        int top;                     // highest non-empty bucket (for fast max)
        std::vector<std::list<int>> bucket;                 // bucket[d] holds keys with value d
        std::vector<std::list<int>::iterator> where;        // where[key] -> iterator in its bucket
        std::vector<int> val;                               // val[key] -> current value (or -1 if absent)
        std::vector<char> present;                          // presence flag, avoids UB on where[key]

        DegreeBuckets() : D(0), top(-1) {}

        DegreeBuckets(int n_max, int max_degree)
            : D(max_degree), top(-1),
            bucket(static_cast<size_t>(D) + 1),
            where(static_cast<size_t>(n_max)),
            val(static_cast<size_t>(n_max), -1),
            present(static_cast<size_t>(n_max), 0) {}

        // O(1) insert; call during initialization (insert speed not critical).
        void insert(int key, int v) {
            assert(0 <= v && v <= D);
            assert(!present[key]);
            bucket[v].push_front(key);
            where[key] = bucket[v].begin();
            val[key] = v;
            present[key] = 1;
            if (v > top) top = v;
        }

        // O(1) access by key
        bool contains(int key) const { return present[key]; }
        int  value(int key)   const { assert(present[key]); return val[key]; }

        // O(1) deletion, except for advancing top over now-empty buckets.
        void erase(int key) {
            assert(present[key]);
            int d = val[key];
            bucket[d].erase(where[key]);
            present[key] = 0;
            val[key] = -1;
            // fix top if we emptied the top bucket
            if (d == top && bucket[d].empty()) {
                while (top >= 0 && bucket[top].empty()) --top;
            }
        }

        // O(1) decrement and slide down; no full resort of the structure.
        void decr(int key) {
            assert(present[key]);
            int d = val[key];
            if (d == 0) return; // already minimal
            // remove from current bucket
            bucket[d].erase(where[key]);
            // insert into new bucket d-1 (front is OK; order within same degree is irrelevant)
            int nd = d - 1;
            bucket[nd].push_front(key);
            where[key] = bucket[nd].begin();
            val[key] = nd;

            // maintain top pointer
            if (d == top && bucket[d].empty()) {
                while (top >= 0 && bucket[top].empty()) --top;
            }
            if (nd > top) top = nd; // (won't happen for decr, but harmless)
        }

        // Get current maximum degree present in O(1); returns -1 if empty.
        int max_present_degree() const { return top; }
        int max_present_key() const { return bucket[top].front(); }

        // Iterate keys in decreasing value order. The order inside one bucket is
        // unspecified and does not affect correctness.
        template<class F>
        void for_each_descending(F f) const {
            for (int d = D; d >= 0; --d) {
                for (int key : bucket[d]) f(key, d);
            }
        }

        // Convenience: dump keys in decreasing order
        std::vector<int> keys_descending() const {
            std::vector<int> out;
            out.reserve(where.size());
            for_each_descending([&](int k, int){ out.push_back(k); });
            return out;
        }
    };

    std::vector<int> compute_impl(const Graph& G, const dbs_t& vertices) override;
};

// Simulated annealing lower-bound heuristic. The returned vector is always a
// clique; its size is the certified lower bound.
struct SimulatedAnnealingLowerBound : public CliqueLowerBound {
    // Tunable parameters for the randomized search.
    int restarts = 1000;
    int iters_per_restart = 0; // if <= 0, scaled by |V|
    double t_start = 1.0;
    double t_end = 1e-3;
    double cooling = 0.999; // geometric cooling factor
    double add_prob = 0.6;  // probability to try "add" when possible
    uint32_t seed = 0;      // 0 => use random_device

    std::vector<int> compute_impl(const Graph& G, const dbs_t& vertices) override;
};
