#include "reductions.h"
#include "upper_bound_improvement.h"
#include "output.h"
#include "tests.h"

#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>

namespace {
// File-local helpers for struction. For a pivot p, struction partitions the
// graph into A=N(p), B=V - (N(p) union {p}), and pair vertices C from edges in B.
struct StructionBuild {
    // Fully materialized reduced graph for the chosen pivot.
    Graph graph;
    // Mapping needed to lift a reduced clique back through this struction step.
    StructionRecord record;
    // Reduced graph size metrics used when comparing pivots.
    int vertex_count = 0;
    int edge_count = 0;
    // False when construction stopped early because the edge limit was exceeded.
    bool feasible = true;
};

struct StructionCount {
    // Count-only summary used to rank pivots without building every graph.
    int vertex_count = 0;
    int edge_count = 0;
    // False when counting stopped early because the edge limit was exceeded.
    bool feasible = true;
};

StructionCount count_struction(const Graph& g, int pivot, int edge_limit) {
    // Work only with active vertices. A consists of the pivot neighbors and
    // stays as original vertices in the reduced graph.
    const dbs_t& Np = g.get_neighborhood(pivot);
    const dbs_t& verts = g.get_vertices();

    std::vector<int> A_list;
    A_list.reserve(static_cast<std::size_t>(Np.count()));
    for (int v = first_vertex(Np); v != npos_vertex(); v = next_vertex(Np, v)) {
        if (g.has_vertex(v)) {
            A_list.push_back(v);
        }
    }
    std::sort(A_list.begin(), A_list.end());

    StructionCount result;
    // Count edges lazily and stop as soon as this pivot cannot improve the
    // current best or violates max_edges.
    auto add_edge_count = [&](int inc = 1) -> bool {
        result.edge_count += inc;
        if (edge_limit >= 0 && result.edge_count > edge_limit) {
            result.feasible = false;
            return false;
        }
        return true;
    };

    const int nA = static_cast<int>(A_list.size());
    // Edges inside A are copied directly to the reduced graph.
    for (int i = 0; i < nA; ++i) {
        for (int j = i + 1; j < nA; ++j) {
            if (g.has_edge(A_list[i], A_list[j])) {
                if (!add_edge_count()) {
                    return result;
                }
            }
        }
    }

    // B contains vertices not adjacent to the pivot. Each edge in G[B] becomes
    // one pair vertex in C.
    dbs_t B = verts;
    B.reset(pivot);
    B &= ~Np;
    std::vector<int> B_list;
    B_list.reserve(static_cast<std::size_t>(B.count()));
    for (int v = first_vertex(B); v != npos_vertex(); v = next_vertex(B, v)) {
        B_list.push_back(v);
    }

    struct Pair {
        int first;
        int second;
    };

    std::vector<Pair> C_list;
    for (int b_alpha : B_list) {
        const dbs_t& Nb = g.get_neighborhood(b_alpha);
        for (int b_beta = first_vertex(Nb); b_beta != npos_vertex(); b_beta = next_vertex(Nb, b_beta)) {
            if (!B.test(b_beta)) continue;
            if (b_beta <= b_alpha) continue;
            C_list.push_back(Pair{b_alpha, b_beta});
        }
    }

    const int nC = static_cast<int>(C_list.size());
    // The reduced graph has one node for each A vertex and one node for each
    // B-edge pair.
    result.vertex_count = nA + nC;

    // Pair vertices can be adjacent only within groups sharing the same first
    // endpoint; grouping avoids checking all C^2 pairs.
    std::unordered_map<int, std::vector<int>> by_first;
    by_first.reserve(B_list.size() * 2 + 1);
    for (const auto& p : C_list) {
        by_first[p.first].push_back(p.second);
    }

    // C-C edges correspond to adjacent second endpoints in the original graph.
    for (auto& [first, items] : by_first) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            for (std::size_t j = i + 1; j < items.size(); ++j) {
                if (g.has_edge(items[i], items[j])) {
                    if (!add_edge_count()) {
                        return result;
                    }
                }
            }
        }
    }

    // A-C edges require the A vertex to be adjacent to both endpoints of the
    // pair represented by C.
    for (const auto& p : C_list) {
        for (int ai = 0; ai < nA; ++ai) {
            int a_orig = A_list[static_cast<std::size_t>(ai)];
            if (g.has_edge(a_orig, p.first) && g.has_edge(a_orig, p.second)) {
                if (!add_edge_count()) {
                    return result;
                }
            }
        }
    }

    return result;
}

StructionBuild build_struction(const Graph& g, int pivot, int edge_limit) {
    // Materialize the same reduced graph counted by count_struction().
    const dbs_t& Np = g.get_neighborhood(pivot);
    const dbs_t& verts = g.get_vertices();

    // A = neighbors of pivot, kept as original vertices.
    std::vector<int> A_list;
    A_list.reserve(static_cast<std::size_t>(Np.count()));
    for (int v = first_vertex(Np); v != npos_vertex(); v = next_vertex(Np, v)) {
        if (g.has_vertex(v)) {
            A_list.push_back(v);
        }
    }
    std::sort(A_list.begin(), A_list.end());

    // B = vertices excluding pivot and its neighborhood.
    dbs_t B = verts;
    B.reset(pivot);
    B &= ~Np;
    std::vector<int> B_list;
    B_list.reserve(static_cast<std::size_t>(B.count()));
    for (int v = first_vertex(B); v != npos_vertex(); v = next_vertex(B, v)) {
        B_list.push_back(v);
    }

    struct Pair {
        int first;
        int second;
    };

    // C = edges inside B; each edge becomes a new pair vertex.
    std::vector<Pair> C_list;
    for (int b_alpha : B_list) {
        const dbs_t& Nb = g.get_neighborhood(b_alpha);
        for (int b_beta = first_vertex(Nb); b_beta != npos_vertex(); b_beta = next_vertex(Nb, b_beta)) {
            if (!B.test(b_beta)) continue;
            if (b_beta <= b_alpha) continue;
            C_list.push_back(Pair{b_alpha, b_beta});
        }
    }

    int nA = static_cast<int>(A_list.size());
    int nC = static_cast<int>(C_list.size());
    int nNew = nA + nC;

    // Initialize the reduced graph with all new vertices.
    Graph g2(nNew, nNew * (nNew - 1) / 2);
    for (int i = 0; i < nNew; ++i) {
        g2.add_vertex(i);
    }

    // Record how each reduced node lifts back to original graph vertices.
    StructionRecord record;
    record.pivot = pivot;
    record.mapping.resize(static_cast<std::size_t>(nNew));

    for (int i = 0; i < nA; ++i) {
        // A nodes correspond to original neighbors.
        record.mapping[static_cast<std::size_t>(i)] = StructionNodeInfo{StructionNodeInfo::Type::Original, A_list[i], -1, -1};
    }

    for (int idx = 0; idx < nC; ++idx) {
        const auto& p = C_list[static_cast<std::size_t>(idx)];
        int new_id = nA + idx;
        // C nodes correspond to pairs (b_alpha, b_beta).
        record.mapping[static_cast<std::size_t>(new_id)] =
            StructionNodeInfo{StructionNodeInfo::Type::Pair, -1, p.first, p.second};
    }

    // Add edges while respecting an optional edge limit. This is a safety check;
    // candidate selection should already have excluded over-limit pivots.
    auto add_edge_limited = [&](int u, int v) -> bool {
        g2.add_edge(u, v);
        if (edge_limit >= 0 && g2.get_m_current() > edge_limit) {
            return false;
        }
        return true;
    };

    // Add edges among A nodes that are adjacent in the original graph.
    for (int i = 0; i < nA; ++i) {
        for (int j = i + 1; j < nA; ++j) {
            if (g.has_edge(A_list[i], A_list[j])) {
                if (!add_edge_limited(i, j)) {
                    return StructionBuild{Graph(), StructionRecord(), nNew, g2.get_m_current(), false};
                }
            }
        }
    }

    // Group pairs by first endpoint to add C-C edges efficiently.
    std::unordered_map<int, std::vector<std::pair<int, int>>> by_first;
    by_first.reserve(B_list.size() * 2 + 1);
    for (int idx = 0; idx < nC; ++idx) {
        const auto& p = C_list[static_cast<std::size_t>(idx)];
        int new_id = nA + idx;
        by_first[p.first].push_back({p.second, new_id});
    }

    // Add edges between C nodes that share the same first endpoint and whose second endpoints are adjacent.
    for (auto& [first, items] : by_first) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            for (std::size_t j = i + 1; j < items.size(); ++j) {
                if (g.has_edge(items[i].first, items[j].first)) {
                    if (!add_edge_limited(items[i].second, items[j].second)) {
                        return StructionBuild{Graph(), StructionRecord(), nNew, g2.get_m_current(), false};
                    }
                }
            }
        }
    }

    // Add edges between A nodes and C nodes when A connects to both endpoints of the pair.
    for (int idx = 0; idx < nC; ++idx) {
        const auto& p = C_list[static_cast<std::size_t>(idx)];
        int c_id = nA + idx;
        for (int ai = 0; ai < nA; ++ai) {
            int a_orig = A_list[static_cast<std::size_t>(ai)];
            if (g.has_edge(a_orig, p.first) && g.has_edge(a_orig, p.second)) {
                if (!add_edge_limited(ai, c_id)) {
                    return StructionBuild{Graph(), StructionRecord(), nNew, g2.get_m_current(), false};
                }
            }
        }
    }

    // Finalize and report edge count.
    StructionBuild result{std::move(g2), std::move(record), nNew, 0, true};
    result.edge_count = result.graph.get_m_current();
    return result;
}
} // namespace

bool apply_struction(Graph& g, std::vector<StructionRecord>& history, int max_edges) {
    //*********** OUTPUT ***********
    auto start_time = std::chrono::system_clock::now();
    std::time_t start_time_t = std::chrono::system_clock::to_time_t(std::chrono::high_resolution_clock::now());
    output(start_time_string(start_time_t), OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********

    const dbs_t& verts = g.get_vertices();
    if (verts.none()) return false;

    const bool use_max_edges = max_edges >= 0;
    bool has_best = false;
    int best_pivot = -1;
    int best_edge_count = 0;
    int best_vertex_count = 0;

    const std::size_t total = verts.count();
    std::size_t processed = 0;
    const std::size_t step = std::max<std::size_t>(1, total / 200);
    bool printed = false;

    for (int pivot = first_vertex(verts); pivot != npos_vertex(); pivot = next_vertex(verts, pivot)) {
        // Progress reporting for large pivot scans.
        ++processed;
        if ((processed % step) == 0 || processed == total) {
            double pct = (processed * 100.0) / static_cast<double>(total);
            output(format_string("\r[struction] progress=%.2f%%", pct), OutputMode::CONSOLE);
            std::cout.flush();
            printed = true;
        }
        // Once a best pivot is known, counting can stop as soon as another
        // pivot exceeds that edge count.
        int edge_limit = use_max_edges ? max_edges : -1;
        if (has_best) {
            edge_limit = best_edge_count;
        }
        // Count-only evaluation avoids materializing a reduced graph for every pivot.
        StructionCount candidate = count_struction(g, pivot, edge_limit);
        if (!candidate.feasible) {
            continue;
        }
        // Prefer the pivot with the fewest reduced edges; use vertex count as a
        // deterministic tie-breaker.
        if (!has_best ||
            candidate.edge_count < best_edge_count ||
            (candidate.edge_count == best_edge_count && candidate.vertex_count < best_vertex_count)) {
            has_best = true;
            best_pivot = pivot;
            best_edge_count = candidate.edge_count;
            best_vertex_count = candidate.vertex_count;
        }
    }

    if (printed) {
        output("\n", OutputMode::CONSOLE);
    }

    // No feasible candidate, or no candidate satisfying max_edges.
    if (!has_best) return false;
    if (use_max_edges && best_edge_count > max_edges) return false;

    // Build the reduced graph only for the best pivot.
    int build_limit = use_max_edges ? max_edges : -1;
    StructionBuild best = build_struction(g, best_pivot, build_limit);
    if (!best.feasible) return false;
    // Commit the reduction and store mapping for lifting.
    g = std::move(best.graph);
    history.push_back(std::move(best.record));
    return true;
}

int reapply_struction(Graph& g, std::vector<StructionRecord>& history, int max_edges) {
    int clique_reduced = 0;

    if (max_edges < 0) {
        max_edges = g.get_m_current();

        // With no external edge bound, apply one struction step unconditionally
        // and use its starting edge count as the bound for subsequent steps.
        if (!apply_struction(g, history, -1)) {
            return clique_reduced;
        }
        ++clique_reduced;
    }

    // Continue only while struction keeps the graph within the edge budget.
    while (g.get_m_current() > 0 && g.get_m_current() <= max_edges) {
        if (!apply_struction(g, history, max_edges)) {
            break;
        }
        ++clique_reduced;
    }
    return clique_reduced;
}

std::vector<int> lift_clique(const std::vector<int>& clique, const StructionRecord& record) {
    // Lift one struction step. This implementation adds exactly one original
    // vertex: either the pivot or the first endpoint recorded by a pair node.
    std::vector<int> result;
    result.reserve(clique.size() + 1);

    bool has_pair = false;
    int first = -1;

    for (int v : clique) {
        // Skip invalid ids defensively.
        if (v < 0 || static_cast<std::size_t>(v) >= record.mapping.size()) continue;
        const auto& info = record.mapping[static_cast<std::size_t>(v)];
        if (info.type == StructionNodeInfo::Type::Original) {
            // Original node maps directly back.
            result.push_back(info.orig);
        } else {
            // Pair node contributes its second endpoint; the first endpoint is
            // added once after all reduced clique vertices are processed.
            if (!has_pair) {
                first = info.first;
                has_pair = true;
            }
            result.push_back(info.second);
        }
    }

    // If any pair node was used, add its first endpoint; otherwise add the pivot.
    if (has_pair) {
        result.push_back(first);
    } else {
        result.push_back(record.pivot);
    }

    return result;
}

std::vector<int> lift_clique_through_history(const std::vector<int>& clique,
                                                const std::vector<StructionRecord>& history) {
    // Lift through all struction steps in reverse order.
    std::vector<int> current = clique;
    for (auto it = history.rbegin(); it != history.rend(); ++it) {
        current = lift_clique(current, *it);
    }
    return current;
}

namespace {

// A support certificate stores a clique seed, the vertices that can extend it,
// and an upper bound on that extension set. If still valid after reductions, it
// avoids recomputing the same local bound from scratch.
bool check_support(Graph& graph, std::shared_ptr<Support>& support, int threshold) {
    if (!USE_SUPPORT) return false;

    if (support != nullptr) {
        auto& ub = support->ub;
        if (ub->current_ub < threshold || ub->current_ub == -1) {
            support = nullptr;
            return false;
        }

        const dbs_t& clique = support->support_clique;
        dbs_t new_support_vertices(clique.size(), true);
        // Rebuild the common neighborhood of the stored clique in the current
        // graph. If a clique vertex was removed, the support is invalid.
        for (int next_v = first_vertex(clique); next_v != npos_vertex(); next_v = next_vertex(clique, next_v)) {
            if(!new_support_vertices.test(next_v)){
                ub->current_ub = -1;
                support = nullptr;
                return false;
            }
            new_support_vertices = new_support_vertices & graph.get_neighborhood(next_v);
        }

        // Recompute the bound only on the updated extension set.
        support->ub->recompute(graph, new_support_vertices);
        support->support_vertices = std::move(new_support_vertices);
        if (ub->current_ub < threshold) {
            support = nullptr;
            return false;
        }
        
        return true;
    }
    return false;
}

void set_support(Graph& graph, std::shared_ptr<Support>& current_support, const std::shared_ptr<Support>& new_support) {
    if (!USE_SUPPORT) return;
    if(current_support == nullptr) {
        current_support = new_support;
    }
    else {
        int new_ub = new_support->ub->current_ub;
        int old_ub = current_support->ub->current_ub;
        // Keep the stronger support certificate for future checks.
        if(new_ub < old_ub) {
            current_support = new_support;
        }
    }
}

// Search for a clique of size d+2 containing edge. Return true when such a
// support clique is found or the timed search must stop; return false when the
// edge cannot satisfy the required support condition and should be removed.
bool kd_truss_core_bnb(Graph& graph, State& st, Edge edge, int k, int d, int depth, std::vector<int>& prev_vertices, dbs_t common_vertices, std::unique_ptr<CliqueUpperBound>& ub, Parameters& params) {
    // The remaining common neighborhood cannot complete the required clique.
    if (ub->current_ub < k-depth) {
        return false;
    }

    // Reaching depth d proves a support clique for the original edge.
    if (depth >= d) {
        // Store the found clique as a lower-bound side effect.
        prev_vertices[0] = edge.v1;
        prev_vertices[depth+1] = edge.v2;
        if (st.lowerbound_clique.size() < d+2) {
            st.lowerbound_clique = prev_vertices;
        }

        dbs_t clique(common_vertices.size());
        for(int v : prev_vertices){
            clique.set(v);
        }
        // The same clique supports every edge inside it.
        std::shared_ptr<Support> new_support_ptr = std::make_shared<Support>(clique, common_vertices, std::move(ub));
        for(int i = 0; i < prev_vertices.size(); i++) {
            for(int j = i+1; j < prev_vertices.size(); j++) {
                int u = std::min(prev_vertices[i], prev_vertices[j]), v = std::max(prev_vertices[i], prev_vertices[j]);
                if(!graph.has_edge(u, v)) throw std::runtime_error("Error in edge_set_support: Edge between Clique vertices does not exist.");
                
                set_support(graph, st.e_supports[u][v], new_support_ptr);
            }
        }
        return true;
    }


    bool condition = false;
    for (int next_v = first_vertex(common_vertices); next_v != npos_vertex(); next_v = next_vertex(common_vertices, next_v)) {
        // Use increasing vertex order to avoid enumerating the same clique in
        // different permutations.
        if (prev_vertices[depth] < next_v) {
            prev_vertices[depth+1] = next_v;
            dbs_t next_common_vertices = common_vertices & graph.get_neighborhood(next_v);
            ub->compute(graph, next_common_vertices);
            condition = kd_truss_core_bnb(graph, st, edge, k, d, depth+1, prev_vertices, next_common_vertices, ub, params);
        }
        // A single support clique is enough for this edge.
        if (condition)
            return true;
    }
    return condition;

    
}

}

int kd_truss_core(Graph& graph, int k, int d, Parameters& params) {
    //*********** OUTPUT ***********
    if(!USE_SUPPORT) std::cout << "Not using SUPPORT!" << std::endl;
    if(RUN_TESTS) std::cout << "RUN_TESTS is enabled!" << std::endl;
    auto start_time = std::chrono::system_clock::now();
    std::time_t start_time_t = std::chrono::system_clock::to_time_t(start_time);
    output(start_time_string(start_time_t), OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********
    
    // Input checking.
    if (k < 0) throw std::runtime_error("k must be at least 0");
    if (k > 1 && k-1 < d) throw std::runtime_error("For d it must hold d+1 <= k");
    
    // Queues contain vertices and edges whose support certificates may be stale.
    State st;
    st.v_in_queue.resize(graph.get_n_max(), false);
    st.v_supports.resize(graph.get_n_max(), nullptr);
    const int v_width = static_cast<int>(std::to_string(graph.get_n_current()).size());
    const int e_width = static_cast<int>(std::to_string(graph.get_m_current()).size());

    // Degeneracy order improves reduction order; the final clique is mapped
    // back before returning.
    std::vector<int> to_initial_order_mapping = graph.degeneracy_order();
    const dbs_t& vertices = graph.get_vertices();
    if(graph.get_n_current() > 0) st.lowerbound_clique = std::vector<int>{ first_vertex(vertices) };
    for (int vertex = first_vertex(vertices); vertex != npos_vertex(); vertex = next_vertex(vertices, vertex)) {
        st.v_to_verify.push_front(vertex);
        st.v_in_queue[vertex] = true;
    }

    // First enforce the vertex condition: if N(v) cannot contain a clique of
    // size k, then v cannot belong to a clique of size k+1 and is removed.
    while (!st.v_to_verify.empty() && k > 0) {
        if (RUN_TESTS) {test_vertex_invariant(graph, k, st, params);}
        //*********** OUTPUT ***********
        output(format_string("\r1Vertex queue/removed: %*zu/%*d - Edge queue/removed: %*zu/%*d          ",
                             v_width, st.v_to_verify.size(), v_width, st.v_removed,
                             e_width, st.e_to_verify.size(), e_width, st.e_removed),
               OutputMode::CONSOLE);
        std::cout.flush();
        //*********** OUTPUT ***********

        // Get vertex from the queue
        int vertex = st.v_to_verify.back();
        st.v_to_verify.pop_back();
        st.v_in_queue[vertex] = false;
        
        // Skip vertices with a still-valid support certificate.
        bool result = check_support(graph, st.v_supports[vertex], k);
        if (!result) {
            // Compute an upper bound on the neighborhood to decide whether the
            // vertex can still be supported.
            const dbs_t neighbors = graph.get_neighborhood(vertex);
            std::unique_ptr<CliqueUpperBound> ub = params.ub_factory();
            ub->compute(graph, neighbors);
            // If no k-clique can exist in N(v), remove v and recheck its
            // neighbors because their neighborhoods just changed.
            if (ub->current_ub < k) {
                st.e_removed += graph.get_vertex_degree(vertex);
                graph.remove_vertex(vertex);
                st.v_removed++;
                for (int nbr = first_vertex(neighbors); nbr != npos_vertex(); nbr = next_vertex(neighbors, nbr)) {
                    if (!st.v_in_queue[nbr]) {
                        st.v_to_verify.push_back(nbr);
                        st.v_in_queue[nbr] = true;
                    }
                }
                if(K_CORE_DEGUB_LOG) {
                    extern int open(const char*, int, ...) __asm__("open");
                    extern long write(int, const void*, unsigned long) __asm__("write");
                    extern int close(int) __asm__("close");
                    const double elapsed_seconds = std::chrono::duration<double>(
                        std::chrono::system_clock::now() - start_time).count();
                    const std::string log_line = format_string("Removed vertex #%d, upper bound: %d, elapsed: %.6f s\n",
                                                               vertex, ub->current_ub, elapsed_seconds);
                    int log_fd = open("k_core_degub_log.txt", 1089, 0666);
                    if (log_fd != -1) {
                        write(log_fd, log_line.c_str(), log_line.size());
                        close(log_fd);
                    }
                }
            } else {
                // The vertex has a support certificate for the current threshold.
                dbs_t clique(vertices.size());
                clique.set(vertex);
                std::shared_ptr<Support> new_support = std::make_shared<Support>(clique, neighbors, std::move(ub));
                set_support(graph, st.v_supports[vertex], new_support);
                if(K_CORE_DEGUB_LOG) {
                    extern int open(const char*, int, ...) __asm__("open");
                    extern long write(int, const void*, unsigned long) __asm__("write");
                    extern int close(int) __asm__("close");
                    const double elapsed_seconds = std::chrono::duration<double>(
                        std::chrono::system_clock::now() - start_time).count();
                    const std::string log_line = format_string("Did not remove vertex #%d, upper bound: %d, elapsed: %.6f s\n",
                                                               vertex, new_support->ub->current_ub, elapsed_seconds);
                    int log_fd = open("k_core_degub_log.txt", 1089, 0666);
                    if (log_fd != -1) {
                        write(log_fd, log_line.c_str(), log_line.size());
                        close(log_fd);
                    }
                }
            }
        }
    }

    // Check edges with smaller common-neighborhood counts first. This is not
    // required for correctness, but it often exposes reductions earlier.
    const auto& edges = graph.get_sorted_edges();
    for (auto [v1, v2] : edges) {
        st.e_to_verify.push_front(Edge(v1, v2));
        st.e_in_queue[v1][v2] = true;
    }

    if(edges.size() > 0) st.lowerbound_clique = std::vector<int>{ edges[0].v1, edges[0].v2 };
    
    // For k > 1, enforce the edge support condition.
    while(!st.e_to_verify.empty() && k > 1){
        // Edge loop: remove edges that do not have a supporting clique found by
        // the bounded search.
        while (!st.e_to_verify.empty()) {
            if (RUN_TESTS) {test_edge_invariant(graph, k-1-d, st, params); test_vertex_invariant(graph, k, st, params);}
            //*********** OUTPUT ***********
            output(format_string("\r2Vertex queue/removed: %*zu/%*d - Edge queue/removed: %*zu/%*d          ",
                                v_width, st.v_to_verify.size(), v_width, st.v_removed,
                                e_width, st.e_to_verify.size(), e_width, st.e_removed),
                OutputMode::CONSOLE);
            std::cout.flush();
            //*********** OUTPUT ***********

            // Get edge from the queue
            Edge edge;
            edge = st.e_to_verify.back(); st.e_to_verify.pop_back();

            st.e_in_queue[edge.v1][edge.v2] = false;

            // Skip deleted edges and edges with still-valid support.
            if (graph.has_edge(edge.v1, edge.v2) && !check_support(graph, st.e_supports[edge.v1][edge.v2], k-1-d)) {
                // Search only inside the common neighborhood of the edge endpoints.
                std::vector<int> prev_vertices(d+2, -1);
                dbs_t common_vertices =  graph.get_neighborhood(edge.v1) & graph.get_neighborhood(edge.v2);
                std::unique_ptr<CliqueUpperBound> ub = params.ub_factory();
                ub->compute(graph, common_vertices);

                bool result = kd_truss_core_bnb(graph, st, edge, k-1, d, 0, prev_vertices, common_vertices, ub, params);
                
                // No support clique was found, so remove the edge and requeue
                // all local structures whose support may have changed.
                if (!result) {
                    graph.remove_edge(edge.v1, edge.v2);
                    st.e_removed++;
                    common_vertices =  graph.get_neighborhood(edge.v1) & graph.get_neighborhood(edge.v2);

                    // Recheck both endpoints because their edge support changed.
                    if(!st.v_in_queue[edge.v1]){
                        st.v_to_verify.push_back(edge.v1);
                        st.v_in_queue[edge.v1] = true;
                    }

                    if(!st.v_in_queue[edge.v2]){
                        st.v_to_verify.push_back(edge.v2);
                        st.v_in_queue[edge.v2] = true;
                    }
                    
                    // Requeue edges in the affected common neighborhood; their
                    // support clique may have used the removed edge.
                    for (int vertex = first_vertex(common_vertices); vertex != npos_vertex(); vertex = next_vertex(common_vertices, vertex)) {
                        if(!st.v_in_queue[vertex]){
                            st.v_to_verify.push_back(vertex);
                            st.v_in_queue[vertex] = true;
                        }

                        // First edge
                        Edge e(edge.v1, vertex);
                        bool& in_queue1 = st.e_in_queue[e.v1][e.v2];
                        if (!in_queue1) {
                            st.e_to_verify.push_back(e);
                            in_queue1 = true;
                        }

                        // Second edge
                        e = Edge(edge.v2, vertex);
                        bool& in_queue2 = st.e_in_queue[e.v1][e.v2];
                        if (!in_queue2) {
                            st.e_to_verify.push_back(e);
                            in_queue2 = true;
                        }
                        

                        // Inside edges
                        dbs_t inside_edge_endpoints = graph.get_neighborhood(vertex) & common_vertices;
                        for (int inside_vertex = next_vertex(inside_edge_endpoints, vertex); inside_vertex != npos_vertex(); inside_vertex = next_vertex(inside_edge_endpoints, inside_vertex)) {
                            e = Edge(vertex, inside_vertex);
                            bool& in_queue = st.e_in_queue[e.v1][e.v2];
                            if (!in_queue) {
                                st.e_to_verify.push_back(e);
                                in_queue = true;
                            }
                        }
                    }
                }
            }
        }

        // Vertex loop after edge removals: enforce the k-core condition again
        // and requeue affected edges when vertices are removed.
        while (!st.v_to_verify.empty()) {
            if(RUN_TESTS) {test_vertex_invariant(graph, k, st, params);}
            //*********** OUTPUT ***********
            output(format_string("\r3Vertex queue/removed: %*zu/%*d - Edge queue/removed: %*zu/%*d          ",
                                    v_width, st.v_to_verify.size(), v_width, st.v_removed,
                                    e_width, st.e_to_verify.size(), e_width, st.e_removed),
                    OutputMode::CONSOLE);
            std::cout.flush();
            //*********** OUTPUT ***********
            
            int vtx = st.v_to_verify.back();
            st.v_to_verify.pop_back();
            st.v_in_queue[vtx] = false;

            // Skip vertices with a valid support certificate.
            if (!check_support(graph, st.v_supports[vtx], k)) {
                const dbs_t neighbors = graph.get_neighborhood(vtx);
                std::unique_ptr<CliqueUpperBound> ub = params.ub_factory();
                ub->compute(graph, neighbors);

                // If N(v) cannot support the threshold, remove v and requeue
                // affected vertices and edges.
                if (ub->current_ub < k) {
                    st.e_removed += graph.get_vertex_degree(vtx);
                    graph.remove_vertex(vtx);
                    st.v_removed++;

                    for (int nbr = first_vertex(neighbors); nbr != npos_vertex(); nbr = next_vertex(neighbors, nbr)) {
                        
                        if(!st.v_in_queue[nbr]){
                            st.v_to_verify.push_back(nbr);
                            st.v_in_queue[nbr] = true;
                        }
                            
                        // Edges inside the removed vertex neighborhood may lose support.
                        dbs_t inside_edge_endpoints = graph.get_neighborhood(nbr) & neighbors;
                        for (int inside_vertex = next_vertex(inside_edge_endpoints, nbr); inside_vertex != npos_vertex(); inside_vertex = next_vertex(inside_edge_endpoints, inside_vertex)) {
                            Edge e = Edge(nbr, inside_vertex);
                            bool& in_queue = st.e_in_queue[e.v1][e.v2];
                            if (!in_queue) {
                                st.e_to_verify.push_back(e);
                                in_queue = true;
                            }
                        }
                    }
                
                } else {
                    // Store a fresh vertex support certificate.
                    dbs_t clique(vertices.size());
                    clique.set(vtx);
                    std::shared_ptr<Support> new_support = std::make_shared<Support>(clique, neighbors, std::move(ub));
                    set_support(graph, st.v_supports[vtx], new_support);
                }
            }
        }
    }
    
    //*********** OUTPUT ***********
    output(format_string("Vertex queue/removed: %*zu/%*d - Edge queue/removed: %*zu/%*d\n",
                         v_width, st.v_to_verify.size(), v_width, st.v_removed,
                         e_width, st.e_to_verify.size(), e_width, st.e_removed),
           OutputMode::FILE,
           get_file_out());
    output(format_string("\rVertex queue/removed: %*zu/%*d - Edge queue/removed: %*zu/%*d \n",
                         v_width, st.v_to_verify.size(), v_width, st.v_removed,
                         e_width, st.e_to_verify.size(), e_width, st.e_removed),
           OutputMode::CONSOLE);
    //*********** OUTPUT ***********

    // Restore labels from degeneracy order to the order used by the caller.
    graph.initial_order();

    // Export any clique found as a side effect, also in caller labels.
    if (st.lowerbound_clique.size() > 0) {
        params.lowerbound_clique.clear();
        params.lowerbound_clique.reserve(st.lowerbound_clique.size());
        for (int v : st.lowerbound_clique) {
            if (v < 0 || static_cast<std::size_t>(v) >= to_initial_order_mapping.size()) continue;
            params.lowerbound_clique.push_back(to_initial_order_mapping[static_cast<std::size_t>(v)]);
        }
    }
    

    //*********** OUTPUT ***********
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    output(duration_string(duration.count(), "Execute time: "), OutputMode::CONSOLE_FILE, get_file_out());
    //*********** OUTPUT ***********

    return k;
}
