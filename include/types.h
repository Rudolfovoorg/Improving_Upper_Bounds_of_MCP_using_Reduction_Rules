#pragma once

#include "bounds.h"
#include "base_types.h"

#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

// Support certificate attached to a vertex or edge during reductions. It stores
// a clique, the vertex set on which the upper bound was computed, and the bound
// object itself so cached recomputation data can be reused.
struct Support {
    Support() = default;
    Support(const dbs_t& support_clique,
            const dbs_t& support_vertices,
            std::unique_ptr<CliqueUpperBound> ub)
        : support_clique(support_clique),
          support_vertices(support_vertices),
          ub(std::move(ub)) {}

    dbs_t support_clique;
    dbs_t support_vertices;
    std::unique_ptr<CliqueUpperBound> ub;
};

// Edge supports are indexed by endpoint pair. The outer and inner keys are
// vertex ids; callers are responsible for using a consistent order.
using EdgeSupports =    std::unordered_map<
                            int,
                            std::unordered_map<
                                int, std::shared_ptr<Support>
                            >
                        >;

// Vertex supports are indexed directly by vertex id.
using VertexSupports =  std::vector<
                            std::shared_ptr<Support>
                        >;
