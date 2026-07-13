#include <mosek.h>

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

struct Edge {
  long long u;
  long long v;
};

struct Graph {
  int n = 0;
  long long edge_count = 0;
  std::vector<unsigned char> adj;

  bool has_edge(int u, int v) const {
    return adj[static_cast<std::size_t>(u) * static_cast<std::size_t>(n) +
               static_cast<std::size_t>(v)] != 0;
  }
};

std::string trim(const std::string &s) {
  const char *ws = " \t\r\n";
  const std::size_t begin = s.find_first_not_of(ws);
  if (begin == std::string::npos) {
    return "";
  }
  const std::size_t end = s.find_last_not_of(ws);
  return s.substr(begin, end - begin + 1);
}

std::vector<std::string> split(const std::string &line) {
  std::istringstream in(line);
  std::vector<std::string> tokens;
  std::string token;
  while (in >> token) {
    tokens.push_back(token);
  }
  return tokens;
}

bool parse_ll(const std::string &s, long long &value) {
  char *end = nullptr;
  errno = 0;
  const long long parsed = std::strtoll(s.c_str(), &end, 10);
  if (end == s.c_str() || *end != '\0' || errno == ERANGE) {
    return false;
  }
  value = parsed;
  return true;
}

std::string strip_inline_comment(std::string line) {
  const std::size_t hash = line.find('#');
  const std::size_t percent = line.find('%');
  std::size_t cut = std::string::npos;
  if (hash != std::string::npos) {
    cut = hash;
  }
  if (percent != std::string::npos) {
    cut = std::min(cut, percent);
  }
  if (cut != std::string::npos) {
    line.resize(cut);
  }
  return trim(line);
}

bool file_exists(const std::string &path) {
  struct stat st;
  return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string executable_dir(const char *argv0) {
#ifdef __linux__
  char buffer[PATH_MAX];
  const ssize_t len = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
  if (len > 0) {
    buffer[len] = '\0';
    std::string path(buffer);
    const std::size_t pos = path.find_last_of('/');
    return pos == std::string::npos ? "." : path.substr(0, pos);
  }
#endif
  std::string path = argv0 == nullptr ? "" : argv0;
  const std::size_t pos = path.find_last_of('/');
  if (pos == std::string::npos) {
    return ".";
  }
  if (pos == 0) {
    return "/";
  }
  return path.substr(0, pos);
}

std::string timestamp(std::chrono::system_clock::time_point t) {
  const std::time_t as_time_t = std::chrono::system_clock::to_time_t(t);
  std::tm tm{};
  localtime_r(&as_time_t, &tm);
  std::ostringstream out;
  out << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
  return out.str();
}

std::string format_elapsed(std::chrono::steady_clock::duration elapsed) {
  const auto millis =
      std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
  const long long total_seconds = millis / 1000;
  const long long hours = total_seconds / 3600;
  const long long minutes = (total_seconds / 60) % 60;
  const long long seconds = total_seconds % 60;

  std::ostringstream out;
  out << std::setfill('0') << std::setw(2) << hours << ':' << std::setw(2)
      << minutes << ':' << std::setw(2) << seconds << '.'
      << std::setw(3) << (millis % 1000);
  out << std::setfill(' ') << " (" << std::fixed << std::setprecision(3)
      << (static_cast<double>(millis) / 1000.0) << " seconds)";
  return out.str();
}

void check_mosek(MSKrescodee code, const std::string &where) {
  if (code == MSK_RES_OK) {
    return;
  }
  char symname[MSK_MAX_STR_LEN];
  char desc[MSK_MAX_STR_LEN];
  MSK_getcodedesc(code, symname, desc);
  std::ostringstream msg;
  msg << where << " failed: " << symname << " - " << desc;
  throw std::runtime_error(msg.str());
}

Graph build_graph(long long declared_n, const std::vector<Edge> &raw_edges,
                  bool force_one_based) {
  if (declared_n < 0 ||
      declared_n > static_cast<long long>(std::numeric_limits<int>::max())) {
    throw std::runtime_error("invalid number of vertices");
  }

  bool has_zero = false;
  long long max_label = -1;
  for (const Edge &e : raw_edges) {
    has_zero = has_zero || e.u == 0 || e.v == 0;
    max_label = std::max(max_label, std::max(e.u, e.v));
  }

  const bool one_based = force_one_based || !has_zero;
  long long n = declared_n;
  if (n == 0 && !raw_edges.empty()) {
    n = one_based ? max_label : max_label + 1;
  }
  if (n <= 0 ||
      n > static_cast<long long>(std::numeric_limits<int>::max())) {
    throw std::runtime_error("could not determine a positive vertex count");
  }

  if (n > 100000) {
    throw std::runtime_error("graph is too large for a dense adjacency matrix");
  }

  Graph graph;
  graph.n = static_cast<int>(n);
  graph.adj.assign(static_cast<std::size_t>(graph.n) *
                       static_cast<std::size_t>(graph.n),
                   0);

  for (const Edge &raw : raw_edges) {
    long long u = raw.u;
    long long v = raw.v;
    if (one_based) {
      --u;
      --v;
    }
    if (u == v) {
      continue;
    }
    if (u < 0 || v < 0 || u >= n || v >= n) {
      std::ostringstream msg;
      msg << "edge endpoint outside vertex range: " << raw.u << ' ' << raw.v;
      throw std::runtime_error(msg.str());
    }
    const std::size_t uv =
        static_cast<std::size_t>(u) * static_cast<std::size_t>(graph.n) +
        static_cast<std::size_t>(v);
    const std::size_t vu =
        static_cast<std::size_t>(v) * static_cast<std::size_t>(graph.n) +
        static_cast<std::size_t>(u);
    if (graph.adj[uv] == 0) {
      graph.adj[uv] = 1;
      graph.adj[vu] = 1;
      ++graph.edge_count;
    }
  }

  return graph;
}

bool is_adjacency_matrix(const std::vector<std::vector<long long>> &rows) {
  if (rows.empty() || rows.size() > static_cast<std::size_t>(
                                      std::numeric_limits<int>::max())) {
    return false;
  }
  const std::size_t n = rows.size();
  for (const auto &row : rows) {
    if (row.size() != n) {
      return false;
    }
    for (const long long value : row) {
      if (value != 0 && value != 1) {
        return false;
      }
    }
  }
  return true;
}

Graph build_from_adjacency_matrix(
    const std::vector<std::vector<long long>> &rows) {
  Graph graph;
  graph.n = static_cast<int>(rows.size());
  graph.adj.assign(static_cast<std::size_t>(graph.n) *
                       static_cast<std::size_t>(graph.n),
                   0);
  for (int i = 0; i < graph.n; ++i) {
    for (int j = i + 1; j < graph.n; ++j) {
      if (rows[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] != 0 ||
          rows[static_cast<std::size_t>(j)][static_cast<std::size_t>(i)] != 0) {
        graph.adj[static_cast<std::size_t>(i) *
                      static_cast<std::size_t>(graph.n) +
                  static_cast<std::size_t>(j)] = 1;
        graph.adj[static_cast<std::size_t>(j) *
                      static_cast<std::size_t>(graph.n) +
                  static_cast<std::size_t>(i)] = 1;
        ++graph.edge_count;
      }
    }
  }
  return graph;
}

std::vector<Edge>
edge_rows(const std::vector<std::vector<long long>> &rows,
          std::size_t begin) {
  std::vector<Edge> edges;
  for (std::size_t i = begin; i < rows.size(); ++i) {
    if (rows[i].size() >= 2) {
      edges.push_back({rows[i][0], rows[i][1]});
    }
  }
  return edges;
}

bool looks_like_header(const std::vector<std::vector<long long>> &rows) {
  if (rows.empty() || rows[0].size() != 2 || rows[0][0] <= 0 ||
      rows[0][1] < 0) {
    return false;
  }
  const long long n = rows[0][0];
  const long long m = rows[0][1];
  long long edge_rows_seen = 0;
  long long max_endpoint = -1;
  for (std::size_t i = 1; i < rows.size(); ++i) {
    if (rows[i].size() >= 2) {
      ++edge_rows_seen;
      max_endpoint = std::max(max_endpoint, std::max(rows[i][0], rows[i][1]));
    }
  }
  return edge_rows_seen == m && (max_endpoint < 0 || max_endpoint <= n);
}

Graph read_graph(const std::string &path) {
  std::ifstream input(path);
  if (!input) {
    throw std::runtime_error("could not open graph file: " + path);
  }

  bool dimacs = false;
  long long declared_n = 0;
  std::vector<Edge> dimacs_edges;
  std::vector<std::vector<long long>> numeric_rows;

  std::string line;
  while (std::getline(input, line)) {
    line = strip_inline_comment(line);
    if (line.empty()) {
      continue;
    }

    const std::vector<std::string> tokens = split(line);
    if (tokens.empty()) {
      continue;
    }

    if (tokens[0] == "c" || tokens[0] == "C") {
      continue;
    }

    if ((tokens[0] == "p" || tokens[0] == "P") && tokens.size() >= 4) {
      long long n = 0;
      if (!parse_ll(tokens[2], n)) {
        throw std::runtime_error("invalid DIMACS vertex count");
      }
      declared_n = n;
      dimacs = true;
      continue;
    }

    if ((tokens[0] == "e" || tokens[0] == "E" || tokens[0] == "a" ||
         tokens[0] == "A") &&
        tokens.size() >= 3) {
      long long u = 0;
      long long v = 0;
      if (!parse_ll(tokens[1], u) || !parse_ll(tokens[2], v)) {
        throw std::runtime_error("invalid edge line");
      }
      dimacs_edges.push_back({u, v});
      continue;
    }

    std::vector<long long> row;
    bool all_integer = true;
    for (const std::string &token : tokens) {
      long long value = 0;
      if (!parse_ll(token, value)) {
        all_integer = false;
        break;
      }
      row.push_back(value);
    }

    if (all_integer) {
      numeric_rows.push_back(row);
    } else if (tokens.size() >= 2) {
      long long u = 0;
      long long v = 0;
      if (parse_ll(tokens[0], u) && parse_ll(tokens[1], v)) {
        numeric_rows.push_back({u, v});
      }
    }
  }

  if (dimacs) {
    return build_graph(declared_n, dimacs_edges, true);
  }

  if (numeric_rows.empty()) {
    throw std::runtime_error("graph file contains no recognizable graph data");
  }

  if (is_adjacency_matrix(numeric_rows)) {
    return build_from_adjacency_matrix(numeric_rows);
  }

  if (numeric_rows[0].size() == 1) {
    return build_graph(numeric_rows[0][0], edge_rows(numeric_rows, 1), false);
  }

  if (looks_like_header(numeric_rows)) {
    return build_graph(numeric_rows[0][0], edge_rows(numeric_rows, 1), false);
  }

  return build_graph(0, edge_rows(numeric_rows, 0), false);
}

long long complement_edges(const Graph &graph) {
  long long count = 0;
  for (int i = 0; i < graph.n; ++i) {
    for (int j = i + 1; j < graph.n; ++j) {
      if (!graph.has_edge(i, j)) {
        ++count;
      }
    }
  }
  return count;
}

double solve_lovasz_theta_complement(const Graph &graph, int threads,
                                     const std::string &license_path) {
  MSKenv_t env = nullptr;
  MSKtask_t task = nullptr;
  try {
    check_mosek(MSK_makeenv(&env, nullptr), "MSK_makeenv");
    if (!license_path.empty()) {
      check_mosek(MSK_putlicensepath(env, license_path.c_str()),
                  "MSK_putlicensepath");
    }
    check_mosek(MSK_maketask(env, 0, 0, &task), "MSK_maketask");
    check_mosek(MSK_putintparam(task, MSK_IPAR_NUM_THREADS, threads),
                "MSK_putintparam(MSK_IPAR_NUM_THREADS)");
    check_mosek(MSK_putintparam(task, MSK_IPAR_LOG, 0),
                "MSK_putintparam(MSK_IPAR_LOG)");

    const long long comp_edges = complement_edges(graph);
    const long long num_constraints_ll = 1 + comp_edges;
    if (num_constraints_ll >
        static_cast<long long>(std::numeric_limits<MSKint32t>::max())) {
      throw std::runtime_error("too many SDP constraints for MOSEK int32 API");
    }
    const MSKint32t num_constraints =
        static_cast<MSKint32t>(num_constraints_ll);
    const MSKint32t dimbarvar[1] = {static_cast<MSKint32t>(graph.n)};

    check_mosek(MSK_appendcons(task, num_constraints), "MSK_appendcons");
    check_mosek(MSK_appendbarvars(task, 1, dimbarvar), "MSK_appendbarvars");

    std::vector<MSKint32t> c_j;
    std::vector<MSKint32t> c_k;
    std::vector<MSKint32t> c_l;
    std::vector<MSKrealt> c_v;
    const std::size_t objective_nnz =
        static_cast<std::size_t>(graph.n) * static_cast<std::size_t>(graph.n + 1) /
        2;
    c_j.reserve(objective_nnz);
    c_k.reserve(objective_nnz);
    c_l.reserve(objective_nnz);
    c_v.reserve(objective_nnz);
    for (int k = 0; k < graph.n; ++k) {
      for (int l = 0; l <= k; ++l) {
        c_j.push_back(0);
        c_k.push_back(static_cast<MSKint32t>(k));
        c_l.push_back(static_cast<MSKint32t>(l));
        c_v.push_back(1.0);
      }
    }

    check_mosek(MSK_putbarcblocktriplet(
                    task, static_cast<MSKint64t>(c_v.size()), c_j.data(),
                    c_k.data(), c_l.data(), c_v.data()),
                "MSK_putbarcblocktriplet");

    std::vector<MSKint32t> a_i;
    std::vector<MSKint32t> a_j;
    std::vector<MSKint32t> a_k;
    std::vector<MSKint32t> a_l;
    std::vector<MSKrealt> a_v;
    const std::size_t constraint_nnz =
        static_cast<std::size_t>(graph.n) + static_cast<std::size_t>(comp_edges);
    a_i.reserve(constraint_nnz);
    a_j.reserve(constraint_nnz);
    a_k.reserve(constraint_nnz);
    a_l.reserve(constraint_nnz);
    a_v.reserve(constraint_nnz);

    for (int i = 0; i < graph.n; ++i) {
      a_i.push_back(0);
      a_j.push_back(0);
      a_k.push_back(static_cast<MSKint32t>(i));
      a_l.push_back(static_cast<MSKint32t>(i));
      a_v.push_back(1.0);
    }

    MSKint32t constraint_index = 1;
    for (int i = 0; i < graph.n; ++i) {
      for (int j = i + 1; j < graph.n; ++j) {
        if (!graph.has_edge(i, j)) {
          a_i.push_back(constraint_index);
          a_j.push_back(0);
          a_k.push_back(static_cast<MSKint32t>(j));
          a_l.push_back(static_cast<MSKint32t>(i));
          a_v.push_back(0.5);
          ++constraint_index;
        }
      }
    }

    check_mosek(MSK_putbarablocktriplet(
                    task, static_cast<MSKint64t>(a_v.size()), a_i.data(),
                    a_j.data(), a_k.data(), a_l.data(), a_v.data()),
                "MSK_putbarablocktriplet");

    std::vector<MSKboundkeye> bound_keys(static_cast<std::size_t>(num_constraints),
                                         MSK_BK_FX);
    std::vector<MSKrealt> lower(static_cast<std::size_t>(num_constraints), 0.0);
    std::vector<MSKrealt> upper(static_cast<std::size_t>(num_constraints), 0.0);
    lower[0] = 1.0;
    upper[0] = 1.0;
    check_mosek(MSK_putconboundslice(task, 0, num_constraints,
                                     bound_keys.data(), lower.data(),
                                     upper.data()),
                "MSK_putconboundslice");
    check_mosek(MSK_putobjsense(task, MSK_OBJECTIVE_SENSE_MAXIMIZE),
                "MSK_putobjsense");

    const auto start_system = std::chrono::system_clock::now();
    const auto start_steady = std::chrono::steady_clock::now();
    std::cout << "Start time: " << timestamp(start_system) << '\n';

    MSKrescodee termination_code = MSK_RES_OK;
    const MSKrescodee optimize_result = MSK_optimizetrm(task, &termination_code);

    const auto end_steady = std::chrono::steady_clock::now();
    const auto end_system = std::chrono::system_clock::now();

    if (optimize_result != MSK_RES_OK) {
      std::cout << "End time: " << timestamp(end_system) << '\n';
      std::cout << "Elapsed time: " << format_elapsed(end_steady - start_steady)
                << '\n';
      check_mosek(optimize_result, "MSK_optimizetrm");
    }

    MSKsolstae solution_status;
    check_mosek(MSK_getsolsta(task, MSK_SOL_ITR, &solution_status),
                "MSK_getsolsta");
    if (solution_status != MSK_SOL_STA_OPTIMAL) {
      std::cout << "End time: " << timestamp(end_system) << '\n';
      std::cout << "Elapsed time: " << format_elapsed(end_steady - start_steady)
                << '\n';
      std::ostringstream msg;
      msg << "MOSEK did not report an optimal interior-point solution. "
          << "Solution status code: " << static_cast<int>(solution_status)
          << ", termination code: " << static_cast<int>(termination_code);
      throw std::runtime_error(msg.str());
    }

    MSKrealt objective = 0.0;
    check_mosek(MSK_getprimalobj(task, MSK_SOL_ITR, &objective),
                "MSK_getprimalobj");

    std::cout << std::setprecision(15)
              << "Lovasz theta (complement): " << objective << '\n';
    std::cout << "End time: " << timestamp(end_system) << '\n';
    std::cout << "Elapsed time: " << format_elapsed(end_steady - start_steady)
              << '\n';

    MSK_deletetask(&task);
    MSK_deleteenv(&env);
    return objective;
  } catch (...) {
    if (task != nullptr) {
      MSK_deletetask(&task);
    }
    if (env != nullptr) {
      MSK_deleteenv(&env);
    }
    throw;
  }
}

int parse_threads(const std::string &s) {
  long long value = 0;
  if (!parse_ll(s, value) || value < 0 ||
      value > static_cast<long long>(std::numeric_limits<int>::max())) {
    throw std::runtime_error("number of cores must be a non-negative integer");
  }
  return static_cast<int>(value);
}

void usage(const char *program) {
  std::cerr << "Usage: " << program << " <number_of_cores> <graph_file>\n";
}

} // namespace

int main(int argc, char **argv) {
  if (argc != 3) {
    usage(argv[0]);
    return 2;
  }

  try {
    const int threads = parse_threads(argv[1]);
    const Graph graph = read_graph(argv[2]);

    const std::string local_license = executable_dir(argv[0]) + "/mosek.lic";
    const std::string license_path = file_exists(local_license) ? local_license : "";
    solve_lovasz_theta_complement(graph, threads, license_path);
    return 0;
  } catch (const std::exception &ex) {
    std::cerr << "Error: " << ex.what() << '\n';
    return 1;
  }
}
