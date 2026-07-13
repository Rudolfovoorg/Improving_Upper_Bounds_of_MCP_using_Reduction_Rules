#include "graph.h"
#include "upper_bound_improvement.h"
#include "custom_upper_bounds.h"
#include "custom_lower_bounds.h"
#include "output.h"
#include "config.h"

// Standard library support for command-line parsing, file I/O, and factories.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
// Current output file stream used by the shared output helper.
std::ostream* file_out = nullptr;
}

std::ostream* get_file_out() {
    return file_out;
}

// Load a graph from a text file whose first line is "n m" and whose remaining
// lines contain 1-based edge endpoints.
Graph load_graph(const fs::path& file_path) {
    std::ifstream file(file_path);
    if (!file.is_open()) {
        throw std::runtime_error("Could not open graph file: " + file_path.string());
    }

    std::string line;
    if (!std::getline(file, line)) {
        throw std::runtime_error("Empty graph file: " + file_path.string());
    }

    int n = 0;
    int m = 0;
    std::istringstream header_stream(line);
    if (!(header_stream >> n >> m) || n < 0 || m < 0) {
        throw std::runtime_error("Invalid graph header in file: " + file_path.string());
    }

    Graph g(n, m);
    for (int i = 0; i < n; ++i) {
        g.add_vertex(i);
    }

    while (std::getline(file, line)) {
        std::istringstream edge_stream(line);
        int v1 = 0;
        int v2 = 0;
        if (!(edge_stream >> v1 >> v2)) {
            continue;
        }
        if (v1 <= 0 || v2 <= 0 || v1 == v2) {
            continue;
        }
        g.add_edge(v1 - 1, v2 - 1);
    }

    return g;
}

using AlgorithmFn = std::vector<int> (*)(Graph&, Parameters&);

// Map the command-line algorithm name to the corresponding implementation.
AlgorithmFn parse_algorithm(const std::string& algorithm_name) {
    if (algorithm_name == "tc") {
        return clique_UB_tc;
    }
    if (algorithm_name == "tc_struc") {
        return clique_UB_tc_struc;
    }
    throw std::runtime_error("Invalid algorithm. Allowed: tc, tc_struc");
}

// Build a lower-bound factory from the selected command-line option.
LBFactory parse_lb_factory(const std::string& lower_bound_name) {
    if (lower_bound_name == "trivial") {
        return []() { return std::make_unique<CliqueLowerBound>(); };
    }
    if (lower_bound_name == "greedy") {
        return []() { return std::make_unique<GreedyMaxDegreeLowerBound>(); };
    }
    if (lower_bound_name == "sa") {
        return []() { return std::make_unique<SimulatedAnnealingLowerBound>(); };
    }
    throw std::runtime_error("Invalid lower bound. Allowed: trivial, greedy, sa");
}

// Build an upper-bound factory from the selected command-line option.
UBFactory parse_ub_factory(const std::string& upper_bound_name) {
    if (upper_bound_name == "trivial") {
        return []() { return std::make_unique<CliqueUpperBound>(); };
    }
    if (upper_bound_name == "degree_density") {
        return []() { return std::make_unique<DegreeDensityUpperBound>(); };
    }
    if (upper_bound_name == "dsatur") {
        return []() { return std::make_unique<DSaturUpperBound>(); };
    }
    if (upper_bound_name == "sdp") {
        return []() { return std::make_unique<MosekSdpUpperBound>(); };
    }
    throw std::runtime_error("Invalid upper bound. Allowed: trivial, degree_density, dsatur, sdp");
}

// The trivial upper bound does not depend on the current edge set.
bool is_upperbound_edge_sensitive(const std::string& upper_bound_name) {
    return upper_bound_name != "trivial";
}

// Parse optional numeric warm-start bounds and reject malformed input.
int parse_non_negative_int(const std::string& value, const std::string& argument_name) {
    int parsed = 0;
    std::size_t consumed = 0;
    try {
        parsed = std::stoi(value, &consumed);
    } catch (...) {
        throw std::runtime_error("Invalid " + argument_name + ": '" + value + "'");
    }
    if (consumed != value.size()) {
        throw std::runtime_error("Invalid " + argument_name + ": '" + value + "'");
    }
    if (parsed < 0) {
        throw std::runtime_error(argument_name + " must be >= 0");
    }
    return parsed;
}

// Print the accepted command-line interface.
void print_usage(const char* executable_name) {
    std::cerr << "Usage:\n";
    std::cerr << "  " << executable_name
              << " <edge_list_file_path> <lower_bound> <upper_bound> <algorithm>"
              << " [initial_lowerbound] [initial_upperbound]\n\n";
    std::cerr << "lower_bound: trivial | greedy | sa\n";
    std::cerr << "upper_bound: trivial | degree_density | dsatur | sdp\n";
    std::cerr << "algorithm:   tc | tc_struc\n";
}

// If MOSEKLM_LICENSE_FILE is not set, try a mosek.lic placed next to the binary.
void set_mosek_license_from_binary_dir(const char* argv0) {
    const char* existing_license = std::getenv("MOSEKLM_LICENSE_FILE");
    if (existing_license != nullptr && existing_license[0] != '\0') {
        return;
    }

    std::error_code ec;
    fs::path executable_path;

    // On Linux, /proc/self/exe gives the resolved path of the running binary.
#if defined(__linux__)
    executable_path = fs::canonical("/proc/self/exe", ec);
#endif

    // Fall back to argv[0] when the platform-specific binary path is unavailable.
    if (ec || executable_path.empty()) {
        ec.clear();
        executable_path = fs::absolute(fs::path(argv0), ec);
    }
    if (ec || executable_path.empty()) {
        return;
    }

    // Keep the local license optional; MOSEK may still find a license elsewhere.
    const fs::path local_license_path = executable_path.parent_path() / "mosek.lic";
    ec.clear();
    if (!fs::exists(local_license_path, ec) || ec) {
        return;
    }

    const std::string license_value = local_license_path.string();
#if defined(_WIN32)
    _putenv_s("MOSEKLM_LICENSE_FILE", license_value.c_str());
#else
    setenv("MOSEKLM_LICENSE_FILE", license_value.c_str(), 0);
#endif
}

int main(int argc, char** argv) {
    // Required arguments select the graph, bounds, and algorithm. The two
    // optional arguments provide initial lower and upper bounds.
    if (argc < 5 || argc > 7) {
        print_usage(argv[0]);
        return 1;
    }

    std::cout << "MOSEK cores: " << (MOSEK_THREAD_LIMIT == 0 ? std::string("automatic") : std::to_string(MOSEK_THREAD_LIMIT)) << '\n';

    try {
        set_mosek_license_from_binary_dir(argv[0]);

        // Positional arguments define one complete experiment run.
        const fs::path graph_path = argv[1];
        const std::string lower_bound_name = argv[2];
        const std::string upper_bound_name = argv[3];
        const std::string algorithm_name = argv[4];

        const int initial_lowerbound_size =
            (argc >= 6) ? parse_non_negative_int(argv[5], "initial_lowerbound") : 0;
        const int initial_upperbound =
            (argc >= 7) ? parse_non_negative_int(argv[6], "initial_upperbound") : -1;

        // Convert user-facing names to the factories and function pointer used
        // by the reduction algorithms.
        const LBFactory lb_factory = parse_lb_factory(lower_bound_name);
        const UBFactory ub_factory = parse_ub_factory(upper_bound_name);
        const AlgorithmFn algorithm = parse_algorithm(algorithm_name);

        Graph graph = load_graph(graph_path);

        // Store output next to the graph file, grouped under a fixed results
        // directory so repeated runs do not overwrite the graph input.
        const fs::path results_dir = graph_path.parent_path() / "ub_improve_results";
        std::error_code ec;
        fs::create_directories(results_dir, ec);
        if (ec) {
            throw std::runtime_error("Could not create results directory: " + results_dir.string() +
                                     " (" + ec.message() + ")");
        }

        const std::string output_filename =
            graph_path.stem().string() + "_" + lower_bound_name + "_" + upper_bound_name + "_" +
            algorithm_name + ".txt";
        const fs::path output_file_path = results_dir / output_filename;

        std::ofstream output_file(output_file_path);
        if (!output_file.is_open()) {
            throw std::runtime_error("Could not open output file: " + output_file_path.string());
        }
        output_file.setf(std::ios::unitbuf);
        file_out = &output_file;

        // Initial lower-bound size is stored only as a vector length. It is a
        // warm-start bound, not a verified clique vertex list.
        Parameters params;
        params.ub_factory = ub_factory;
        params.lb_factory = lb_factory;
        params.d = 0;
        params.upperbound = initial_upperbound;
        params.lowerbound_clique =
            std::vector<int>(static_cast<std::size_t>(initial_lowerbound_size), 0);
        params.upperbound_edge_sensitive = is_upperbound_edge_sensitive(upper_bound_name);

        output(format_string("******************** Computing graph: %s\n",
                             graph_path.filename().string().c_str()),
               OutputMode::CONSOLE_FILE,
               get_file_out());

        algorithm(graph, params);
        file_out = nullptr;

        std::cout << "Output written to: " << output_file_path << '\n';
        return 0;
    } catch (const std::exception& ex) {
        file_out = nullptr;
        std::cerr << "Error: " << ex.what() << '\n';
        return 1;
    }
}
