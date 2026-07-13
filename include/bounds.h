#pragma once

#include "base_types.h"

#include <functional>
#include <memory>
#include <vector>

class Graph;

// Base interface for upper bounds on omega(G[vertices]). Implementations store
// the most recent result in current_ub so reduction rules can reuse it.
struct CliqueUpperBound {
    int current_ub = -1;

    virtual ~CliqueUpperBound() = default;

    // Compute the bound from scratch on the induced subgraph G[bset].
    int compute(const Graph& graph, const dbs_t& bset) {
        current_ub = compute_impl(graph, bset);
        return current_ub;
    }

    // Recompute after an unspecified change, using cached data when available.
    int recompute(const Graph& graph, const dbs_t& bset) {
        current_ub = recompute_impl(graph, bset);
        return current_ub;
    }

    // Recompute when the only change since the previous call is edge removal.
    int recompute_without_edge(const Graph& graph, const dbs_t& bset, Edge edge) {
        current_ub = recompute_without_edge_impl(graph, bset, edge);
        return current_ub;
    }

    // Recompute when the only change since the previous call is vertex removal.
    int recompute_without_vertex(const Graph& graph, const dbs_t& bset, int vertex) {
        current_ub = recompute_without_vertex_impl(graph, bset, vertex);
        return current_ub;
    }

private:
    virtual int compute_impl(const Graph& graph, const dbs_t& bset) {
        // Trivial upper bound
        return static_cast<int>(bset.count());
    }

    virtual int recompute_impl(const Graph& graph, const dbs_t& bset) {
        // Calls compute if not implemented
        return compute_impl(graph, bset);
    }

    virtual int recompute_without_edge_impl(const Graph& graph, const dbs_t& bset, Edge edge) {
        // Calls compute if not implemented
        return compute_impl(graph, bset);
    }

    virtual int recompute_without_vertex_impl(const Graph& graph, const dbs_t& bset, int vertex) {
        // Calls compute if not implemented
        return compute_impl(graph, bset);
    }
};

// Base interface for clique lower bounds. Implementations return an actual
// clique in G[vertices], not only its size.
struct CliqueLowerBound {
    std::vector<int> current_lb;

    virtual ~CliqueLowerBound() = default;
    
    // Compute a clique from scratch in the induced subgraph G[vertices].
    std::vector<int> compute(const Graph& G, const dbs_t& vertices) {
        current_lb = compute_impl(G, vertices);
        return current_lb;
    }

    // Convenience overload for temporary bitsets.
    std::vector<int> compute(const Graph& G, const dbs_t&& vertices) {
        current_lb = compute_impl(G, vertices);
        return current_lb;
    }

private:
    virtual std::vector<int> compute_impl(const Graph& G, const dbs_t& vertices) {
        // Trivial lower bound: the empty clique.
        return {};
    }
};


// Factories are stored in Parameters so each reduction pass can create fresh
// bound objects with their own internal caches.
using UBFactory = std::function<std::unique_ptr<CliqueUpperBound>()>;
using LBFactory = std::function<std::unique_ptr<CliqueLowerBound>()>;
