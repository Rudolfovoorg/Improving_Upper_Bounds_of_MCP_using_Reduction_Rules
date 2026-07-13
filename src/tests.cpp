#include "upper_bound_improvement.h"
#include "reductions.h"
#include "custom_upper_bounds.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

bool is_clique(const Graph& graph, const std::vector<int>& vertices, std::string message) {
    const std::size_t k = vertices.size();
    if (k < 2) return true;
    for (std::size_t i = 0; i < k; ++i) {
        const int v = vertices[i];
        const dbs_t& nbrs = graph.get_neighborhood(v);
        for (std::size_t j = i + 1; j < k; ++j) {
            if (!nbrs.test(static_cast<std::size_t>(vertices[j]))) {
                if(message == "") throw std::runtime_error("Set is not a clique.");
                else              throw std::runtime_error(message);
            }
        }
    }
    return true;
}

void test_vertex_invariant(Graph& graph, int k, State& st, const Parameters& params) {
    const dbs_t& vertices = graph.get_vertices();
    dbs_t V_minus_Qv = vertices;
    auto q = st.v_to_verify;
    while (!q.empty()) {
        int v = q.front();
        //if (V_minus_Qv.size() <= v) std::cout << V_minus_Qv.size() << "-----------" << v << std::endl;
        V_minus_Qv.reset(v);
        q.pop_front();
    }
    for (int vertex = first_vertex(V_minus_Qv); vertex != npos_vertex(); vertex = next_vertex(V_minus_Qv, vertex)) {
        if(st.v_supports[vertex] == nullptr) {
            throw std::runtime_error("Vertex invariant: Vertex outside the queue has no support.");
        }
        const dbs_t& neighborhood = graph.get_neighborhood(vertex);
        if(st.v_supports[vertex]->support_vertices != neighborhood) {
            throw std::runtime_error("Vertex invariant: Support is not equal to neighborhood.");
        }

        std::unique_ptr<CliqueUpperBound> ub = params.ub_factory();
        ub->compute(graph, neighborhood);

        if(st.v_supports[vertex]->ub->current_ub < k) {
            throw std::runtime_error("Vertex invariant: Current upper bound < k");
        }
    }
}

void test_edge_invariant(Graph& graph, int k_minus_d, State& st, const Parameters& params) {
    const dbs_t& vertices = graph.get_vertices();
    std::vector<dbs_t> edges(vertices.size());
    
    for (int vertex = first_vertex(vertices); vertex != npos_vertex(); vertex = next_vertex(vertices, vertex)) {
        edges[vertex] = graph.get_neighborhood(vertex);
    }

    auto q = st.e_to_verify;
    while (!q.empty()) {
        Edge edge = q.front();
        int v1 = edge.v1, v2 = edge.v2;
        //if (edges[v1].size() <= v1) std::cout << edges[v1].size() << "-----------" << v1 << std::endl;
        //if (edges[v2].size() <= v2) std::cout << edges[v2].size() << "-----------" << v2 << std::endl;
        if (edges[v1].size() > v1) edges[v1].reset(v2);
        if (edges[v2].size() > v2) edges[v2].reset(v1);
        q.pop_front();
    }

    for (int v1 = 0; v1 < edges.size(); v1++) {
        for (int v2 = first_vertex(edges[v1]); v2 != npos_vertex(); v2 = next_vertex(edges[v1], v2)) {
            //dbs_t common_nbrs = graph.get_neighborhood(v1) & graph.get_neighborhood(v2);
            if (v2 <= v1) continue;

            if (st.e_supports[v1][v2] == nullptr) {
                throw std::runtime_error("Edge invariant: Edge outside the queue has no support.");
            }

            dbs_t common_nbrs(graph.get_n_max());
            common_nbrs.set();
            auto sup_cl = st.e_supports[v1][v2]->support_clique;
            for (int v = first_vertex(sup_cl); v != npos_vertex(); v = next_vertex(sup_cl, v)) {
                if (common_nbrs[v] == 0) {
                    throw std::runtime_error("Edge invariant: clique vertex is not in neighborhood.");
                }
                common_nbrs = common_nbrs & graph.get_neighborhood(v);
            }

            if (st.e_supports[v1][v2]->support_vertices != common_nbrs) {
                throw std::runtime_error("Edge invariant: Saved support does not equal current support");
            }

            std::unique_ptr<CliqueUpperBound> ub = params.ub_factory();
            ub->compute(graph, common_nbrs);

            if (ub->current_ub < k_minus_d) {
                throw std::runtime_error("Edge invariant: Current upper bound < k - d");
            }
        }
    }
}

void test_tc_upperbounds_smaller_than_lowerbounds(Graph& graph, int init_upperbound, int d, Parameters& params) {
    Graph graph_reduced;
    bool new_copy = true;
    int upperbound = init_upperbound;
    
    while (upperbound > 1) {
        if (new_copy) {
            graph_reduced = graph;
        }

        kd_truss_core(graph_reduced, upperbound-1, upperbound-2, params);

        int reduced_upperbound = params.ub_factory()->compute(graph_reduced, graph_reduced.get_vertices());
        if (reduced_upperbound < init_upperbound) {
            throw std::runtime_error("Upperbound got reduced below lowerbound.");
        }
        else {
            upperbound--;
        }
    }
}

void test_structions(Graph& graph) {
    Parameters params;
    params.ub_factory = []() {
            return std::make_unique<DSaturUpperBound>();
    };
    std::vector<int> prev_max_clique = clique_UB_tc(graph, params);
    is_clique(graph, prev_max_clique, "Structions: solution is not a clique in original graph.");
    std::vector<StructionRecord> history;

    Graph reduced_graph = graph;

    while(prev_max_clique.size() > 0) {
        std::cout << "Clique size: " << prev_max_clique.size() << std::endl;
        apply_struction(reduced_graph, history, -1);

        Parameters params;
        params.ub_factory = []() {
            return std::make_unique<DSaturUpperBound>();
        };
        std::vector<int> curr_max_clique = clique_UB_tc(reduced_graph, params);
        if (curr_max_clique.size() != prev_max_clique.size()-1) {
            throw std::runtime_error("Stuctions: After applying struction, the max clique did not descrease by exactly 1");
        }
        is_clique(reduced_graph, curr_max_clique, "Structions: Reduced solution is not a clique in reduced graph.");
        is_clique(graph, lift_clique_through_history(curr_max_clique, history), "Structions: Solution is not a clique in original graph, even though reduced solution is in reduced graph.");
        prev_max_clique = curr_max_clique;
    }
}

bool apply_test_on_random_graphs() {
    if (!RUN_TESTS) throw std::runtime_error("RUN_TESTS variable in config.h should be enabled for testing.");
    namespace fs = std::filesystem;
    const fs::path dir("data/test_graphs");
    if (!fs::exists(dir)) {
        throw std::runtime_error("test_graphs directory not found.");
    }

    auto load_graph = [](const fs::path& path) {
        std::ifstream in(path);
        if (!in) {
            throw std::runtime_error("Failed to open graph file: " + path.string());
        }

        int n = 0, m = 0;
        if (!(in >> n >> m)) {
            throw std::runtime_error("Failed to read graph header: " + path.string());
        }
        in.ignore(std::numeric_limits<std::streamsize>::max(), '\n');

        Graph g(n, m);
        for (int i = 0; i < n; ++i) {
            g.add_vertex(i);
        }

        int u = 0, v = 0;
        while (in >> u >> v) {
            if (u != v) {
                g.add_edge(u - 1, v - 1);
            }
            in.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        }

        return g;
    };

    for (const auto& entry : fs::directory_iterator(dir)) {
        if (!entry.is_regular_file()) continue;
        const fs::path& path = entry.path();
        if (path.extension() != ".txt") continue;

        Graph graph = load_graph(path);

        std::cout << "############ Running test: kd_truss_core idempotence on graph " << path.string() << std::endl;
        Graph tc_graph = graph;
        Parameters tc_params;
        tc_params.ub_factory = []() { return std::make_unique<DSaturUpperBound>(); };
        int k = tc_params.ub_factory()->compute(tc_graph, tc_graph.get_vertices()) - 1;
        if (k < 0) k = 0;
        int d = 0;
        kd_truss_core(tc_graph, k, d, tc_params);
        int n_before = tc_graph.get_n_current();
        int m_before = tc_graph.get_m_current();
        kd_truss_core(tc_graph, k, d, tc_params);
        if (tc_graph.get_n_current() != n_before || tc_graph.get_m_current() != m_before) {
            throw std::runtime_error("kd_truss_core changed graph on second run: " + path.string());
        }

        std::cout << "############Running test: test_structions on graph " << path.string() << std::endl;
        Graph struc_graph = graph;
        test_structions(struc_graph);

        std::cout << "############Running test: clique_UB_tc on graph " << path.string() << std::endl;
        Parameters ub_params;
        ub_params.ub_factory = []() { return std::make_unique<DSaturUpperBound>(); };
        std::vector<int> ub_tc = clique_UB_tc(graph, ub_params);

        std::cout << "############Running test: clique_UB_tc_struc on graph " << path.string() << std::endl;
        Parameters ub_struc_params;
        ub_struc_params.ub_factory = []() { return std::make_unique<DSaturUpperBound>(); };
        std::vector<int> ub_tc_struc = clique_UB_tc_struc(graph, ub_struc_params);

        std::cout << "############Running test: compare UB sizes on graph " << path.string() << std::endl;
        if (ub_tc.size() != ub_tc_struc.size()) {
            throw std::runtime_error("UB_tc and UB_tc_struc size mismatch: " + path.string());
        }
    }

    return true;
}
