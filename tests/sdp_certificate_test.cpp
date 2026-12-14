#include "sdp_certificate.h"
#include "custom_upper_bounds.h"

#include <cfenv>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

sdp_certificate::Matrix clique_block(int n, int clique_size) {
    sdp_certificate::Matrix matrix(n);
    for (int column = 0; column < n; ++column)
        for (int row = column + 1; row < n; ++row)
            matrix.set(row, column, row < clique_size ? -1.0 : 0.0);
    return matrix;
}

void test_certificates(MSKenv_t env) {
    // This block has smallest eigenvalue t-10. A stopping estimate of 9 must
    // never yield 9; raising the threshold to just below 11 certifies 10.
    const auto ten_clique = clique_block(12, 10);
    require(ten_clique.verified_upper_bound(env, 9, 12) == 10,
            "An infeasible certificate was not repaired from 9 to 10.");
    require(ten_clique.verified_upper_bound(env, 1, 12) == 10,
            "A substantially underestimated stopping value was not repaired.");
    require(ten_clique.verified_upper_bound(env, 10, 12) == 10,
            "A valid clique certificate was weakened unnecessarily.");

    sdp_certificate::Matrix edgeless(5);
    require(edgeless.verified_upper_bound(env, 0, 5) == 1,
            "A nonempty graph received an upper bound below one.");

    sdp_certificate::Matrix fractional(5);
    for (int column = 0; column < 5; ++column)
        for (int row = column + 1; row < 5; ++row)
            fractional.set(row, column, -0.35);
    // The spectral threshold is t=2.4, so its valid integer floor is 2.
    require(fractional.verified_upper_bound(env, 1, 5) == 2,
            "The verifier did not preserve a nonintegral SDP bound.");

    sdp_certificate::Matrix singular_threshold(3);
    for (int column = 0; column < 3; ++column)
        for (int row = column + 1; row < 3; ++row)
            singular_threshold.set(row, column, 1.0);
    require(singular_threshold.verified_upper_bound(env, 1, 3) == 2,
            "A boundary eigenvalue produced an invalid rounded bound.");

    sdp_certificate::Matrix affine(4);
    for (int column = 0; column < 4; ++column)
        for (int row = column + 1; row < 4; ++row)
            affine.set_difference(row, column, 1.0, 1.0);
    require(affine.verified_upper_bound(env, 1, 4) == 1,
            "Enclosing affine reconstruction errors broke a valid certificate.");
    affine.set(1, 0, std::numeric_limits<double>::quiet_NaN());
    require(affine.verified_upper_bound(env, 1, 4) == 4,
            "Nonfinite certificate data did not use the safe fallback.");

    const int rounding = std::fegetround();
    require(std::fesetround(FE_UPWARD) == 0, "Could not change the test rounding mode.");
    const int result = ten_clique.verified_upper_bound(env, 9, 12);
    require(std::fesetround(rounding) == 0, "Could not restore the test rounding mode.");
    require(result == 12, "An unsupported rounding mode was accepted.");
    std::cout << "SDP certificate regression checks passed.\n";
}

int exact_clique_number(const Graph& graph) {
    const int n = graph.get_n_current();
    int best = 0;
    for (std::uint64_t mask = 1; mask < (std::uint64_t{1} << n); ++mask) {
        const int size = __builtin_popcountll(mask);
        if (size <= best) continue;
        bool clique = true;
        for (int i = 0; i < n && clique; ++i)
            for (int j = i + 1; j < n; ++j)
                if ((mask & (std::uint64_t{1} << i)) &&
                    (mask & (std::uint64_t{1} << j)) && !graph.has_edge(i, j)) {
                    clique = false;
                    break;
                }
        if (clique) best = size;
    }
    return best;
}

Graph empty_graph(int n) {
    Graph graph(n, n * (n - 1) / 2);
    for (int i = 0; i < n; ++i) graph.add_vertex(i);
    return graph;
}

int integration_checks = 0;

void check_graph(const Graph& graph, bool early, int expected = -1) {
    const int omega = exact_clique_number(graph);
    const int n = graph.get_n_current();
    MosekThetaUpperBound theta;
    MosekVectorColorUpperBound vector;
    MosekSdpUpperBound hybrid;
    if (early) theta.max_iters = vector.max_iters = hybrid.max_iters = 1;
    for (CliqueUpperBound* bound : {static_cast<CliqueUpperBound*>(&theta),
                                  static_cast<CliqueUpperBound*>(&vector),
                                  static_cast<CliqueUpperBound*>(&hybrid)}) {
        const int result = bound->compute(graph, graph.get_vertices());
        require(result >= omega && result <= n,
                "SDP bound failed exact clique enumeration (n=" + std::to_string(n) +
                ", omega=" + std::to_string(omega) + ", bound=" + std::to_string(result) + ").");
        if (expected >= 0) require(result == expected, "A standard graph lost its expected SDP bound.");
        ++integration_checks;
    }
}

void test_solver_integration() {
    for (int n = 0; n <= 4; ++n) {
        const int edges = n * (n - 1) / 2;
        for (int mask = 0; mask < (1 << edges); ++mask) {
            Graph graph = empty_graph(n);
            int bit = 0;
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j, ++bit)
                    if (mask & (1 << bit)) graph.add_edge(i, j);
            check_graph(graph, false);
            check_graph(graph, true);
        }
    }
    for (int n : {5, 7, 9}) {
        Graph cycle = empty_graph(n);
        for (int i = 0; i < n; ++i) cycle.add_edge(i, (i + 1) % n);
        check_graph(cycle, false, 2);
        check_graph(cycle, true);
    }
    Graph bipartite = empty_graph(8);
    for (int i = 0; i < 4; ++i)
        for (int j = 4; j < 8; ++j) bipartite.add_edge(i, j);
    check_graph(bipartite, false, 2);
    check_graph(bipartite, true);

    std::mt19937 random(20261110);
    for (int n : {6, 8, 10}) {
        for (int density : {20, 50, 80}) {
            for (int sample = 0; sample < 3; ++sample) {
                Graph graph = empty_graph(n);
                for (int i = 0; i < n; ++i)
                    for (int j = i + 1; j < n; ++j)
                        if (random() % 100 < density) graph.add_edge(i, j);
                check_graph(graph, false);
                check_graph(graph, true);
            }
        }
    }
    std::cout << integration_checks << " SDP bounds passed exact clique enumeration, including one-iteration solves.\n";
}

} // namespace

int main(int argc, char** argv) {
    MSKenv_t env = nullptr;
    try {
        require(MSK_makeenv(&env, nullptr) == MSK_RES_OK, "Could not create a MOSEK environment.");
        test_certificates(env);
        if (argc > 1 && std::string(argv[1]) == "--integration") test_solver_integration();
        MSK_deleteenv(&env);
        return 0;
    } catch (const std::exception& error) {
        if (env) MSK_deleteenv(&env);
        std::cerr << error.what() << '\n';
        return 1;
    }
}
