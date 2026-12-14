#include "custom_upper_bounds.h"
#include "config.h"
#include "sdp_certificate.h"

// Standard library support for graph scans, sorting, SDP setup, and DSatur.
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <numeric>
#include <optional>
#include <queue>
#include <tuple>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <regex>
#ifdef USE_SDPA_LIB
  #if defined(_WIN32) || defined(_WIN64)
    #include <io.h>
    #define dup _dup
    #define dup2 _dup2
    #define open _open
    #define close _close
    #define O_WRONLY _O_WRONLY
    #define O_CREAT _O_CREAT
    #define O_TRUNC _O_TRUNC
    #define O_RDWR _O_RDWR
  #else
    #include <unistd.h>
    #include <fcntl.h>
  #endif
// Try common exported symbols; the user can adjust via defines if needed.
extern "C" int sdpa_main(int argc, char** argv);
extern "C" int sdpa(int argc, char** argv);
#endif

// Degree-density bound: a clique of size k implies induced maximum degree at
// least k - 1 and at least k(k - 1)/2 induced edges.
int DegreeDensityUpperBound::compute_impl(const Graph& graph, const dbs_t& vertices) {
    int max_degree = 0;
    int edge_count = 0;
    for (int v  = first_vertex(vertices); v != npos_vertex(); v = next_vertex(vertices, v)) {
        int degree = (graph.get_neighborhood(v) & vertices).count();
        edge_count += degree;
        if(degree > max_degree) max_degree = degree;
    }
    edge_count = edge_count/2;

    // Largest k with k(k - 1)/2 <= edge_count, corrected after floating-point
    // evaluation of the quadratic formula.
    const long long disc = 1LL + 8LL * static_cast<long long>(edge_count);
    int edge_bound = static_cast<int>((1.0 + std::sqrt(static_cast<double>(disc))) * 0.5);
    while ((static_cast<long long>(edge_bound) * (edge_bound - 1)) / 2 > edge_count) --edge_bound;
    while ((static_cast<long long>(edge_bound + 1) * edge_bound) / 2 <= edge_count) ++edge_bound;
    return std::min(max_degree + 1, edge_bound);
}

// Computes the annihilation upper bound on clique size by applying the
// annihilation number to the complement of the induced graph.
int AnnihilationUpperBound::compute_impl(const Graph& graph, const dbs_t& vertices) {
    const int n = static_cast<int>(vertices.count());
    if (n == 0) return 0;

    std::vector<std::pair<int, int>> degree_vertex;
    degree_vertex.reserve(static_cast<std::size_t>(n));

    std::vector<int> degree_counts(static_cast<std::size_t>(n), 0);
    long long degree_sum = 0;

    for (int v = first_vertex(vertices); v != npos_vertex(); v = next_vertex(vertices, v)) {
        const int degree = static_cast<int>((graph.get_neighborhood(v) & vertices).count());
        degree_vertex.emplace_back(degree, v);
        ++degree_counts[static_cast<std::size_t>(degree)];
        degree_sum += degree;
    }

    // Descending degree order in G is ascending degree order in the complement,
    // since deg_complement(v) = n - 1 - deg_G(v).
    std::vector<int> bucket_start(static_cast<std::size_t>(n), 0);
    int next_bucket_pos = 0;
    for (int d = n - 1; d >= 0; --d) {
        bucket_start[static_cast<std::size_t>(d)] = next_bucket_pos;
        next_bucket_pos += degree_counts[static_cast<std::size_t>(d)];
    }

    std::vector<std::pair<int, int>> degree_vertex_sorted(static_cast<std::size_t>(n));
    std::vector<int> bucket_write_pos = bucket_start;
    for (const auto& dv : degree_vertex) {
        const int degree = dv.first;
        const int write_pos = bucket_write_pos[static_cast<std::size_t>(degree)]++;
        degree_vertex_sorted[static_cast<std::size_t>(write_pos)] = dv;
    }

    const long long edge_count =
        degree_sum / 2;
    const long long complement_edge_count =
        (static_cast<long long>(n) * static_cast<long long>(n - 1)) / 2 - edge_count;

    // The annihilation number is the largest prefix whose complement-degree
    // sum is at most the number of complement edges.
    long long complement_degree_prefix_sum = 0;
    int annihilation = 0;
    for (const auto& dv : degree_vertex_sorted) {
        complement_degree_prefix_sum += (n - 1 - dv.first);
        if (complement_degree_prefix_sum <= complement_edge_count) {
            ++annihilation;
        } else {
            break;
        }
    }

    return annihilation;
}

namespace {
// Compact representation of an induced subgraph. SDP and DSatur code use dense
// indices for small matrices while id_of keeps the original graph labels.
struct Induced {
    std::vector<int> id_of;                 // compact index -> original id
    std::vector<int> idx_of;                // original id -> compact index (or -1)
    std::vector<std::vector<char>> adj;     // adjacency over compact indices
    std::vector<std::vector<int>> neighbors;// adjacency list over compact indices
    std::vector<int> deg;                   // induced degrees over compact indices
    int edge_count = 0;
};

static Induced build_induced(const Graph& G, const dbs_t& vertices) {
    Induced H;

    // Compact active vertices into indices 0, ..., n - 1.
    H.id_of.reserve(static_cast<std::size_t>(vertices.count()));
    for (int v = first_vertex(vertices); v != npos_vertex(); v = next_vertex(vertices, v)) H.id_of.push_back(v);
    const int n = (int)H.id_of.size();
    int max_id = 0;
    for (int v : H.id_of) max_id = std::max(max_id, v);
    H.idx_of.assign(max_id + 1, -1);
    for (int i = 0; i < n; ++i) H.idx_of[H.id_of[i]] = i;
    H.adj.assign(n, std::vector<char>(n, 0));
    H.neighbors.assign(n, std::vector<int>());
    H.deg.assign(n, 0);

    // Fill both an adjacency matrix and adjacency lists. The matrix is useful
    // for SDP constraints, while DSatur iterates over neighbor lists.
    for (int i = 0; i < n; ++i) {
        const int u = H.id_of[i];
        const dbs_t& neighborhood = G.get_neighborhood(u);
        for (int v = first_vertex(neighborhood); v != npos_vertex(); v = next_vertex(neighborhood, v)) {
            if (!vertices.test(static_cast<std::size_t>(v))) continue;
            const int j = H.idx_of[v];
            if (j <= i) continue;
            H.adj[i][j] = H.adj[j][i] = 1;
            H.neighbors[i].push_back(j);
            H.neighbors[j].push_back(i);
            ++H.deg[i];
            ++H.deg[j];
            ++H.edge_count;
        }
    }
    return H;
}

} // anonymous namespace

// Greedy DSatur coloring upper bound. Any proper coloring gives an upper bound
// on clique size, because every clique needs distinct colors.
int DSaturUpperBound::compute_impl(const Graph& G, const dbs_t& vertices) {
    if (vertices.empty()) return 0;
    Induced H = build_induced(G, vertices);
    const int n = (int)H.id_of.size();
    if (n <= 1) return n;

    std::vector<int> color(n, -1);
    std::vector<int> sat_deg(n, 0);
    std::vector<dbs_t> neigh_colors;
    neigh_colors.reserve(static_cast<std::size_t>(n));
    for (int u = 0; u < n; ++u) {
        neigh_colors.emplace_back(static_cast<std::size_t>(n));
    }

    // Priority: maximum saturation degree, then maximum induced degree, then
    // smaller compact index. Stale queue entries are discarded in select_vertex.
    std::priority_queue<std::tuple<int, int, int>> candidates;
    for (int u = 0; u < n; ++u) {
        candidates.emplace(0, H.deg[u], -u);
    }

    int colored = 0, used_colors = 0;
    auto select_vertex = [&]() {
        while (!candidates.empty()) {
            const auto [sat, degree, neg_u] = candidates.top();
            candidates.pop();
            const int u = -neg_u;
            if (color[u] != -1) continue;
            if (sat != sat_deg[u] || degree != H.deg[u]) continue;
            return u;
        }
        return -1;
    };

    while (colored < n) {
        int u = select_vertex();
        if (u == -1) {
            throw std::runtime_error("DSatur internal error: no uncolored vertex available.");
        }
        int c = 0;
        // Assign the smallest color not already used by colored neighbors.
        while (c < used_colors && neigh_colors[u].test(static_cast<std::size_t>(c))) ++c;
        color[u] = c;
        if (c == used_colors) ++used_colors;
        ++colored;

        // Newly colored u can increase the saturation degree of each
        // uncolored neighbor by at most one.
        for (int v : H.neighbors[u]) {
            if (color[v] != -1) continue;
            if (!neigh_colors[v].test(static_cast<std::size_t>(c))) {
                neigh_colors[v].set(static_cast<std::size_t>(c));
                ++sat_deg[v];
                candidates.emplace(sat_deg[v], H.deg[v], -v);
            }
        }
    }
    return used_colors;
}

// ====================== MOSEK =============================

#include <mosek.h>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>
#include <thread>


// Reuse one MOSEK environment across calls to avoid repeated setup cost. This
// is suitable for the standalone experiment runner; library use would need
// explicit cleanup and stronger lifetime control.
static MSKenv_t global_env = nullptr;
static bool global_env_ready = false;

namespace {

enum class SdpBoundMode {
    LovaszTheta,
    VectorColoring
};

struct ThetaStopData {
    // These intermediate objectives are stopping estimates, not certified
    // enclosures. The returned bound is verified separately after termination.
    double best_L = -std::numeric_limits<double>::infinity();
    double best_U =  std::numeric_limits<double>::infinity();
    int decided_floor = -1;      // candidate from the same-floor stopping rule
    bool stopped_by_gap = false; // set if we terminate due to (U-L) <= GAP_TOL
};

static int MSKAPI theta_callback(MSKtask_t        /*task*/,
                                 MSKuserhandle_t  handle,
                                 MSKcallbackcodee caller,
                                 const MSKrealt*  douinf,
                                 const MSKint32t* /*intinf*/,
                                 const MSKint64t* /*lintinf*/) {
    if (caller != MSK_CALLBACK_INTPNT) return 0;

    auto* data = static_cast<ThetaStopData*>(handle);
    if (!data) return 0;

    const double pobj = douinf[MSK_DINF_INTPNT_PRIMAL_OBJ];
    const double dobj = douinf[MSK_DINF_INTPNT_DUAL_OBJ];
    if (!std::isfinite(pobj) || !std::isfinite(dobj)) return 0;

    const double L = std::min(pobj, dobj);
    const double U = std::max(pobj, dobj);
    data->best_L = std::max(data->best_L, L);
    data->best_U = std::min(data->best_U, U);

    if (!std::isfinite(data->best_L) || !std::isfinite(data->best_U)) return 0;

    // Keep the existing stopping rule. Agreement is only a signal to stop;
    // it is not evidence of primal or dual feasibility.
    const double fl = std::floor(data->best_L + 1e-9);
    const double fu = std::floor(data->best_U + 1e-9);
    if (fl == fu) {
        data->decided_floor = static_cast<int>(std::max(0.0, std::min(
            fu, static_cast<double>(std::numeric_limits<int>::max()))));
        return 1;
    }

    // Condition 2: absolute primal-dual gap.
    constexpr double GAP_TOL = 1e-2;
    if ((data->best_U - data->best_L) <= GAP_TOL) {
        data->stopped_by_gap = true;
        return 1;
    }

    return 0;
}

// MOSEK stores symmetric matrix coefficients separately and refers to them by
// index in objective and constraint rows.
static MSKrescodee append_symmat(MSKtask_t task,
                                 MSKint32t dim,
                                 const std::vector<MSKint32t>& subi,
                                 const std::vector<MSKint32t>& subj,
                                 const std::vector<MSKrealt>& val,
                                 MSKint64t* symmat_idx_out) {
    const MSKint64t nz = static_cast<MSKint64t>(subi.size());
    return MSK_appendsparsesymmat(task, dim, nz, subi.data(), subj.data(), val.data(), symmat_idx_out);
}

static void check_mosek(MSKrescodee rc, const char* msg) {
    if (rc != MSK_RES_OK) throw std::runtime_error(msg);
}

static void ensure_global_env() {
    if (global_env_ready) return;
    check_mosek(MSK_makeenv(&global_env, nullptr), "MOSEK: MSK_makeenv failed.");
    global_env_ready = true;
}

static MSKtask_t create_mosek_task(int num_threads, int max_iters) {
    ensure_global_env();

    MSKtask_t task = nullptr;
    check_mosek(MSK_maketask(global_env, 0, 0, &task), "MOSEK: MSK_maketask failed.");

    check_mosek(MSK_putintparam(task, MSK_IPAR_LOG, 0), "MOSEK: MSK_IPAR_LOG failed.");
    const int thread_limit = (num_threads > 0) ? num_threads : MOSEK_THREAD_LIMIT;
    check_mosek(MSK_putintparam(task, MSK_IPAR_NUM_THREADS, thread_limit),
                "MOSEK: setting thread count failed.");
    if (max_iters > 0) {
        check_mosek(MSK_putintparam(task, MSK_IPAR_INTPNT_MAX_ITERATIONS, max_iters),
                    "MOSEK: setting iteration limit failed.");
    }
    return task;
}

static int clamp_ub(int ub, int n) {
    if (ub < 0) return 0;
    if (ub > n) return n;
    return ub;
}

static int suggested_integer_ub(MSKtask_t task, const ThetaStopData& cb, int n) {
    // This reproduces the previous integer choice only as a verification target.
    if (cb.decided_floor >= 0) return clamp_ub(cb.decided_floor, n);

    double pobj = std::numeric_limits<double>::quiet_NaN();
    double dobj = std::numeric_limits<double>::quiet_NaN();
    MSK_getdouinf(task, MSK_DINF_INTPNT_PRIMAL_OBJ, &pobj);
    MSK_getdouinf(task, MSK_DINF_INTPNT_DUAL_OBJ, &dobj);

    double U = cb.best_U;
    if (!std::isfinite(U)) {
        if (std::isfinite(pobj) && std::isfinite(dobj)) U = std::max(pobj, dobj);
        else if (std::isfinite(pobj)) U = pobj;
        else if (std::isfinite(dobj)) U = dobj;
        else U = static_cast<double>(n);
    }

    const double candidate = cb.stopped_by_gap ? std::ceil(U - 1e-9) : std::floor(U + 1e-9);
    if (!std::isfinite(candidate)) return n;
    return static_cast<int>(std::max(0.0, std::min(candidate, static_cast<double>(n))));
}

static int extract_verified_integer_ub(MSKtask_t task, const ThetaStopData& cb,
                                      const Induced& H, SdpBoundMode mode) {
    const int n = static_cast<int>(H.id_of.size());
    if (n <= 1) return n;
    // This bound is valid independently of the solver or certificate data.
    const int fallback = std::min(n, 1 + *std::max_element(H.deg.begin(), H.deg.end()));
    const int suggested = suggested_integer_ub(task, cb, n);
    if (suggested >= fallback) return fallback;

    MSKbooleant defined = 0;
    MSKsolstae status = MSK_SOL_STA_UNKNOWN;
    if (MSK_solutiondef(task, MSK_SOL_ITR, &defined) != MSK_RES_OK || !defined ||
        MSK_getsolsta(task, MSK_SOL_ITR, &status) != MSK_RES_OK) return fallback;
    if (status == MSK_SOL_STA_PRIM_INFEAS_CER || status == MSK_SOL_STA_DUAL_INFEAS_CER ||
        status == MSK_SOL_STA_PRIM_ILLPOSED_CER || status == MSK_SOL_STA_DUAL_ILLPOSED_CER)
        return fallback;

    sdp_certificate::Matrix certificate(n);
    if (mode == SdpBoundMode::LovaszTheta) {
        const std::size_t constraints = 1 + static_cast<std::size_t>(n) * (n - 1) / 2 - H.edge_count;
        std::vector<double> y(constraints);
        if (MSK_gety(task, MSK_SOL_ITR, y.data()) != MSK_RES_OK) return fallback;
        // For the maximization SDP the dual slack is t*I + sum(y_e*A_e) - J.
        // A_e has two off-diagonal ones in the existing model. The trace
        // multiplier t is replaced by a verified threshold inside Matrix.
        int constraint = 1;
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                if (H.adj[i][j]) certificate.set(j, i, -1.0);
                else certificate.set_difference(j, i, y[constraint++], 1.0);
            }
        }
    } else {
        // The minimization SDP needs a primal certificate. Keep its free
        // non-edge entries, impose edge entries -1 exactly, and replace the
        // diagonal by the verified t-1 threshold. Thus every affine constraint
        // is satisfied exactly by the reconstructed certificate.
        std::vector<double> x(static_cast<std::size_t>(n) * (n + 1) / 2);
        if (MSK_getbarxj(task, MSK_SOL_ITR, 0, x.data()) != MSK_RES_OK) return fallback;
        std::size_t index = 0;
        for (int column = 0; column < n; ++column) {
            ++index; // the diagonal is supplied by the verifier
            for (int row = column + 1; row < n; ++row, ++index)
                certificate.set(row, column, H.adj[row][column] ? -1.0 : x[index]);
        }
    }
    return certificate.verified_upper_bound(global_env, suggested, fallback);
}

static int count_edges(const Induced& H) {
    return H.edge_count;
}

static double edge_density(const Induced& H, int edge_count = -1) {
    const int n = static_cast<int>(H.id_of.size());
    if (n <= 1) return 0.0;
    const long long max_edges = (static_cast<long long>(n) * static_cast<long long>(n - 1)) / 2;
    if (edge_count < 0) edge_count = count_edges(H);
    const long long edges = static_cast<long long>(edge_count);
    return static_cast<double>(edges) / static_cast<double>(max_edges);
}

static int solve_lovasz_theta(const Induced& H, int num_threads, int max_iters) {
    const int n = static_cast<int>(H.id_of.size());
    if (n <= 1) return n;

    // Lovasz theta formulation for clique upper bounds: maximize <J, X> with
    // trace(X)=1 and X_ij=0 for non-edges of the original graph.
    MSKtask_t task = create_mosek_task(num_threads, max_iters);
    try {
        const MSKint32t dim = static_cast<MSKint32t>(n);
        check_mosek(MSK_appendbarvars(task, 1, &dim), "MOSEK: MSK_appendbarvars failed.");

        int num_non_edges = 0;
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                if (!H.adj[i][j]) ++num_non_edges;
            }
        }

        const int num_con = 1 + num_non_edges;
        check_mosek(MSK_appendcons(task, static_cast<MSKint32t>(num_con)),
                    "MOSEK: MSK_appendcons failed.");

        // Constraint row 0 is trace(X)=1; remaining rows force X_ij=0 on
        // non-edges.
        check_mosek(MSK_putconbound(task, 0, MSK_BK_FX, 1.0, 1.0),
                    "MOSEK: trace bound failed.");
        for (int k = 1; k < num_con; ++k) {
            check_mosek(MSK_putconbound(task, static_cast<MSKint32t>(k), MSK_BK_FX, 0.0, 0.0),
                        "MOSEK: zero constraint bound failed.");
        }

        std::vector<MSKint32t> C_i;
        std::vector<MSKint32t> C_j;
        std::vector<MSKrealt> C_v;
        C_i.reserve(static_cast<std::size_t>(n) * static_cast<std::size_t>(n + 1) / 2);
        C_j.reserve(static_cast<std::size_t>(n) * static_cast<std::size_t>(n + 1) / 2);
        C_v.reserve(static_cast<std::size_t>(n) * static_cast<std::size_t>(n + 1) / 2);

        // Objective matrix J, stored in lower-triangular sparse form.
        for (int i = 0; i < n; ++i) {
            C_i.push_back(static_cast<MSKint32t>(i));
            C_j.push_back(static_cast<MSKint32t>(i));
            C_v.push_back(1.0);
            for (int j = 0; j < i; ++j) {
                C_i.push_back(static_cast<MSKint32t>(i));
                C_j.push_back(static_cast<MSKint32t>(j));
                C_v.push_back(1.0);
            }
        }

        MSKint64t C_idx = -1;
        check_mosek(append_symmat(task, dim, C_i, C_j, C_v, &C_idx),
                    "MOSEK: appendsparsesymmat(C) failed.");
        {
            MSKint64t sub = C_idx;
            MSKrealt val = 1.0;
            check_mosek(MSK_putbarcj(task, 0, 1, &sub, &val), "MOSEK: MSK_putbarcj failed.");
        }
        check_mosek(MSK_putobjsense(task, MSK_OBJECTIVE_SENSE_MAXIMIZE),
                    "MOSEK: objective sense failed.");

        std::vector<MSKint32t> I_i(static_cast<std::size_t>(n));
        std::vector<MSKint32t> I_j(static_cast<std::size_t>(n));
        std::vector<MSKrealt> I_v(static_cast<std::size_t>(n), 1.0);
        for (int i = 0; i < n; ++i) {
            I_i[static_cast<std::size_t>(i)] = static_cast<MSKint32t>(i);
            I_j[static_cast<std::size_t>(i)] = static_cast<MSKint32t>(i);
        }

        MSKint64t I_idx = -1;
        check_mosek(append_symmat(task, dim, I_i, I_j, I_v, &I_idx),
                    "MOSEK: appendsparsesymmat(I) failed.");
        {
            // <I, X> = trace(X).
            MSKint64t sub = I_idx;
            MSKrealt val = 1.0;
            check_mosek(MSK_putbaraij(task, 0, 0, 1, &sub, &val),
                        "MOSEK: MSK_putbaraij(trace) failed.");
        }

        int row = 1;
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                if (H.adj[i][j]) continue;

                // One row per non-edge enforces the corresponding off-diagonal
                // entry of X to be zero.
                std::vector<MSKint32t> E_i(1, static_cast<MSKint32t>(j));
                std::vector<MSKint32t> E_j(1, static_cast<MSKint32t>(i));
                std::vector<MSKrealt> E_v(1, 1.0);

                MSKint64t E_idx = -1;
                check_mosek(append_symmat(task, dim, E_i, E_j, E_v, &E_idx),
                            "MOSEK: appendsparsesymmat(E_ij) failed.");

                MSKint64t sub = E_idx;
                MSKrealt val = 1.0;
                check_mosek(MSK_putbaraij(task, static_cast<MSKint32t>(row), 0, 1, &sub, &val),
                            "MOSEK: MSK_putbaraij(zero) failed.");
                ++row;
            }
        }

        ThetaStopData cb;
        check_mosek(MSK_putcallbackfunc(task, theta_callback, static_cast<MSKuserhandle_t>(&cb)),
                    "MOSEK: callback setup failed.");
        check_mosek(MSK_optimizetrm(task, nullptr), "MOSEK: theta optimization failed.");

        const int ub = extract_verified_integer_ub(task, cb, H, SdpBoundMode::LovaszTheta);
        MSK_deletetask(&task);
        return ub;
    } catch (...) {
        MSK_deletetask(&task);
        throw;
    }
}

static int solve_vector_coloring(const Induced& H, int num_threads, int max_iters) {
    const int n = static_cast<int>(H.id_of.size());
    if (n <= 1) return n;

    // Strict vector coloring SDP. The optimum is an upper bound on the clique
    // number and is useful on sparse graphs where the theta formulation would
    // have many non-edge constraints.
    MSKtask_t task = create_mosek_task(num_threads, max_iters);
    try {
        const MSKint32t dim = static_cast<MSKint32t>(n);
        check_mosek(MSK_appendbarvars(task, 1, &dim), "MOSEK: MSK_appendbarvars failed.");

        check_mosek(MSK_appendvars(task, 1), "MOSEK: MSK_appendvars failed.");
        check_mosek(MSK_putvarbound(task, 0, MSK_BK_LO, 1.0, 0.0),
                    "MOSEK: variable bound for vector coloring failed.");
        check_mosek(MSK_putcj(task, 0, 1.0), "MOSEK: objective coefficient failed.");
        check_mosek(MSK_putobjsense(task, MSK_OBJECTIVE_SENSE_MINIMIZE),
                    "MOSEK: objective sense failed.");

        const int m = count_edges(H);
        const int num_con = n + m;
        check_mosek(MSK_appendcons(task, static_cast<MSKint32t>(num_con)),
                    "MOSEK: MSK_appendcons failed.");

        // Rows 0..n-1 encode X_ii - t = -1, i.e. X_ii = t - 1.
        for (int i = 0; i < n; ++i) {
            check_mosek(MSK_putconbound(task, static_cast<MSKint32t>(i), MSK_BK_FX, -1.0, -1.0),
                        "MOSEK: diagonal constraint bound failed.");
            check_mosek(MSK_putaij(task, static_cast<MSKint32t>(i), 0, -1.0),
                        "MOSEK: diagonal linear coefficient failed.");
        }
        // Remaining rows encode X_ij = -1 for graph edges.
        for (int row = n; row < num_con; ++row) {
            check_mosek(MSK_putconbound(task, static_cast<MSKint32t>(row), MSK_BK_FX, -1.0, -1.0),
                        "MOSEK: edge constraint bound failed.");
        }

        for (int i = 0; i < n; ++i) {
            std::vector<MSKint32t> D_i(1, static_cast<MSKint32t>(i));
            std::vector<MSKint32t> D_j(1, static_cast<MSKint32t>(i));
            std::vector<MSKrealt> D_v(1, 1.0);
            MSKint64t D_idx = -1;
            check_mosek(append_symmat(task, dim, D_i, D_j, D_v, &D_idx),
                        "MOSEK: appendsparsesymmat(diagonal) failed.");

            MSKint64t sub = D_idx;
            MSKrealt val = 1.0;
            check_mosek(MSK_putbaraij(task, static_cast<MSKint32t>(i), 0, 1, &sub, &val),
                        "MOSEK: diagonal bar coefficient failed.");
        }

        int row = n;
        for (int i = 0; i < n; ++i) {
            for (int j = i + 1; j < n; ++j) {
                if (!H.adj[i][j]) continue;

                std::vector<MSKint32t> E_i(1, static_cast<MSKint32t>(j));
                std::vector<MSKint32t> E_j(1, static_cast<MSKint32t>(i));
                // For off-diagonal entries, 0.5 gives <E_ij, X> = X_ij.
                std::vector<MSKrealt> E_v(1, 0.5);
                MSKint64t E_idx = -1;
                check_mosek(append_symmat(task, dim, E_i, E_j, E_v, &E_idx),
                            "MOSEK: appendsparsesymmat(edge) failed.");

                MSKint64t sub = E_idx;
                MSKrealt val = 1.0;
                check_mosek(MSK_putbaraij(task, static_cast<MSKint32t>(row), 0, 1, &sub, &val),
                            "MOSEK: edge bar coefficient failed.");
                ++row;
            }
        }

        ThetaStopData cb;
        check_mosek(MSK_putcallbackfunc(task, theta_callback, static_cast<MSKuserhandle_t>(&cb)),
                    "MOSEK: callback setup failed.");
        check_mosek(MSK_optimizetrm(task, nullptr), "MOSEK: vector-color optimization failed.");

        const int ub = extract_verified_integer_ub(task, cb, H, SdpBoundMode::VectorColoring);
        MSK_deletetask(&task);
        return ub;
    } catch (...) {
        MSK_deletetask(&task);
        throw;
    }
}

static int solve_sdp_bound(const Induced& H, int num_threads, int max_iters, SdpBoundMode mode) {
    if (mode == SdpBoundMode::LovaszTheta) {
        return solve_lovasz_theta(H, num_threads, max_iters);
    }
    return solve_vector_coloring(H, num_threads, max_iters);
}

} // namespace

int MosekThetaUpperBound::compute_impl(const Graph& G, const dbs_t& vertices) {
    if (vertices.empty()) return 0;
    Induced H = build_induced(G, vertices);
    const int n = static_cast<int>(H.id_of.size());
    if (n <= 1) return n;
    const int edge_count = count_edges(H);
    const long long complement_edge_count = (1LL * n * (n - 1)) / 2 - edge_count;

    // The theta model creates one zero constraint for each complement edge.
    if (MOSEK_EDGE_LIMIT && complement_edge_count > MOSEK_EDGE_LIMIT) {
        throw std::runtime_error(
            std::string("Lovasz SDP aborted: complement graph has more than ") +
            std::to_string(MOSEK_EDGE_LIMIT) + " edges.");
    }
    return solve_sdp_bound(H, this->num_threads, this->max_iters, SdpBoundMode::LovaszTheta);
}

int MosekVectorColorUpperBound::compute_impl(const Graph& G, const dbs_t& vertices) {
    if (vertices.empty()) return 0;
    Induced H = build_induced(G, vertices);
    const int n = static_cast<int>(H.id_of.size());
    if (n <= 1) return n;
    const int edge_count = count_edges(H);

    // The vector-coloring model creates one edge constraint for each graph edge.
    if (MOSEK_EDGE_LIMIT && edge_count > MOSEK_EDGE_LIMIT) {
        throw std::runtime_error(
            std::string("Vector-coloring SDP aborted: graph has more than ") +
            std::to_string(MOSEK_EDGE_LIMIT) + " edges.");
    }
    return solve_sdp_bound(H, this->num_threads, this->max_iters, SdpBoundMode::VectorColoring);
}

int MosekSdpUpperBound::compute_impl(const Graph& G, const dbs_t& vertices) {
    if (vertices.empty()) return 0;
    Induced H = build_induced(G, vertices);
    const int n = static_cast<int>(H.id_of.size());
    if (n <= 1) return n;
    const int edge_count = count_edges(H);
    const long long complement_edge_count = (1LL * n * (n - 1)) / 2 - edge_count;

    const double threshold =
        (this->density_threshold >= 0.0 && this->density_threshold <= 1.0) ? this->density_threshold : 0.5;
    const double density = edge_density(H, edge_count);

    // Sparse graphs have fewer edge constraints, so vector coloring is cheaper;
    // dense graphs have fewer non-edge constraints, so Lovasz theta is cheaper.
    const SdpBoundMode mode =
        (density < threshold) ? SdpBoundMode::VectorColoring : SdpBoundMode::LovaszTheta;
    if (MOSEK_EDGE_LIMIT && mode == SdpBoundMode::VectorColoring && edge_count > MOSEK_EDGE_LIMIT) {
        throw std::runtime_error(
            std::string("SDP upper bound aborted: selected vector-coloring SDP has more than ") +
            std::to_string(MOSEK_EDGE_LIMIT) + " edges.");
    }
    if (MOSEK_EDGE_LIMIT && mode == SdpBoundMode::LovaszTheta && complement_edge_count > MOSEK_EDGE_LIMIT) {
        throw std::runtime_error(
            std::string("SDP upper bound aborted: selected Lovasz SDP has more than ") +
            std::to_string(MOSEK_EDGE_LIMIT) + " complement edges.");
    }
    return solve_sdp_bound(H, this->num_threads, this->max_iters, mode);
}
