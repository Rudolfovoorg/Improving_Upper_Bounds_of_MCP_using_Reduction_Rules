#pragma once
#include "graph.h"
#include "bounds.h"


// Combines induced maximum degree and induced edge count. Every k-clique needs
// degree at least k - 1 inside the candidate set and at least k(k - 1)/2 edges.
struct DegreeDensityUpperBound : public CliqueUpperBound {
    int compute_impl(const Graph& graph, const dbs_t& vertices);
};

// Applies the annihilation-number bound to the complement of the induced graph.
struct AnnihilationUpperBound : public CliqueUpperBound {
    int compute_impl(const Graph& graph, const dbs_t& vertices);
};

// DSatur coloring upper bound. A proper coloring with c colors proves that the
// clique number of the induced graph is at most c.
struct DSaturUpperBound : public CliqueUpperBound {
    int compute_impl(const Graph& G, const dbs_t& vertices) override;
};

// Lovasz theta upper bound via MOSEK SDP, verified after early termination.
struct MosekThetaUpperBound : public CliqueUpperBound {
    // Optional solver knobs. Zero means to use the project default.
    int num_threads = 0;         // 0 = use MOSEK_THREAD_LIMIT
    int max_iters   = 0;         // 0 = no explicit limit

    int compute_impl(const Graph& G, const dbs_t& vertices) override;
    virtual ~MosekThetaUpperBound() = default;
};

// Strict vector-coloring upper bound via MOSEK SDP, verified after termination.
struct MosekVectorColorUpperBound : public CliqueUpperBound {
    int num_threads = 0;         // 0 = use MOSEK_THREAD_LIMIT
    int max_iters   = 0;         // 0 = no explicit limit

    int compute_impl(const Graph& G, const dbs_t& vertices) override;
    virtual ~MosekVectorColorUpperBound() = default;
};

// Adaptive SDP upper bound: sparse induced graphs use vector coloring, while
// dense induced graphs use Lovasz theta on the complement.
struct MosekSdpUpperBound : public CliqueUpperBound {
    int num_threads = 0;         // 0 = use MOSEK_THREAD_LIMIT
    int max_iters   = 0;         // 0 = no explicit limit
    double density_threshold = 0.5; // sparse -> vector coloring, dense -> Lovasz

    int compute_impl(const Graph& G, const dbs_t& vertices) override;
    virtual ~MosekSdpUpperBound() = default;
};
