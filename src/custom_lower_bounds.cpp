#include "upper_bound_improvement.h"
#include "custom_lower_bounds.h"

// Standard library support for heuristic search, random sampling, and logging.
#include <algorithm>
#include <cmath>
#include <iterator>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <limits>
#include <iostream>
#include "output.h"


// Greedy clique construction. The returned vector contains actual vertices, so
// its size is a certified lower bound for the induced subgraph on vertices.
std::vector<int> GreedyMaxDegreeLowerBound::compute_impl(const Graph& graph, const dbs_t& vertices) {
    std::vector<int> clique;
    if (vertices.none()) return clique;
    clique.reserve(vertices.count());

    DegreeBuckets db(graph.get_n_max(), static_cast<int>(vertices.count()) - 1);
    dbs_t candidates = vertices;

    // Initial bucket scores are induced degrees. During pruning they are updated
    // approximately, which is enough for this heuristic choice rule.
    for (int v = first_vertex(vertices); v != npos_vertex(); v = next_vertex(vertices, v)) {
        int degree = static_cast<int>((graph.get_neighborhood(v) & vertices).count());
        db.insert(static_cast<int>(v), degree);
    }

    // candidates is always the common neighborhood of the current clique, so
    // every selected vertex preserves the clique property.
    while (candidates.any() && db.max_present_degree() > 0) {
        int v = db.max_present_key();
        if (v < 0) break;

        clique.push_back(v);

        db.erase(v);
        candidates.reset(static_cast<int>(v));

        dbs_t new_candidates = graph.get_neighborhood(static_cast<int>(v)) & candidates;

        // Remove vertices that are not adjacent to the chosen vertex.
        dbs_t removed = candidates & (~new_candidates);
        candidates = new_candidates;

        // Remaining bucket scores lose the chosen vertex. Edges to other
        // removed vertices are not fully recomputed, by design.
        for (int u = first_vertex(candidates); u != npos_vertex(); u = next_vertex(candidates, u)) {
            db.decr(static_cast<int>(u));
        }
        for (int u = first_vertex(removed); u != npos_vertex(); u = next_vertex(removed, u)) {
            db.erase(static_cast<int>(u));
        }
    }

    // A remaining candidate is adjacent to the whole clique, even if its bucket
    // score is zero, so one final vertex can be added.
    if (candidates.any()) {
        clique.push_back(static_cast<int>(first_vertex(candidates)));
    }

    return clique;
}

namespace {
// Helpers local to this translation unit for simulated annealing clique search.
int random_vertex_from_bitset(const dbs_t& b, std::mt19937& rng) {
    // Uniformly sample a vertex from the set bits in b.
    if (!b.any()) return -1;
    const std::size_t count = b.count();
    std::uniform_int_distribution<std::size_t> pick(0, count - 1);
    std::size_t target = pick(rng);
    for (int v = first_vertex(b); v != npos_vertex(); v = next_vertex(b, v)) {
        if (target == 0) return static_cast<int>(v);
        --target;
    }
    return -1;
}

dbs_t recompute_common_neighbors(const Graph& graph, const dbs_t& vertices, const std::vector<int>& clique) {
    // Rebuild the set of vertices that can be added without breaking the clique.
    dbs_t common = vertices;
    for (int v : clique) {
        common &= graph.get_neighborhood(v);
    }
    return common;
}

dbs_t clique_to_mask(int n_max, const std::vector<int>& clique) {
    // Bitset membership avoids linear scans when constructing add candidates.
    dbs_t mask(static_cast<std::size_t>(n_max));
    for (int v : clique) {
        if (v >= 0) mask.set(static_cast<std::size_t>(v));
    }
    return mask;
}
} // namespace

// Simulated annealing over cliques. The state is always a valid clique; add
// moves increase its size, while accepted remove moves help escape local optima.
std::vector<int> SimulatedAnnealingLowerBound::compute_impl(const Graph& graph, const dbs_t& vertices) {
    std::vector<int> best;
    if (vertices.none() || graph.get_n_current() == 0) return best;

    const int n_max = graph.get_n_max();

    // A nonzero seed makes runs reproducible; seed 0 requests fresh randomness.
    std::mt19937 rng;
    if (seed != 0) {
        rng.seed(seed);
    } else {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd()};
        rng.seed(seq);
    }

    // Number of independent SA runs.
    int restarts_local = restarts <= 0 ? 1 : restarts;
    double avg_best_sum = 0.0;

    // If no iteration count is provided, scale it with the instance size while
    // keeping small and large cases bounded.
    int iters_local = iters_per_restart;
    if (iters_local <= 0) {
        const std::size_t n = vertices.count();
        iters_local = static_cast<int>(n * 50);
        if (iters_local < 1000) iters_local = 1000;
        if (iters_local > 50000) iters_local = 50000;
    }

    // Clamp parameters to safe ranges.
    const double add_prob_clamped = std::min(1.0, std::max(0.0, add_prob));
    double cooling_local = cooling;
    if (cooling_local <= 0.0 || cooling_local >= 1.0) cooling_local = 0.999;

    // Greedy seed used for the first restart.
    GreedyMaxDegreeLowerBound greedy;

    auto build_random_clique = [&](void) {
        // Random greedy construction using the same common-neighborhood invariant.
        std::vector<int> clique;
        clique.reserve(vertices.count());
        dbs_t common = vertices;
        while (common.any()) {
            int v = random_vertex_from_bitset(common, rng);
            if (v < 0) break;
            clique.push_back(v);
            common &= graph.get_neighborhood(v);
            common &= vertices;
        }
        return clique;
    };

    for (int r = 0; r < restarts_local; ++r) {
        // Use the deterministic greedy clique once, then diversify with random
        // greedy starts on later restarts.
        std::vector<int> clique;
        std::vector<int> best_in_restart;
        if (r == 0) {
            clique = greedy.compute_impl(graph, vertices);
            if (clique.empty()) {
                clique = build_random_clique();
            }
        } else {
            clique = build_random_clique();
        }

        // common contains exactly the vertices adjacent to every clique vertex.
        dbs_t clique_mask = clique_to_mask(n_max, clique);
        dbs_t common = recompute_common_neighbors(graph, vertices, clique);

        best_in_restart = clique;
        if (clique.size() > best.size()) best = clique;

        // Annealing temperature.
        double T = t_start;
        if (T <= 0.0) T = 1.0;

        std::uniform_real_distribution<double> urand(0.0, 1.0);

        for (int iter = 0; iter < iters_local; ++iter) {
            // Add candidates must be outside the clique and in its common
            // neighborhood.
            dbs_t add_set = common & (~clique_mask);
            bool can_add = add_set.any();

            // Prefer add moves with probability add_prob, but force add from an
            // empty state whenever possible.
            bool propose_add = false;
            if (can_add) {
                std::bernoulli_distribution try_add(add_prob_clamped);
                propose_add = try_add(rng);
            }
            if (clique.empty() && can_add) {
                propose_add = true;
            }

            if (propose_add && can_add) {
                // Add moves are always accepted because they improve the clique size.
                int v = random_vertex_from_bitset(add_set, rng);
                if (v >= 0) {
                    clique.push_back(v);
                    clique_mask.set(static_cast<std::size_t>(v));
                    common &= graph.get_neighborhood(v);
                    common &= vertices;
                    if (clique.size() > best.size()) best = clique;
                    if (clique.size() > best_in_restart.size()) best_in_restart = clique;
                }
            } else if (!clique.empty()) {
                // When no add move exists, remove a vertex to leave the current
                // maximal clique and search another region.
                bool force_remove = !can_add;

                std::uniform_int_distribution<std::size_t> pick_idx(0, clique.size() - 1);
                const std::size_t idx = pick_idx(rng);
                const int v = clique[idx];

                bool accept = force_remove;
                if (!accept) {
                    // Metropolis rule: occasionally accept a smaller clique,
                    // with decreasing probability as temperature cools.
                    const int old_size = static_cast<int>(clique.size());
                    const int new_size = old_size - 1;
                    const double delta = static_cast<double>(new_size - old_size);
                    const double prob = std::exp(delta / T);
                    accept = urand(rng) < prob;
                }

                if (accept) {
                    // Removal may expose many new add candidates, so recompute
                    // the common neighborhood instead of updating it incrementally.
                    clique[idx] = clique.back();
                    clique.pop_back();
                    clique_mask.reset(static_cast<std::size_t>(v));
                    common = recompute_common_neighbors(graph, vertices, clique);
                    if (clique.size() > best_in_restart.size()) best_in_restart = clique;
                }
            }

            // Geometric cooling.
            if (T > t_end) {
                T = std::max(t_end, T * cooling_local);
            }
        }

        // Accumulate per-restart best for reporting.
        avg_best_sum += static_cast<double>(best_in_restart.size());
    }

    // Report average best size across restarts.
    const double avg_best = avg_best_sum / static_cast<double>(restarts_local);
    output(format_string("SA average clique size over %d runs: %.6g\n",
                         restarts_local, avg_best),
           OutputMode::CONSOLE_FILE);

    return best;
}
