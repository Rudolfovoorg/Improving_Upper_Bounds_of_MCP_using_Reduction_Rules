#include "upper_bound_improvement.h"
#include "bounds.h"
#include "graph.h"
#include "output.h"
#include "reductions.h"
#include "tests.h"

#include <ctime>
#include <chrono>
#include <iostream>
#include <limits>
#include <optional>
#include <queue>
#include <vector>

#include <sstream>
#include <string>

// Truss-core upper-bound improvement without struction. The algorithm keeps a
// working reduced graph and searches for reductions that make the current upper
// bound certificate smaller; once lower and upper bounds coincide, the clique
// number is proven.
std::vector<int> clique_UB_tc(Graph& graph, Parameters& params) {
    auto start_time = std::chrono::system_clock::now();
    std::time_t start_time_t = std::chrono::system_clock::to_time_t(std::chrono::high_resolution_clock::now());
    output(start_time_string(start_time_t), OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********

    // Local copies track the best bounds found so far. graph_reduced is reset
    // from the original graph whenever the upper bound improves.
    int upperbound = params.upperbound, d = params.d;
    std::vector<int> lowerbound_clique = params.lowerbound_clique;
    bool new_copy = true;
    Graph graph_reduced;
    
    // Compute missing initial bounds on the full active graph.
    if (upperbound == -1){
        upperbound = params.ub_factory()->compute(graph, graph.get_vertices());
    }
    if (lowerbound_clique.size() == 0){
        lowerbound_clique = params.lb_factory()->compute(graph, graph.get_vertices());
    }

    while (true) {
        //*********** OUTPUT ***********
        auto dur = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start_time);
        output(format_string("-------------->Current upperbound is: %d at d: %d (lowerbound: %zu) %s",
                             upperbound, d, lowerbound_clique.size(),
                            duration_string(dur.count(), "at time").c_str()),
               OutputMode::CONSOLE_FILE,
               get_file_out());
        //*********** OUTPUT ***********
        
        // Equality proves optimality. A strict violation indicates an invalid
        // bound computation.
        if (upperbound <= lowerbound_clique.size()) {
            if(upperbound < lowerbound_clique.size()) throw std::runtime_error("Bug, upperbound cannot be smaller than lowerbound");
            break;
        }
        
        // Restart reductions from the original graph after every upper-bound
        // improvement; otherwise continue pruning the same reduced graph.
        if (new_copy) {
            graph_reduced = graph;
        }

        // kd_truss_core may store a clique found during reduction here.
        params.lowerbound_clique = std::vector<int>();

        // Apply the (k,d)-truss-core reduction for the current candidate bound.
        int next_upperbound = kd_truss_core(graph_reduced, upperbound-1, d, params);

        // Keep the best lower bound from either the lower-bound heuristic or a
        // clique discovered as a side effect of truss-core search.
        std::vector<int> reduced_lowerbound_clique = params.lb_factory()->compute(graph_reduced, graph_reduced.get_vertices());
        if(RUN_TESTS) {is_clique(graph, reduced_lowerbound_clique); is_clique(graph, params.lowerbound_clique);};
        if(params.lowerbound_clique.size() > reduced_lowerbound_clique.size()) {
            reduced_lowerbound_clique = params.lowerbound_clique;
        }
        if (reduced_lowerbound_clique.size() > lowerbound_clique.size()) {
            lowerbound_clique = reduced_lowerbound_clique;
        }

        // Recompute the upper bound after reduction. If it decreases, accept the
        // improved bound returned by kd_truss_core and restart from a fresh copy.
        int reduced_upperbound = params.ub_factory()->compute(graph_reduced, graph_reduced.get_vertices());
        if (reduced_upperbound < upperbound) {
            upperbound = next_upperbound;
            new_copy = true;
        }
        // If the bound did not improve, increase d and continue from the already
        // reduced graph.
        else {
            d++;
            new_copy = false;
            
            //*********** OUTPUT ***********
            output(format_string("==============> Incrementing d to %d\n", d),
                   OutputMode::CONSOLE_FILE,
                   get_file_out());
            //*********** OUTPUT ***********
        }
    }

    if (RUN_TESTS) test_tc_upperbounds_smaller_than_lowerbounds(graph, upperbound, d, params);

    //*********** OUTPUT ***********
    std::string clique_number_msg = format_string("Clique number: %d\n", upperbound);
    output(clique_number_msg, OutputMode::CONSOLE_FILE, get_file_out());
    if (lowerbound_clique.size() > 0) {
        std::string vertices_msg = format_string("Clique vertices (starting with 1): [%d", lowerbound_clique[0] + 1);
        for (size_t i = 1; i < lowerbound_clique.size(); ++i) {
            vertices_msg += format_string(", %d", lowerbound_clique[i] + 1);
        }
        vertices_msg += "]\n";
        output(vertices_msg, OutputMode::CONSOLE_FILE, get_file_out());
    }

    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    output(duration_string(duration.count(), "Execute time: "), OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********

    return lowerbound_clique;
}

// Struction-only upper-bound improvement. After h accepted structions,
// omega(original) = omega(reduced) + h, so reduced bounds can be shifted by h.
std::vector<int> clique_UB_struc(Graph& graph_org, Parameters& params) {
    const auto start_time = std::chrono::steady_clock::now();
    output(start_time_string(std::time(nullptr)), OutputMode::CONSOLE_FILE, get_file_out());

    if (graph_org.get_vertices().none()) {
        output("Clique number: 0\n", OutputMode::CONSOLE_FILE, get_file_out());
        const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start_time);
        output(duration_string(duration.count(), "Execute time: "), OutputMode::CONSOLE_FILE, get_file_out());
        return {};
    }

    int upperbound = params.upperbound;
    if (upperbound == -1) {
        upperbound = params.ub_factory()->compute(graph_org, graph_org.get_vertices());
    }
    std::vector<int> lowerbound_clique = params.lowerbound_clique;
    if (lowerbound_clique.empty()) {
        lowerbound_clique = params.lb_factory()->compute(graph_org, graph_org.get_vertices());
    }

    Graph graph_reduced = graph_org;
    std::vector<StructionRecord> history;
    int clique_reduced = 0;

    while (true) {
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start_time);
        output(format_string("================== lb: %zu ub: %d ================== %s",
                             lowerbound_clique.size(), upperbound,
                             duration_string(duration.count(), "at time").c_str()),
               OutputMode::CONSOLE_FILE, get_file_out());

        if (upperbound < static_cast<int>(lowerbound_clique.size())) {
            throw std::runtime_error("Bug, upperbound cannot be smaller than lowerbound");
        }

        // A nonempty input stays nonempty. An edgeless reduced graph therefore
        // has clique number one, even if its upper-bound function is not tight.
        if (graph_reduced.get_m_current() == 0) {
            upperbound = clique_reduced + 1;
            lowerbound_clique = lift_clique_through_history(
                {first_vertex(graph_reduced.get_vertices())}, history);
            break;
        }
        if (upperbound == static_cast<int>(lowerbound_clique.size())) {
            break;
        }

        const int reduced_upperbound = params.ub_factory()->compute(
            graph_reduced, graph_reduced.get_vertices());
        if (reduced_upperbound < upperbound - clique_reduced) {
            // Accept every decrease certified by this bound without resetting H.
            upperbound = reduced_upperbound + clique_reduced;
            duration = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start_time);
            output(format_string("================== lb: %zu ub: %d ================== %s",
                                 lowerbound_clique.size(), upperbound,
                                 duration_string(duration.count(), "at time").c_str()),
                   OutputMode::CONSOLE_FILE, get_file_out());
        }
        if (upperbound <= static_cast<int>(lowerbound_clique.size())) {
            if (upperbound < static_cast<int>(lowerbound_clique.size())) {
                throw std::runtime_error("Bug, upperbound cannot be smaller than lowerbound");
            }
            break;
        }

        output(format_string("[struction:start] n=%d m=%d clique_reduced=%d lb=%zu ub=%d\n",
                             graph_reduced.get_n_current(), graph_reduced.get_m_current(),
                             clique_reduced, lowerbound_clique.size(), upperbound),
               OutputMode::CONSOLE_FILE, get_file_out());

        const auto struction_start = std::chrono::steady_clock::now();
        const int applied_structions = reapply_struction(graph_reduced, history, -1);
        clique_reduced += applied_structions;
        const auto struction_duration = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - struction_start);

        output(format_string("[struction:end] n=%d m=%d clique_reduced=%d time_s=%.6g\n",
                             graph_reduced.get_n_current(), graph_reduced.get_m_current(),
                             clique_reduced, struction_duration.count() / 1000.0),
               OutputMode::CONSOLE_FILE, get_file_out());

        // Lower bounds found after struction must be lifted to the original graph.
        const std::vector<int> reduced_lowerbound_clique = params.lb_factory()->compute(
            graph_reduced, graph_reduced.get_vertices());
        if (static_cast<int>(reduced_lowerbound_clique.size()) + clique_reduced >
            static_cast<int>(lowerbound_clique.size())) {
            lowerbound_clique = lift_clique_through_history(reduced_lowerbound_clique, history);
        }
    }

    if (RUN_TESTS) {
        is_clique(graph_org, lowerbound_clique, "UB_struc: Lifted clique is not a clique in original graph.");
    }

    output(format_string("Clique number: %d\n", upperbound), OutputMode::CONSOLE_FILE, get_file_out());
    if (!lowerbound_clique.empty()) {
        std::string vertices_msg = format_string("Clique vertices (starting with 1): [%d", lowerbound_clique[0] + 1);
        for (size_t i = 1; i < lowerbound_clique.size(); ++i) {
            vertices_msg += format_string(", %d", lowerbound_clique[i] + 1);
        }
        vertices_msg += "]\n";
        output(vertices_msg, OutputMode::CONSOLE_FILE, get_file_out());
    }

    const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start_time);
    output(duration_string(duration.count(), "Execute time: "), OutputMode::CONSOLE_FILE, get_file_out());
    return lowerbound_clique;
}

// Truss-core upper-bound improvement with struction. Struction reduces the graph
// while recording how cliques in the reduced graph lift back to the original
// graph; clique_reduced counts the forced size increase from that lifting.
std::vector<int> clique_UB_tc_struc(Graph& graph_org, Parameters& params) {
    //*********** OUTPUT ***********
    auto start_time = std::chrono::system_clock::now();
    std::time_t start_time_t = std::chrono::system_clock::to_time_t(std::chrono::high_resolution_clock::now());
    output(start_time_string(start_time_t), OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********

    // upperbound and lowerbound_clique are always measured in the original graph.
    // graph_struc stores the graph after the first struction phase.
    int upperbound = params.upperbound, d = params.d, d_max = params.d;
    std::vector<int> lowerbound_clique = params.lowerbound_clique;
    bool new_copy = true;
    Graph graph_struc = graph_org, graph_reduced;
    std::vector<StructionRecord> first_history, history;
    int first_clique_reduced = 0, clique_reduced = 0;
    bool first_run = true;

    std::chrono::steady_clock::duration first_struction_time, struction_time;

    // Compute the initial upper bound before reductions if it was not provided.
    if (upperbound == -1){
        upperbound = params.ub_factory()->compute(graph_struc, graph_struc.get_vertices()) + first_clique_reduced;
    }
    
    //*********** OUTPUT ***********
    auto dur = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start_time);
    output(format_string("================== lb: %zu ub: %d ================== %s", lowerbound_clique.size(), upperbound, duration_string(dur.count(), "at time").c_str())
    , OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********
    //*********** OUTPUT ***********
    const int struction_n_before = graph_struc.get_n_current();
    const int struction_m_before = graph_struc.get_m_current();
    output(format_string("[struction:start] n=%d m=%d clique_reduced=%d lb=%zu ub=%d\n",
                        struction_n_before, struction_m_before, first_clique_reduced,
                        lowerbound_clique.size(), upperbound),
        OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********

    auto first_t0 = std::chrono::steady_clock::now();
    const int first_max_edges = graph_struc.get_m_current();
    // Initial struction is applied once up to the starting edge count. Each
    // successful struction step removes one clique vertex and appends lifting
    // information to first_history.
    first_clique_reduced += reapply_struction(graph_struc, first_history, first_max_edges);
    first_struction_time = std::chrono::steady_clock::now() - first_t0;
    auto first_struction_ms = std::chrono::duration_cast<std::chrono::milliseconds>(first_struction_time).count();

    using namespace std::chrono_literals;
    // Avoid a near-zero truss-core budget on very small graphs.
    if (first_struction_time < 5ms) first_struction_time = 5ms;
    struction_time = first_struction_time;

    //*********** OUTPUT ***********
    output(format_string("[struction:end] n=%d m=%d clique_reduced=%d time_s=%.6g\n",
                        graph_struc.get_n_current(), graph_struc.get_m_current(),
                        first_clique_reduced, first_struction_ms / 1000.0),
        OutputMode::CONSOLE_FILE, get_file_out());
    
    output("\n", OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********

    if (lowerbound_clique.size() == 0){
        // Lower-bound cliques computed after struction must be lifted to the
        // original graph before comparing them to the global upper bound.
        lowerbound_clique = params.lb_factory()->compute(graph_struc, graph_struc.get_vertices());
        lowerbound_clique = lift_clique_through_history(lowerbound_clique, first_history);
    }

    while (true) {
        // After each upper-bound improvement, restart from the graph obtained
        // after the initial struction phase.
        if (new_copy) {
            history = first_history;
            clique_reduced = first_clique_reduced;
            graph_reduced = graph_struc;
            first_run = true;
            struction_time = first_struction_time;

            //*********** OUTPUT ***********
            auto dur = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start_time);
            output(format_string("================== lb: %zu ub: %d ================== %s", lowerbound_clique.size(), upperbound, duration_string(dur.count(), "at time").c_str())
            , OutputMode::CONSOLE_FILE, get_file_out());
            //*********** OUTPUT ***********
        }

        // Bounds are both expressed in original graph coordinates here.
        if (upperbound <= lowerbound_clique.size()) {
            break;
        }

        // Reset per-iteration lower-bound storage populated by reductions.
        std::vector<int> reduced_lowerbound_clique;
        params.lowerbound_clique = std::vector<int>();
        
        if(!first_run) {
            //*********** OUTPUT ***********
            const int struction_n_before = graph_reduced.get_n_current();
            const int struction_m_before = graph_reduced.get_m_current();
            output(format_string("[struction:start] n=%d m=%d clique_reduced=%d lb=%zu ub=%d\n",
                                struction_n_before, struction_m_before, clique_reduced,
                                lowerbound_clique.size(), upperbound),
                OutputMode::CONSOLE_FILE, get_file_out());
            //*********** OUTPUT ***********

            // Apply another struction phase on the current reduced graph and
            // record its cost for the next truss-core budget.
            auto t0 = std::chrono::steady_clock::now();
            int applied_structions = reapply_struction(graph_reduced, history, -1);
            struction_time = std::chrono::steady_clock::now() - t0;
            auto struction_ms = std::chrono::duration_cast<std::chrono::milliseconds>(struction_time).count();
            
            clique_reduced += applied_structions;

            //*********** OUTPUT ***********
            output(format_string("[struction:end] n=%d m=%d clique_reduced=%d time_s=%.6g\n",
                                graph_reduced.get_n_current(), graph_reduced.get_m_current(),
                                clique_reduced, struction_ms / 1000.0),
                OutputMode::CONSOLE_FILE, get_file_out());
            
            output("\n", OutputMode::CONSOLE_FILE, get_file_out());
            //*********** OUTPUT ***********

            // Avoid a near-zero truss-core budget on very small graphs.
            using namespace std::chrono_literals;
            if (struction_time < 5ms) struction_time = 5ms;
        }
        else {
            first_run = false;
        }

        // Try increasing truss-core depth d until the reduced upper bound
        // improves, the time budget is exhausted, or d is no longer meaningful.
        int d = 0;
        bool time_out = false;
        int reduced_upperbound = graph_reduced.get_n_current();
        int upperbound_next;
        while (true) {
            
            //*********** OUTPUT ***********
            const int truss_n_before = graph_reduced.get_n_current();
            const int truss_m_before = graph_reduced.get_m_current();
            //*********** OUTPUT ***********
            
            // Truss-core receives the residual target after accounting for
            // clique vertices already removed by struction.
            std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + struction_time;
            upperbound_next = kd_truss_core(graph_reduced, upperbound-clique_reduced-1, d, params);
            if(std::chrono::steady_clock::now() >= deadline || params.truss_core_time_out) time_out = true;

            //*********** OUTPUT ***********
            output(format_string("[truss] d=%d n=%d m=%d\n",
                                 d, graph_reduced.get_n_current(), graph_reduced.get_m_current()),
                   OutputMode::CONSOLE_FILE, get_file_out());
            //*********** OUTPUT ***********
            d++;
            reduced_upperbound = params.ub_factory()->compute(graph_reduced, graph_reduced.get_vertices());
            if (reduced_upperbound < upperbound-clique_reduced) {
                // Convert the residual bound back to the original graph by
                // adding the struction contribution.
                upperbound = upperbound_next+clique_reduced;
                new_copy = true;
                break;
            } else if (time_out || d+1 > upperbound-clique_reduced-1) {
                new_copy = false;
                break;
            }
            //if(graph_reduced.get_n_current() <= 0) break;
        }
        //*********** OUTPUT ***********
        output("\n", OutputMode::CONSOLE_FILE, get_file_out());
        //*********** OUTPUT ***********
        if(RUN_TESTS) {
            std::vector<int> lifted_clique = lift_clique_through_history(reduced_lowerbound_clique, history);
            if (lifted_clique.size() != reduced_lowerbound_clique.size() + clique_reduced) {
                throw std::runtime_error("UB_tc_struc: Lifted clique is not appropriate size.");
            }
            is_clique(graph_org, lift_clique_through_history(reduced_lowerbound_clique, history), "UB_tc_struc: Lifted clique is not a clique in original graph.");
        }

        // Compare the heuristic lower bound with any clique found by truss-core,
        // then lift the best reduced clique through all struction steps.
        reduced_lowerbound_clique = params.lb_factory()->compute(graph_reduced, graph_reduced.get_vertices());
        if(params.lowerbound_clique.size() > reduced_lowerbound_clique.size()) {
            reduced_lowerbound_clique = params.lowerbound_clique;
        }
        if (reduced_lowerbound_clique.size() + clique_reduced > lowerbound_clique.size()) {
            lowerbound_clique = lift_clique_through_history(reduced_lowerbound_clique, history);
        }
        

    }

    //*********** OUTPUT ***********
    std::string clique_number_msg = format_string("Clique number: %d\n", upperbound);
    output(clique_number_msg, OutputMode::CONSOLE_FILE, get_file_out());
    if (lowerbound_clique.size() > 0) {
        std::string vertices_msg = format_string("Clique vertices (starting with 1): [%d", lowerbound_clique[0] + 1);
        for (size_t i = 1; i < lowerbound_clique.size(); ++i) {
            vertices_msg += format_string(", %d", lowerbound_clique[i] + 1);
        }
        vertices_msg += "]\n";
        output(vertices_msg, OutputMode::CONSOLE_FILE, get_file_out());
    }

    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    output(duration_string(duration.count(), "Execute time: "), OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********

    return lowerbound_clique;
}
