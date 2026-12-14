#pragma once

#include "graph.h"
#include "bounds.h"
#include "types.h"
#include "config.h"
#include "output.h"

#include <chrono>
#include <queue>
#include <string>

// Shared configuration and mutable progress state for the upper-bound
// improvement algorithms. Bound factories create fresh bound objects when a
// reduction pass needs an independent cache.
struct Parameters {
    // Delete copy and move constructors to avoid accidental passing by value.
    Parameters(const Parameters&) = delete;
    Parameters& operator=(const Parameters&) = delete;
    Parameters(Parameters&&) = delete;
    Parameters& operator=(Parameters&&) = delete;

    Parameters () :
        ub_factory([]() { return std::make_unique<CliqueUpperBound>(); }),
        lb_factory([]() { return std::make_unique<CliqueLowerBound>(); }) {}

    Parameters (UBFactory ub_factory, LBFactory lb_factory) : 
        ub_factory(ub_factory), lb_factory(lb_factory) {}

    Parameters (UBFactory ub_factory, LBFactory lb_factory, int upperbound, int lowerbound, int d, std::string output_file) : 
        ub_factory(ub_factory), lb_factory(lb_factory), upperbound(upperbound), d(d), output_file(output_file) {}

    bool upperbound_edge_sensitive = true; // For testing purposes only
    // Initial or current global upper bound. A value of -1 means "compute it".
    int upperbound = -1, d = 0;

    // Timing information reported by kd_truss_core when the optional time limit
    // is enabled.
    double truss_core_duration = -1.0;
    bool truss_core_time_out = false;

    // Best clique found so far and output destination for experiment logs.
    std::vector<int> lowerbound_clique;
    std::string output_file;

    UBFactory ub_factory;
    LBFactory lb_factory;
};

// Truss-core based upper-bound improvement without struction.
std::vector<int> clique_UB_tc(Graph& graph, Parameters& params);
// Struction-only upper-bound improvement with clique lifting.
std::vector<int> clique_UB_struc(Graph& graph, Parameters& params);
// Truss-core based upper-bound improvement with struction and clique lifting.
std::vector<int> clique_UB_tc_struc(Graph& graph, Parameters& params);

// Applies the (k,d)-truss-core reduction and returns the next candidate upper
// bound for the surrounding improvement loop.
int kd_truss_core(Graph& graph, int k, int d, Parameters& params);
