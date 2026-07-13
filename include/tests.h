#pragma once

#include "upper_bound_improvement.h"
#include "reductions.h"

#include <string>
#include <vector>

// Debug and regression checks used when RUN_TESTS is enabled.
bool is_clique(const Graph& graph, const std::vector<int>& vertices, std::string message = "");
// Verify that vertex reductions preserve the current lower/upper-bound logic.
void test_vertex_invariant(Graph& graph, int k, State& st, const Parameters& params);
// Verify that edge reductions preserve the current lower/upper-bound logic.
void test_edge_invariant(Graph& graph, int k_minus_d, State& st, const Parameters& params);
// Check that the truss-core loop never proves an upper bound below a known
// clique lower bound.
void test_tc_upperbounds_smaller_than_lowerbounds(Graph& graph, int init_upperbound, int d, Parameters& params);
// Exercise clique lifting through struction records.
void test_structions(Graph& graph);
// Randomized smoke test over generated graphs.
bool apply_test_on_random_graphs();
