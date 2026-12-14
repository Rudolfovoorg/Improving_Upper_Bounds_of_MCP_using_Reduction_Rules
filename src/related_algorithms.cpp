#include "related_algorithms.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <functional>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

// Keep only complete clique covers in the progress log. In particular, the
// maximum bound of vertices already removed is NOT an upper bound on the
// original graph until the remaining graph is covered as well.
class RunState {
public:
    RunState(const Graph& graph, Parameters& params, const char* name)
        : graph(graph), params(params), start(std::chrono::steady_clock::now()) {
        output(start_time_string(std::time(nullptr)), OutputMode::CONSOLE_FILE, get_file_out());
        output(format_string("Related algorithm: %s\n", name), OutputMode::CONSOLE_FILE, get_file_out());
        if (!params.ub_factory) throw std::invalid_argument("Missing upper-bound factory.");
        upper_bound = params.ub_factory();
        if (!upper_bound) throw std::invalid_argument("Upper-bound factory returned null.");

        const int n = static_cast<int>(graph.get_vertices().count());
        if (params.upperbound < -1) throw std::invalid_argument("Invalid initial upper bound.");
        params.upperbound = n == 0 ? 0 : (params.upperbound == -1
            ? bound(graph.get_vertices()) : std::min(n, params.upperbound));
        if (params.lowerbound_clique.empty() && params.lb_factory) {
            auto lower_bound = params.lb_factory();
            if (lower_bound) params.lowerbound_clique = lower_bound->compute(graph, graph.get_vertices());
        }
        if (params.lowerbound_clique.empty() && n > 0)
            params.lowerbound_clique = {first_vertex(graph.get_vertices())};
        check_bounds();
        progress();
    }

    int bound(const dbs_t& vertices) {
        // Some legacy bound implementations return one on the empty graph.
        // Its exact clique number is zero, independently of the bound family.
        const int n = static_cast<int>(vertices.count());
        if (n == 0) return 0;
        ++bound_calls;
        const int value = upper_bound->compute(graph, vertices);
        if (value < 1) throw std::runtime_error("Upper bound below one on a nonempty subgraph.");
        return std::min(n, value);
    }

    void improve(int value) {
        if (value < params.upperbound) {
            params.upperbound = value;
            check_bounds();
            progress();
        }
    }

    bool exact() const {
        return params.upperbound == static_cast<int>(params.lowerbound_clique.size());
    }

    void learn_clique(const dbs_t& vertices) {
        if (vertices.count() <= params.lowerbound_clique.size()) return;
        params.lowerbound_clique.clear();
        for (int v = first_vertex(vertices); v != npos_vertex(); v = next_vertex(vertices, v))
            params.lowerbound_clique.push_back(v);
        check_bounds();
    }

    void phase(const char* name) {
        output(format_string("[related:phase] %s\n", name), OutputMode::CONSOLE_FILE, get_file_out());
    }

    std::vector<int> finish() {
        output(format_string("Final lower bound: %zu\nFinal upper bound: %d\nStatus: %s\n",
                             params.lowerbound_clique.size(), params.upperbound,
                             exact() ? "optimal" : "completed"),
               OutputMode::CONSOLE_FILE, get_file_out());
        if (exact())
            output(format_string("Clique number: %d\n", params.upperbound),
                   OutputMode::CONSOLE_FILE, get_file_out());
        output(format_string("Upper-bound calls: %zu\nVertex eliminations: %zu\n",
                             bound_calls, eliminations),
               OutputMode::CONSOLE_FILE, get_file_out());
        output(duration_string(elapsed_ms(), "Execute time: "), OutputMode::CONSOLE_FILE, get_file_out());
        return params.lowerbound_clique;
    }

    const Graph& graph;
    Parameters& params;
    std::size_t eliminations = 0;

private:
    std::unique_ptr<CliqueUpperBound> upper_bound;
    std::chrono::steady_clock::time_point start;
    std::size_t bound_calls = 0;

    long long elapsed_ms() const {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
    }

    void check_bounds() const {
        if (params.upperbound < static_cast<int>(params.lowerbound_clique.size()))
            throw std::runtime_error("Related algorithm: upper bound below the supplied lower bound.");
    }

    // Called once for the initial bound and once for each strict improvement.
    void progress() {
        output(format_string("================== lb: %zu ub: %d ================== at time: %lldms\n",
                             params.lowerbound_clique.size(), params.upperbound, elapsed_ms()),
               OutputMode::CONSOLE_FILE, get_file_out());
    }
};

// The graph is fixed; the active bitset represents the current induced graph.
// After deleting s, only neighbors of s have changed neighborhood subgraphs.
// Recompute their scores from scratch, including with nonmonotone bounds such
// as DSatur. No assumption that scores decrease is used here.
class NeighborhoodBounds {
public:
    NeighborhoodBounds(RunState& run, dbs_t vertices, bool closed)
        : run(run), active(std::move(vertices)), dirty(active), closed(closed),
          scores(static_cast<std::size_t>(run.graph.get_n_max()), 0) {}

    void refresh() {
        for (int v = first_vertex(dirty); v != npos_vertex(); v = next_vertex(dirty, v)) {
            dbs_t neighborhood = run.graph.get_neighborhood(v) & active;
            if (closed) neighborhood.set(v);
            scores[v] = run.bound(neighborhood);
        }
        dirty.reset();
    }

    // Ascending vertex ids give deterministic tie breaking.
    std::pair<int, int> minimum_vertex_and_maximum() const {
        int selected = npos_vertex();
        int minimum = std::numeric_limits<int>::max();
        int maximum = 0;
        for (int v = first_vertex(active); v != npos_vertex(); v = next_vertex(active, v)) {
            if (scores[v] < minimum) {
                selected = v;
                minimum = scores[v];
            }
            maximum = std::max(maximum, scores[v]);
        }
        return {selected, maximum};
    }

    void remove(int v) {
        active.reset(v);
        dirty |= run.graph.get_neighborhood(v) & active;
        ++run.eliminations;
    }

    void remove_batch(const dbs_t& vertices) {
        active -= vertices;
        // A deleted vertex must not remain queued for a bound evaluation.
        dirty &= active;
        for (int v = first_vertex(vertices); v != npos_vertex(); v = next_vertex(vertices, v))
            dirty |= run.graph.get_neighborhood(v) & active;
        run.eliminations += vertices.count();
    }

    RunState& run;
    dbs_t active;
    dbs_t dirty;
    bool closed;
    std::vector<int> scores;
};

bool is_complete(const Graph& graph, const dbs_t& vertices) {
    const auto n = vertices.count();
    if (n < 2) return true;
    for (int v = first_vertex(vertices); v != npos_vertex(); v = next_vertex(vertices, v))
        if ((graph.get_neighborhood(v) & vertices).count() != n - 1) return false;
    return true;
}

// SEA on an induced subgraph. Its initial cap is a previously valid bound on
// this same subgraph. Taking the minimum with it also supports nonmonotone h;
// see the safeguard discussed by Gendron et al. after Proposition 4.
int sea_subgraph(RunState& run, const dbs_t& vertices, int cap,
                 const std::function<void(int)>& report) {
    NeighborhoodBounds cache(run, vertices, true);
    int removed_cover = 0;
    int best = cap;
    while (cache.active.any()) {
        cache.refresh();
        const auto [selected, remaining_cover] = cache.minimum_vertex_and_maximum();
        best = std::min(best, std::max(removed_cover, remaining_cover));
        report(best);
        removed_cover = std::max(removed_cover, cache.scores[selected]);
        if (run.exact() || removed_cover >= remaining_cover) return best;
        cache.remove(selected);
    }
    best = std::min(best, removed_cover);
    report(best);
    return best;
}

struct SavedSubgraph {
    dbs_t vertices;
    int upper_bound;
};

} // namespace

std::vector<int> clique_UB_sea(Graph& graph, Parameters& params) {
    RunState run(graph, params, "SEA");
    if (!run.exact()) {
        sea_subgraph(run, graph.get_vertices(), params.upperbound,
                     [&run](int bound) { run.improve(bound); });
    }
    return run.finish();
}

std::vector<int> clique_UB_rsea(Graph& graph, Parameters& params) {
    RunState run(graph, params, "R-SEA");
    if (run.exact()) return run.finish();
    run.phase("save closed neighborhoods until the residual graph is a clique");
    NeighborhoodBounds cache(run, graph.get_vertices(), true);
    std::vector<SavedSubgraph> saved;
    saved.reserve(graph.get_vertices().count());
    int removed_cover = 0;

    while (cache.active.any()) {
        if (is_complete(graph, cache.active)) {
            const int size = static_cast<int>(cache.active.count());
            saved.push_back({cache.active, size});
            run.learn_clique(cache.active);
            run.improve(std::max(removed_cover, size));
            break;
        }
        cache.refresh();
        const auto [selected, remaining_cover] = cache.minimum_vertex_and_maximum();
        run.improve(std::max(removed_cover, remaining_cover));
        if (run.exact()) return run.finish();
        dbs_t neighborhood = graph.get_neighborhood(selected) & cache.active;
        neighborhood.set(selected);
        const int value = cache.scores[selected];
        saved.push_back({std::move(neighborhood), value});
        removed_cover = std::max(removed_cover, value);
        cache.remove(selected);
    }
    if (run.exact()) return run.finish();

    run.phase("apply SEA to saved subgraphs in nonincreasing bound order");
    std::stable_sort(saved.begin(), saved.end(), [](const SavedSubgraph& a, const SavedSubgraph& b) {
        return a.upper_bound > b.upper_bound;
    });
    int refined_cover = 0;
    for (std::size_t i = 0; i < saved.size(); ++i) {
        if (saved[i].upper_bound <= refined_cover) break;
        // The unprocessed suffix must remain in the cover while an inner SEA
        // is running. Reporting only its partial result would be unsound.
        const int suffix_cover = i + 1 < saved.size() ? saved[i + 1].upper_bound : 0;
        const int value = sea_subgraph(run, saved[i].vertices, saved[i].upper_bound,
            [&](int local_bound) {
                run.improve(std::max({refined_cover, local_bound, suffix_cover}));
            });
        if (run.exact()) return run.finish();
        refined_cover = std::max(refined_cover, value);
    }
    run.improve(refined_cover);
    return run.finish();
}

std::vector<int> clique_UB_discarding(Graph& graph, Parameters& params) {
    RunState run(graph, params, "DISCARDING");
    NeighborhoodBounds cache(run, graph.get_vertices(), false);
    int removed_cover = 0;
    while (!run.exact() && cache.active.any()) {
        cache.refresh();
        const auto [selected, maximum] = cache.minimum_vertex_and_maximum();
        // Cliques through a remaining vertex v have at most 1+h(N(v))
        // vertices. Removed vertices are covered by their earlier scores.
        run.improve(std::max(removed_cover, maximum + 1));
        if (run.exact()) break;

        // Both multiple-deletion rules from Section 3 use the same threshold:
        // cover every vertex tied at the minimum, and any vertex already
        // covered by earlier deletions. removed_cover includes the vertex
        // itself, so compare it with 1+h(N(v)), not h(N(v)).
        const int batch_cover = std::max(removed_cover, cache.scores[selected] + 1);
        dbs_t batch(cache.active.size());
        for (int v = first_vertex(cache.active); v != npos_vertex(); v = next_vertex(cache.active, v))
            if (cache.scores[v] + 1 <= batch_cover) batch.set(v);

        // Freeze the valid neighborhood certificates before any deletion.
        // They remain valid on smaller neighborhoods even when recomputing h
        // there could increase its value. Refresh affected remaining vertices
        // only once, at the start of the next iteration.
        removed_cover = batch_cover;
        cache.remove_batch(batch);
    }
    if (cache.active.none()) run.improve(removed_cover);
    return run.finish();
}
