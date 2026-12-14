#include "graph.h"
#include "upper_bound_improvement.h"
#include "related_algorithms.h"
#include "bounds.h"
#include "custom_upper_bounds.h"
#include "custom_lower_bounds.h"
#include "reductions.h"
#include "tests.h"
#include "output.h"
#include "config.h"

// Standard library support for file handling, timing, logging, and containers.
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

// POSIX process control is used to enforce per-instance time limits.
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {
// Current experiment output stream. It is set only while one graph is running.
std::ostream* file_out = nullptr;
}

std::ostream* get_file_out() {
    return file_out;
}

// Read an optional lower-bound value stored next to the graph file. This stores
// only the bound size, not verified clique vertices.
std::vector<int> get_lower_bound(const fs::path& file_path) {
    const fs::path lower_bounds_path = file_path.parent_path() / "lower_bounds.lbs";
    std::ifstream lower_bounds_file(lower_bounds_path);
    if (!lower_bounds_file.is_open()) {
        return {};
    }

    const std::string target_filename = file_path.filename().string();
    std::string filename;
    int lower_bound = 0;
    while (lower_bounds_file >> filename >> lower_bound) {
        if (filename == target_filename) {
            if (lower_bound <= 0) {
                return {};
            }
            return std::vector<int>(static_cast<std::size_t>(lower_bound), 0);
        }
    }
    return {};
}

// Load a graph from a text file whose first line is "n m" and whose remaining
// lines contain 1-based edge endpoints.
Graph load_graph(const fs::path& file_path) {
    std::ifstream file(file_path);
    if (!file.is_open()) {
        throw std::runtime_error("Error: Could not open the file: " + file_path.string());
    }

    std::string line;
    if (!std::getline(file, line)) {
        throw std::runtime_error("Error: Empty graph file: " + file_path.string());
    }

    int n = 0;
    int m = 0;
    std::istringstream header_stream(line);
    if (!(header_stream >> n >> m)) {
        throw std::runtime_error("Error: Invalid graph header in file: " + file_path.string());
    }

    Graph g(n, m);
    for (int i = 0; i < n; ++i) {
        g.add_vertex(i);
    }

    while (std::getline(file, line)) {
        std::istringstream edge_stream(line);
        int vertex1 = 0;
        int vertex2 = 0;
        if (!(edge_stream >> vertex1 >> vertex2)) {
            continue;
        }
        if (vertex1 <= 0 || vertex2 <= 0 || vertex1 == vertex2) {
            continue;
        }
        g.add_edge(vertex1 - 1, vertex2 - 1);
    }

    return g;
}

// Read only the edge count from the graph header. This is used for ordering
// experiments without loading each full graph twice.
int read_graph_edge_count(const fs::path& file_path) {
    std::ifstream file(file_path);
    if (!file.is_open()) {
        throw std::runtime_error("Error: Could not open the file: " + file_path.string());
    }

    std::string line;
    if (!std::getline(file, line)) {
        throw std::runtime_error("Error: Empty graph file: " + file_path.string());
    }

    int n = 0;
    int m = 0;
    std::istringstream header_stream(line);
    if (!(header_stream >> n >> m)) {
        throw std::runtime_error("Error: Invalid graph header in file: " + file_path.string());
    }
    return m;
}

using AlgorithmFn = std::vector<int> (*)(Graph&, Parameters&);

// Run one graph instance with one algorithm and one upper-bound implementation.
int run_experiment_once(const fs::path& graph_path,
                        const fs::path& output_file_path,
                        AlgorithmFn algorithm,
                        const UBFactory& ub_factory,
                        bool upperbound_edge_sensitive) {
    Graph g = load_graph(graph_path);

    std::ofstream output_file(output_file_path);
    if (!output_file) {
        std::cerr << "Error: Could not open output file: " << output_file_path << std::endl;
        return 1;
    }
    output_file.setf(std::ios::unitbuf);

    // Route normal experiment output to both the console and the graph-specific
    // output file through the existing output helper.
    file_out = &output_file;

    Parameters params;
    params.upperbound = -1;
    params.lowerbound_clique = get_lower_bound(graph_path);
    params.d = 0;
    params.ub_factory = ub_factory;
    params.lb_factory = []() {
        return std::make_unique<CliqueLowerBound>();
    };
    params.upperbound_edge_sensitive = upperbound_edge_sensitive;

    output(format_string("******************** Computing graph: %s\n",
                         graph_path.filename().string().c_str()),
           OutputMode::CONSOLE_FILE,
           get_file_out());

    try {
        algorithm(g, params);
    } catch (...) {
        file_out = nullptr;
        throw;
    }
    file_out = nullptr;
    return 0;
}

// Produce human-readable local timestamps for progress and timeout messages.
std::string timestamp_now() {
    std::time_t now = std::time(nullptr);
    std::tm local_tm = *std::localtime(&now);
    char time_buf[32];
    std::strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", &local_tm);
    return std::string(time_buf);
}

// Mark timed-out runs in their output file so partial logs are self-explanatory.
void append_timeout_message(const fs::path& out_path, double limit_seconds) {
    std::ofstream out(out_path, std::ios::app);
    if (!out) {
        std::cerr << "Error: Could not append timeout message to: " << out_path << std::endl;
        return;
    }
    out << "\n[timeout] Terminated because time limit of " << limit_seconds << "s was exceeded.\n";
    out << "Timestamp: " << timestamp_now() << "\n";
}

// A failed child must not be counted as a successful benchmark run.
int experiment_exit_status(int status, const fs::path& out_path) {
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    std::ofstream out(out_path, std::ios::app);
    if (WIFSIGNALED(status)) {
        out << "\n[error] Experiment terminated by signal " << WTERMSIG(status) << ".\n";
    } else {
        out << "\n[error] Experiment ended without an exit status.\n";
    }
    return 1;
}

int run_experiment_with_timeout(const fs::path& graph_path,
                                const fs::path& output_file_path,
                                AlgorithmFn algorithm,
                                const UBFactory& ub_factory,
                                bool upperbound_edge_sensitive,
                                double time_limit_seconds) {
    // Execute the experiment in a separate process so the parent can enforce
    // a hard timeout even if the algorithm or solver does not return.
    pid_t pid = fork();
    if (pid < 0) {
        std::cerr << "Error: fork failed for " << graph_path << std::endl;
        return 1;
    }

    // Child process: run the actual experiment and exit without invoking
    // parent-side cleanup code inherited through fork().
    if (pid == 0) {
        int code = 0;
        try {
            code = run_experiment_once(graph_path,
                                       output_file_path,
                                       algorithm,
                                       ub_factory,
                                       upperbound_edge_sensitive);
        } catch (const std::exception& ex) {
            std::cerr << "Error processing graph " << graph_path << ": " << ex.what() << std::endl;
            // std::ofstream out(output_file_path, std::ios::app);
            // out << "\n[error] " << ex.what() << '\n';
            code = 1;
        }
        std::_Exit(code);
    }

    int status = 0;

    // Non-positive limits disable timeout handling and wait for normal finish.
    if (time_limit_seconds <= 0.0) {
        pid_t result;
        do {
            result = waitpid(pid, &status, 0);
        } while (result < 0 && errno == EINTR);
        if (result < 0) {
            std::cerr << "Error: waitpid failed for " << graph_path << std::endl;
            return 1;
        }
        return experiment_exit_status(status, output_file_path);
    }

    const auto start = std::chrono::steady_clock::now();
    const auto sleep_step = std::chrono::milliseconds(50);
    while (true) {
        // Poll the child without blocking, so the parent can check the elapsed
        // time and terminate the child as soon as the limit is exceeded.
        pid_t res = waitpid(pid, &status, WNOHANG);
        if (res == pid) {
            return experiment_exit_status(status, output_file_path);
        }
        if (res == 0) {
            const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start);
            if (elapsed.count() >= time_limit_seconds) {
                // The child may have finished between the previous poll and
                // the timeout check, so check once more before killing it.
                pid_t check = waitpid(pid, &status, WNOHANG);
                if (check == pid) {
                    return experiment_exit_status(status, output_file_path);
                }
                if (check < 0 && errno != EINTR) {
                    std::cerr << "Error: waitpid failed for " << graph_path << std::endl;
                    return 1;
                }

                // Enforce the timeout, reap the child, and record the timeout
                // in the same output file as the partial experiment log.
                kill(pid, SIGKILL);
                while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
                }
                append_timeout_message(output_file_path, time_limit_seconds);
                std::cerr << "Timeout: " << graph_path << " exceeded " << time_limit_seconds << "s" << std::endl;
                return 1;
            }
            std::this_thread::sleep_for(sleep_step);
            continue;
        }
        // Interrupted waits are expected when signals are delivered to the
        // parent; retry instead of treating them as experiment failures.
        if (res < 0 && errno == EINTR) {
            continue;
        }
        if (res < 0) {
            std::cerr << "Error: waitpid failed for " << graph_path << std::endl;
            return 1;
        }
    }
}

int run_related_algorithms() {
    const double time_limit_seconds = 1500.0;
    struct BoundExperiment {
        const char* name;
        const char* folder;
        UBFactory factory;
        bool edge_sensitive;
    };
    struct AlgorithmExperiment {
        const char* name;
        AlgorithmFn algorithm;
    };
    const std::array<BoundExperiment, 4> bounds = {{
        {"trivial", "Trivial", [] { return std::make_unique<CliqueUpperBound>(); }, false},
        {"degree_density", "Degree", [] { return std::make_unique<DegreeDensityUpperBound>(); }, true},
        {"dsatur", "DSatur", [] { return std::make_unique<DSaturUpperBound>(); }, true},
        {"sdp", "Lovasz", [] { return std::make_unique<MosekSdpUpperBound>(); }, true},
    }};
    const std::array<AlgorithmExperiment, 3> algorithms = {{
        {"sea", clique_UB_sea}, {"rsea", clique_UB_rsea}, {"discarding", clique_UB_discarding},
    }};
    // Support invocation from either code/ or the repository root.
    const fs::path data_root = fs::is_directory("data/paper_picked_graphs")
        ? fs::path("data/paper_picked_graphs") : fs::path("code/data/paper_picked_graphs");
    std::size_t runs = 0;
    std::size_t failures = 0;
    std::cout << "MOSEK cores: " << MOSEK_THREAD_LIMIT
              << ", related algorithm time limit: " << time_limit_seconds << "s\n";
    for (const std::string set : {"small", "medium"}) {
        const fs::path input_dir = data_root / (set + "_graphs");
        if (!fs::is_directory(input_dir))
            throw std::runtime_error("Input directory not found: " + input_dir.string());
        std::vector<std::pair<int, fs::path>> graphs;
        for (const auto& entry : fs::directory_iterator(input_dir)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".txt") continue;
            graphs.emplace_back(read_graph_edge_count(entry.path()), entry.path());
        }
        std::sort(graphs.begin(), graphs.end(), [](const auto& a, const auto& b) {
            if (a.first != b.first) return a.first < b.first;
            return a.second.filename().string() < b.second.filename().string();
        });
        for (const auto& bound : bounds) {
            for (const auto& algorithm : algorithms) {
                const fs::path output_dir = input_dir / "related_algorithms_results" / bound.folder / algorithm.name;
                fs::create_directories(output_dir);
                for (const auto& [edges, path] : graphs) {
                    ++runs;
                    //if(runs != 243){continue;}
                    //if (algorithm.algorithm == clique_UB_discarding) {continue;}
                    std::cout << "[experiment-start] timestamp=" << timestamp_now()
                              << " sequence=" << runs << " set=" << set
                              << " upper_bound=" << bound.name << " algorithm=" << algorithm.name
                              << " graph=" << path.filename().string() << std::endl;
                    const fs::path output_path = output_dir / (path.stem().string() + ".out");
                    if (run_experiment_with_timeout(path, output_path, algorithm.algorithm,
                            bound.factory, bound.edge_sensitive, time_limit_seconds) != 0)
                        ++failures;
                }
            }
        }
    }
    if (runs == 0) throw std::runtime_error("No matching benchmark graphs were found.");
    std::cout << "Related algorithm runs: " << runs << ", failed or timed out: " << failures << '\n';
    return failures == 0 ? 0 : 1;
}

void run_experiments() {
    std::cout << "MOSEK cores: " << (MOSEK_THREAD_LIMIT == 0 ? std::string("automatic") : std::to_string(MOSEK_THREAD_LIMIT)) << '\n';

    const double time_limit_seconds =  1500.0;
    // Global sequence number across both benchmark sets.
    int sequence_number = 0;

    for (const std::string graph_set : {"small_graphs", "medium_graphs"}) {
        const fs::path input_dir = fs::path("data/paper_picked_graphs") / graph_set;
        const fs::path output_root = input_dir / "results";
        if (!fs::exists(input_dir) || !fs::is_directory(input_dir)) {
            std::cerr << "Error: Input directory not found: " << input_dir << std::endl;
            continue;
        }

        // Collect graph instances from the selected benchmark directory.
        std::vector<fs::path> graph_files;
        for (const auto& entry : fs::directory_iterator(input_dir)) {
            if (!entry.is_regular_file()) {
                continue;
            }
            if (entry.path().extension() == ".txt") {
                graph_files.push_back(entry.path());
            }
        }

        // Run smaller instances first. The filename tie-breaker keeps the order
        // deterministic when two graphs have the same number of edges.
        std::vector<std::pair<int, fs::path>> graphs_with_edges;
        graphs_with_edges.reserve(graph_files.size());
        for (const auto& graph_path : graph_files) {
            graphs_with_edges.emplace_back(read_graph_edge_count(graph_path), graph_path);
        }
        std::sort(graphs_with_edges.begin(), graphs_with_edges.end(),
                  [](const std::pair<int, fs::path>& a, const std::pair<int, fs::path>& b) {
                      if (a.first != b.first) {
                          return a.first < b.first;
                      }
                      return a.second.filename().string() < b.second.filename().string();
                  });
        graph_files.clear();
        graph_files.reserve(graphs_with_edges.size());
        for (const auto& graph_entry : graphs_with_edges) {
            graph_files.push_back(graph_entry.second);
        }

        // Each upper-bound experiment stores the output folder name, the factory
        // used to create a fresh upper-bound object, and whether the bound should
        // be recomputed after edge-sensitive reductions.
        struct UBExperiment {
            const char* folder_name;
            UBFactory ub_factory;
            bool upperbound_edge_sensitive;
        };

        // Each algorithm experiment stores the output folder name and the algorithm
        // entry point to execute for every graph and upper-bound combination.
        struct AlgorithmExperiment {
            const char* folder_name;
            AlgorithmFn algorithm;
        };

        const std::array<UBExperiment, 4> upper_bound_experiments = {{
            {"Trivial", []() { return std::make_unique<CliqueUpperBound>(); }, false},
            {"Degree", []() { return std::make_unique<DegreeDensityUpperBound>(); }, true},
            {"DSatur", []() { return std::make_unique<DSaturUpperBound>(); }, true},
            {"Lovasz", []() { return std::make_unique<MosekSdpUpperBound>(); }, true},
        }};

        const std::array<AlgorithmExperiment, 3> algorithms = {{
            {"tc", clique_UB_tc},
            {"struc", clique_UB_struc},
            {"tc_struc", clique_UB_tc_struc},
        }};

        for (const auto& ub_experiment : upper_bound_experiments) {
            for (const auto& algorithm_experiment : algorithms) {
                // Output layout:
                // results/<upper-bound-name>/<algorithm-name>/<graph-name>.out
                const fs::path output_dir =
                    output_root / ub_experiment.folder_name / algorithm_experiment.folder_name;
                std::error_code ec;
                fs::create_directories(output_dir, ec);
                if (ec) {
                    std::cerr << "Error: Could not create output directory: " << output_dir
                              << " (" << ec.message() << ")" << std::endl;
                    continue;
                }
        

                for (const auto& graph_path : graph_files) {
                    sequence_number++;
                    // Manual resume point for interrupted runs.
                    //if(sequence_number != 70) continue;
                    //if (std::string(ub_experiment.folder_name) != "Lovasz") { continue; }
                    //if (algorithm_experiment.algorithm != clique_UB_struc) {continue;}

                    const fs::path output_file_path =
                        output_dir / (graph_path.stem().string() + ".out");

                    std::cout << "[experiment-start] timestamp=" << timestamp_now()
                              << " sequence number=" << sequence_number
                              << " upper_bound=" << ub_experiment.folder_name
                              << " algorithm=" << algorithm_experiment.folder_name
                              << " graph=" << graph_path.string() << std::endl;
                    run_experiment_with_timeout(graph_path,
                                                output_file_path,
                                                algorithm_experiment.algorithm,
                                                ub_experiment.ub_factory,
                                                ub_experiment.upperbound_edge_sensitive,
                                                time_limit_seconds);
                }
            }
        }
    }
}

int main() {
    run_experiments();
    run_related_algorithms();
    return 0;
}
