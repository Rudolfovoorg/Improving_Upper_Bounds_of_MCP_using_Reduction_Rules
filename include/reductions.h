#pragma once

#include "graph.h"
#include "types.h"

#include <deque> 
#include <unordered_map>
#include <vector>
#include <chrono>

// Describes how one vertex in a struction-reduced graph maps back to the graph
// before that struction step.
struct StructionNodeInfo {
    enum class Type { Original, Pair };
    Type type = Type::Original;
    int orig = -1;
    int first = -1;
    int second = -1;
};

// One struction step. mapping[new_id] describes the origin of each vertex in
// the reduced graph; pivot is the removed vertex.
struct StructionRecord {
    int pivot = -1;
    std::vector<StructionNodeInfo> mapping; // new node id -> original info
};


// Mutable work state for reduction rules. It owns verification queues, support
// certificates, and counters accumulated during one reduction pass.
struct State {
    // Delete copy and move constructors to avoid accidental passing by value.
    State() = default;
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    State(State&&) = delete;
    State& operator=(State&&) = delete;


    bool changed = false;
    int v_removed = 0;
    int e_removed = 0;
    std::deque<int> v_to_verify;
    std::deque<Edge> e_to_verify;
    // Queue-membership guards prevent repeated scheduling of the same item.
    std::vector<bool> v_in_queue;
    std::unordered_map<int, std::unordered_map<int, bool>> e_in_queue;
    // Cached support certificates used by support-aware reductions.
    VertexSupports v_supports;
    EdgeSupports e_supports;
    std::vector<int> lowerbound_clique;
    int max_core_upperbound = 0;

    // Controls whether verification queues behave as FIFO or LIFO.
    bool take_from_front = true;

    // Optional truss-core time limit state.
    std::chrono::steady_clock::time_point deadline;
    bool timeout_termination = false;
    long long tick = 0;
};

// Apply struction while the constructed graph stays within max_edges. The
// history records how to lift cliques from the reduced graph.
bool apply_struction(Graph& g, std::vector<StructionRecord>& history, int max_edges);
int reapply_struction(Graph& g, std::vector<StructionRecord>& history, int max_edges);

// Lift cliques through one struction record or through the full history.
std::vector<int> lift_clique(const std::vector<int>& clique, const StructionRecord& record);
std::vector<int> lift_clique_through_history(const std::vector<int>& clique,
                                                const std::vector<StructionRecord>& history);
