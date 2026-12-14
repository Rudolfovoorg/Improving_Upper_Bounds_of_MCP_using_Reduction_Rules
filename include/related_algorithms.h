#pragma once

#include "upper_bound_improvement.h"

// These algorithms read the active graph without changing it. All upper bounds
// are evaluated through params.ub_factory on induced vertex sets. The best
// global upper bound is written to params.upperbound, including during a run.
// The returned vector is the supplied or discovered lower-bound clique; a
// supplied size-only lower bound has the same meaning as in the paper runner.

// Gendron, Hertz and St-Louis (2008), DOI: 10.1016/j.disopt.2008.01.001.
// Eliminate a vertex with minimum CLOSED-neighborhood upper bound.
std::vector<int> clique_UB_sea(Graph& graph, Parameters& params);

// Curzi, Hertz and Lari (2012), GERAD report G-2012-80, Section 3.
// Save closed neighborhoods until the residual graph is a clique, then apply
// SEA to the saved subgraphs in nonincreasing order of their bounds.
std::vector<int> clique_UB_rsea(Graph& graph, Parameters& params);

// Szabo and Zavalnij (2021), DOI: 10.31449/inf.v45i2.3107, Section 3.
// Batch-delete vertices tied at the minimum OPEN-neighborhood upper bound and
// vertices covered by the recorded deletion threshold. Neighborhood bounds
// are increased by one when bounding the original graph.
std::vector<int> clique_UB_discarding(Graph& graph, Parameters& params);
