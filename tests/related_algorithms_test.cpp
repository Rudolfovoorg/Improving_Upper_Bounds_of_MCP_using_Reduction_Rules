#include "related_algorithms.h"
#include "custom_upper_bounds.h"

#include <cstdint>
#include <iostream>
#include <random>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
std::ostringstream log_output;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

Graph empty_graph(int n) {
    Graph graph(n, n * (n - 1) / 2);
    for (int v = 0; v < n; ++v) graph.add_vertex(v);
    return graph;
}

int exact_clique_number(const Graph& graph, const dbs_t& vertices) {
    std::vector<int> ids;
    for (int v = first_vertex(vertices); v != npos_vertex(); v = next_vertex(vertices, v)) ids.push_back(v);
    int best = 0;
    for (std::uint64_t mask = 1; mask < (std::uint64_t{1} << ids.size()); ++mask) {
        const int size = __builtin_popcountll(mask);
        if (size <= best) continue;
        bool clique = true;
        for (std::size_t i = 0; i < ids.size() && clique; ++i)
            for (std::size_t j = i + 1; j < ids.size(); ++j)
                if ((mask & (std::uint64_t{1} << i)) && (mask & (std::uint64_t{1} << j)) &&
                    !graph.has_edge(ids[i], ids[j])) clique = false;
        if (clique) best = size;
    }
    return best;
}

int degeneracy_bound(const Graph& graph) {
    dbs_t active = graph.get_vertices();
    int best = 0;
    while (active.any()) {
        int selected = first_vertex(active);
        int degree = static_cast<int>(active.count());
        for (int v = first_vertex(active); v != npos_vertex(); v = next_vertex(active, v)) {
            const int current = static_cast<int>((graph.get_neighborhood(v) & active).count());
            if (current < degree) {
                degree = current;
                selected = v;
            }
        }
        best = std::max(best, degree + 1);
        active.reset(selected);
    }
    return best;
}

// A valid upper bound that can increase after a vertex deletion. This catches
// accidental use of monotonicity when handling arbitrary bound factories.
struct NonmonotoneBound : CliqueUpperBound {
    int compute_impl(const Graph& graph, const dbs_t& vertices) override {
        return vertices.count() % 2 == 0 ? exact_clique_number(graph, vertices)
                                        : static_cast<int>(vertices.count());
    }
};

using Algorithm = std::vector<int> (*)(Graph&, Parameters&);
const std::vector<Algorithm> algorithms = {clique_UB_sea, clique_UB_rsea, clique_UB_discarding};
const std::vector<UBFactory> cheap_bounds = {
    [] { return std::make_unique<CliqueUpperBound>(); },
    [] { return std::make_unique<DegreeDensityUpperBound>(); },
    [] { return std::make_unique<AnnihilationUpperBound>(); },
    [] { return std::make_unique<DSaturUpperBound>(); },
    [] { return std::make_unique<NonmonotoneBound>(); },
};
std::size_t checks = 0;

int check(Graph& graph, const UBFactory& factory, Algorithm algorithm, int lower_bound = 0) {
    const int omega = exact_clique_number(graph, graph.get_vertices());
    const auto original_vertices = graph.get_vertices();
    const int original_edges = graph.get_m_current();
    std::vector<dbs_t> original_neighbors;
    for (int v = first_vertex(original_vertices); v != npos_vertex(); v = next_vertex(original_vertices, v))
        original_neighbors.push_back(graph.get_neighborhood(v));
    const int initial = graph.get_vertices().none() ? 0
        : std::min(static_cast<int>(graph.get_vertices().count()), factory()->compute(graph, graph.get_vertices()));
    Parameters params;
    params.ub_factory = factory;
    params.lowerbound_clique.resize(static_cast<std::size_t>(lower_bound), 0);
    log_output.str("");
    log_output.clear();
    algorithm(graph, params);
    require(params.upperbound >= omega && params.upperbound <= initial,
            "Returned bound does not enclose the exact clique number or weakened the initial bound.");
    require(params.lowerbound_clique.size() <= static_cast<std::size_t>(omega), "Invalid lower bound.");
    require(graph.get_vertices() == original_vertices && graph.get_m_current() == original_edges,
            "A related algorithm changed the input graph.");
    std::size_t neighbor_index = 0;
    for (int v = first_vertex(original_vertices); v != npos_vertex(); v = next_vertex(original_vertices, v))
        require(graph.get_neighborhood(v) == original_neighbors[neighbor_index++], "An adjacency set was changed.");

    // Log the initial global bound once, then only strict improvements,
    // including during R-SEA's inner subgraph computations.
    static const std::regex progress("lb: [0-9]+ ub: ([0-9]+)");
    const std::string text = log_output.str();
    int previous = initial;
    bool first = true;
    for (std::sregex_iterator i(text.begin(), text.end(), progress), end; i != end; ++i) {
        const int value = std::stoi((*i)[1]);
        require(value >= omega && (first ? value == initial : value < previous),
                "Progress must report the initial bound once, then only strict improvements.");
        previous = value;
        first = false;
    }
    require(!first && previous == params.upperbound, "The final value was not logged.");
    const int lower = static_cast<int>(params.lowerbound_clique.size());
    require(text.find("Final lower bound: " + std::to_string(lower) + "\n") != std::string::npos,
            "The final lower bound was not reported.");
    require(text.find("Final upper bound: " + std::to_string(params.upperbound) + "\n") != std::string::npos,
            "The final upper bound was not reported.");
    const bool exact = lower == params.upperbound;
    require((text.find("Clique number:") != std::string::npos) == exact,
            "A clique number must be reported only when the bounds meet.");
    require(text.find(exact ? "Status: optimal\n" : "Status: completed\n") != std::string::npos,
            "Completion status disagrees with the bounds.");
    ++checks;
    return params.upperbound;
}

void test_known_cases() {
    Graph cycle = empty_graph(5);
    for (int v = 0; v < 5; ++v) cycle.add_edge(v, (v + 1) % 5);
    require(check(cycle, cheap_bounds[0], clique_UB_sea) == 3, "SEA/trivial on C5 should be 3.");
    require(check(cycle, cheap_bounds[0], clique_UB_rsea) == 2, "R-SEA must refine C5 from 3 to 2.");
    require(check(cycle, cheap_bounds[0], clique_UB_discarding) == 3, "DISCARDING/trivial on C5 should be 3.");
    for (const auto algorithm : algorithms) {
        require(check(cycle, cheap_bounds[3], algorithm) == 2, "DSatur neighborhood bound failed on C5.");
        require(check(cycle, cheap_bounds[0], algorithm, 2) >= 2, "Known lower bound was not respected.");
    }

    // The triangle is eliminated before the four-cycle. All three methods
    // finish with upper bound 3 and lower bound 2, without proving optimality.
    Graph disconnected = empty_graph(7);
    disconnected.add_edge(0, 1);
    disconnected.add_edge(1, 2);
    disconnected.add_edge(0, 2);
    for (int v = 3; v < 7; ++v) disconnected.add_edge(v, 3 + (v - 2) % 4);
    for (const auto algorithm : algorithms)
        require(check(disconnected, cheap_bounds[0], algorithm, 2) == 3,
                "Expected an upper bound with an unresolved lower-bound gap.");

    // Distinguish closed-neighborhood evaluation from 1+h(open neighborhood).
    auto seen = std::make_shared<std::vector<std::size_t>>();
    struct TrackingBound : CliqueUpperBound {
        explicit TrackingBound(std::shared_ptr<std::vector<std::size_t>> seen) : seen(std::move(seen)) {}
        int compute_impl(const Graph&, const dbs_t& vertices) override {
            seen->push_back(vertices.count());
            return static_cast<int>(vertices.count());
        }
        std::shared_ptr<std::vector<std::size_t>> seen;
    };
    UBFactory tracking = [seen] { return std::make_unique<TrackingBound>(seen); };
    check(cycle, tracking, clique_UB_sea);
    // The test helper and SEA evaluate the full graph once each. The five
    // closed neighborhoods tie, so SEA should stop after evaluating them.
    require(seen->size() == 7, "SEA should stop before removing a vertex when all scores tie.");
    require((*seen)[2] == 3, "SEA did not evaluate closed neighborhoods.");
    seen->clear();
    check(cycle, tracking, clique_UB_discarding);
    require(seen->size() >= 7 && (*seen)[2] == 2, "DISCARDING did not evaluate open neighborhoods.");

    Graph with_holes = empty_graph(12);
    const std::vector<int> ids = {1, 3, 5, 7, 9};
    for (int v = 0; v < 12; ++v)
        if (std::find(ids.begin(), ids.end(), v) == ids.end()) with_holes.remove_vertex(v);
    for (std::size_t i = 0; i < ids.size(); ++i) with_holes.add_edge(ids[i], ids[(i + 1) % ids.size()]);
    for (const auto& bound : cheap_bounds)
        for (const auto algorithm : algorithms) check(with_holes, bound, algorithm);
}

std::size_t reported_count(const std::string& label) {
    std::smatch match;
    const std::string text = log_output.str();
    require(std::regex_search(text, match, std::regex(label + ": ([0-9]+)")),
            "Missing run counter: " + label);
    return std::stoull(match[1].str());
}

void test_discarding_batches() {
    Graph cycle = empty_graph(5);
    for (int v = 0; v < 5; ++v) cycle.add_edge(v, (v + 1) % 5);
    require(check(cycle, cheap_bounds[0], clique_UB_discarding) == 3,
            "Batch deletion changed the trivial bound on C5.");
    // All five neighborhood values are two. Delete the entire tied group
    // after the initial graph evaluation and five neighborhood evaluations.
    require(reported_count("Upper-bound calls") == 6,
            "Vertices tied at the minimum were not deleted together.");
    require(reported_count("Vertex eliminations") == 5,
            "Batch deletions were not counted per vertex.");

    Graph shared_neighbor = empty_graph(6);
    for (int u = 2; u < 6; ++u)
        for (int v = u + 1; v < 6; ++v) shared_neighbor.add_edge(u, v);
    shared_neighbor.add_edge(0, 1);
    shared_neighbor.add_edge(0, 2);
    shared_neighbor.add_edge(1, 2);
    require(check(shared_neighbor, cheap_bounds[0], clique_UB_discarding) == 4,
            "Batch deletion lost the remaining four-clique certificate.");
    // Delete the adjacent minimum-score vertices 0 and 1 together. Only
    // vertex 2 needs a new evaluation; vertices 3, 4 and 5 are unchanged,
    // and neither of the deleted vertices should be evaluated again.
    require(reported_count("Upper-bound calls") == 8,
            "The batch cache recomputed a deleted or unchanged neighborhood.");

    Graph cascade = empty_graph(16);
    for (int v = 0; v < 3; ++v) cascade.add_edge(v, v + 1);
    for (int u = 4; u < 8; ++u)
        for (int v = u + 1; v < 8; ++v) cascade.add_edge(u, v);
    for (int v = 0; v < 4; ++v) {
        const int a = 8 + 2 * v, b = a + 1;
        cascade.add_edge(v, a);
        cascade.add_edge(v, b);
        cascade.add_edge(a, b);
    }
    require(check(cascade, cheap_bounds[0], clique_UB_discarding) == 4,
            "The recorded-threshold rule discarded a four-clique unsafely.");
    // The eight attached vertices have initial minimum score two. Removing
    // them leaves path scores 1,2,2,1, all covered by the recorded score two.
    // The threshold rule deletes the entire path together, avoiding the two
    // extra nonempty neighborhood evaluations needed by minimum ties alone.
    require(reported_count("Upper-bound calls") == 21,
            "Vertices below the recorded threshold were not deleted together.");
    require(reported_count("Vertex eliminations") == 16,
            "The threshold rule did not account for all deleted vertices.");
    for (const auto& bound : cheap_bounds) {
        check(shared_neighbor, bound, clique_UB_discarding);
        check(cascade, bound, clique_UB_discarding);
    }
}

void test_exhaustive_and_random_graphs() {
    for (int n = 0; n <= 5; ++n) {
        const int edges = n * (n - 1) / 2;
        for (int mask = 0; mask < (1 << edges); ++mask) {
            Graph graph = empty_graph(n);
            int bit = 0;
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j, ++bit)
                    if (mask & (1 << bit)) graph.add_edge(i, j);
            const int expected = degeneracy_bound(graph);
            require(check(graph, cheap_bounds[0], clique_UB_sea) == expected, "SEA/trivial differs from degeneracy+1.");
            require(check(graph, cheap_bounds[0], clique_UB_discarding) == expected, "DISCARDING/trivial differs from degeneracy+1.");
            require(check(graph, cheap_bounds[0], clique_UB_rsea) <= expected, "R-SEA/trivial failed to improve SEA.");
            for (std::size_t i = 1; i < cheap_bounds.size(); ++i)
                for (const auto algorithm : algorithms) check(graph, cheap_bounds[i], algorithm);
        }
    }
    std::mt19937 random(20261110);
    for (int n : {6, 8, 10}) {
        for (int density : {15, 50, 85}) {
            for (int sample = 0; sample < 5; ++sample) {
                Graph graph = empty_graph(n);
                for (int i = 0; i < n; ++i)
                    for (int j = i + 1; j < n; ++j)
                        if (random() % 100 < density) graph.add_edge(i, j);
                for (const auto& bound : cheap_bounds)
                    for (const auto algorithm : algorithms) check(graph, bound, algorithm);
            }
        }
    }
}

void test_sdp_bounds() {
    const std::vector<UBFactory> bounds = {
        [] { return std::make_unique<MosekThetaUpperBound>(); },
        [] { return std::make_unique<MosekVectorColorUpperBound>(); },
        [] { return std::make_unique<MosekSdpUpperBound>(); },
    };
    for (int n : {0, 1, 4, 5, 7}) {
        Graph cycle = empty_graph(n);
        if (n > 1) for (int v = 0; v < n; ++v) cycle.add_edge(v, (v + 1) % n);
        for (const auto& bound : bounds)
            for (const auto algorithm : algorithms) check(cycle, bound, algorithm);
    }
}
} // namespace

// The standalone tests capture the same output used by the main runner.
std::ostream* get_file_out() { return &log_output; }

int main(int argc, char** argv) {
    try {
        test_known_cases();
        test_discarding_batches();
        test_exhaustive_and_random_graphs();
        if (argc > 1 && std::string(argv[1]) == "--integration") test_sdp_bounds();
        std::cout << checks << " related algorithm runs passed exact clique and intermediate-bound checks.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
