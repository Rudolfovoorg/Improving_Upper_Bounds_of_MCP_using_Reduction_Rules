# Improving Upper Bounds of MCP Using Reduction Rules

[Read the paper on arXiv](https://arxiv.org/abs/2607.11726)

This repository contains C++17 code and experiment data for improving upper bounds for the Maximum Clique Problem (MCP). The implementation uses truss-core reduction, struction, or both with several clique upper-bound functions. The struction methods record how to lift cliques from reduced graphs back to the original graph.

The repository includes benchmark instances, saved experiment logs, and Python
scripts that convert those logs into LaTeX tables and plots.

## Table of Contents

1. [Main Features](#main-features)
2. [Repository Layout](#repository-layout)
3. [Dependencies](#dependencies)
4. [Build](#build)
5. [Graph Format](#graph-format)
6. [Run One Graph](#run-one-graph)
7. [Batch Experiments](#batch-experiments)
8. [Related Algorithms](#related-algorithms)
9. [Configuration](#configuration)
10. [Tests](#tests)
11. [Paper Tables and Plots](#paper-tables-and-plots)
12. [Random Test Graphs](#random-test-graphs)
13. [Standalone Lovasz Helper](#standalone-lovasz-helper)
14. [Data Sources](#data-sources)

## Main Features

- Mutable undirected graph representation based on `boost::dynamic_bitset`.
- Clique lower bounds:
  - `trivial`
  - `greedy`
  - `sa` simulated annealing
- Clique upper bounds:
  - `trivial`
  - `degree_density`
  - `dsatur`
  - `sdp`, an adaptive MOSEK SDP bound using vector coloring on sparse graphs
    and Lovasz theta on the complement of dense graphs
- Upper-bound improvement algorithms:
  - `tc` applies truss-core reduction.
  - `struc` applies struction and lifts cliques to the original graph. The paper labels this method `rs`.
  - `tc_struc` combines truss-core reduction with struction and clique lifting.
- Batch driver for both paper benchmark sets and three comparison algorithms.
- Standalone Lovasz theta helper under `tools/compute_lovasz`.

## Repository Layout

```text
.
|-- include/                    C++ headers
|-- src/                        main implementation and experiment drivers
|-- data/
|   |-- paper_picked_graphs/    small and medium benchmark sets
|   |-- test_graphs/            generated Erdos-Renyi test graphs
|   `-- unproven_graphs/        selected hard instances
|-- scripts/                    result parsing and LaTeX generation scripts
|-- tests/                      internal checks and standalone tests
|-- tools/compute_lovasz/       standalone MOSEK Lovasz theta program
`-- Makefile                    root C++ build
```

Saved paper logs are stored under `data/paper_picked_graphs/*/paper_results/`, and saved comparison logs are under `data/paper_picked_graphs/*/related_algorithms_results/`. The reporting scripts write generated LaTeX fragments to `scripts/generated/`.

We tracked the progress of the reduction on `C2000-9` in a separate [debug log](data/unproven_graphs/paper_results/k_core_debug_log_C2000-9.txt). Each entry records the zero-based ID of the removed vertex, an upper bound on the clique number of the subgraph induced by its remaining neighbors, and the elapsed time in seconds since the reduction began. Add 1 to the logged ID to obtain the vertex label in the input file.

## Dependencies

The root build requires:

- A C++17 compiler, for example `g++`.
- Boost headers and libraries, mainly for `boost::dynamic_bitset`.
- MOSEK 11.1 C API headers and library.
- POSIX process functions for the batch runner, so the root build is intended
  for Linux-like systems.

On Ubuntu, install Boost with:

```sh
sudo apt update
sudo apt install libboost-all-dev
```

The default MOSEK path in the root `Makefile` is:

```text
/opt/mosek/11.1/tools/platform/linux64x86
```

Override it when needed:

```sh
make MOSEKDIR=/path/to/mosek/tools/platform/linux64x86
```

The `ub_improve` binary and the standalone Lovasz helper can use a `mosek.lic`
file placed next to the executable when `MOSEKLM_LICENSE_FILE` is not already
set. The batch `main` driver relies on the normal MOSEK license search rules,
so set `MOSEKLM_LICENSE_FILE` explicitly if needed.

## Build

Build the batch experiment driver:

```sh
make
```

This creates:

```text
build/bin/main
```

Build the single-instance command-line program:

```sh
make ub_improve
```

This creates:

```text
build/bin/ub_improve
```

Release and debug builds use the same object files. When switching modes, use `-B` to force recompilation with the new compiler flags. To build both programs in debug mode, run the following command.

```sh
make -B BUILD=debug main ub_improve
```

To switch both programs back to release mode, run `make -B BUILD=release main ub_improve`.

Clean generated build files:

```sh
make clean
```

## Graph Format

The main C++ programs read text files with this format:

```text
n m
u v
u v
...
```

Here `n` is the number of vertices, `m` is the number of edges, and each edge is
given with 1-based vertex labels. For example:

```text
4 3
1 2
2 3
3 4
```

Files named `lower_bounds.lbs` store optional known clique sizes beside graph
files:

```text
graph-file.txt 34
another-graph.txt 12
```

## Run One Graph

Use `ub_improve` for one graph instance:

```sh
./build/bin/ub_improve <graph_file> <lower_bound> <upper_bound> <algorithm> [initial_lowerbound] [initial_upperbound]
```

Allowed values:

```text
lower_bound: trivial | greedy | sa
upper_bound: trivial | degree_density | dsatur | sdp
algorithm:   tc | tc_struc
```

Example:

```sh
./build/bin/ub_improve data/paper_picked_graphs/small_graphs/C125-9.txt greedy dsatur tc_struc
```

The program writes the run log next to the graph file:

```text
data/paper_picked_graphs/small_graphs/ub_improve_results/C125-9_greedy_dsatur_tc_struc.txt
```

The optional `initial_lowerbound` and `initial_upperbound` arguments set the starting bounds. When the lower and upper bounds meet, the program reports the clique number. It uses one-based labels for clique vertices.

When we supply a lower bound through `initial_lowerbound` or `lower_bounds.lbs`, we provide only the size of a clique known to exist in the graph. If the lower bound remains unchanged, the `Clique vertices` field may contain **placeholders**. For example, the [saved run for `1tc.8`](data/paper_picked_graphs/small_graphs/paper_results/DSatur/tc/1tc.8.out) reports `[1, 1, 1, 1]`. The four entries represent the four vertices of an existing clique, but the repeated `1`s do not identify those vertices.

## Batch Experiments

From the repository root, build the batch driver and then start it.

```sh
make
./build/bin/main
```

The driver runs `run_experiments()` first and `run_related_algorithms()` second. Both use the small and medium graph sets and the four upper-bound functions listed below. Each combination of graph, algorithm, and bound runs in a separate process with a 1500-second time limit. Change the batch configuration in `src/main.cpp`.

| Bound | Result folder | Implementation |
| --- | --- | --- |
| `trivial` | `Trivial` | `CliqueUpperBound` |
| `degree_density` | `Degree` | `DegreeDensityUpperBound` |
| `dsatur` | `DSatur` | `DSaturUpperBound` |
| `sdp` | `Lovasz` | `MosekSdpUpperBound` (adaptive) |

The regular batch uses this path for the logs from `tc`, `struc`, and `tc_struc`.

```text
data/paper_picked_graphs/<set>/results/<bound>/<algorithm>/<graph>.out
```

The saved paper results are in `paper_results/` within each graph set. The paper table and plot scripts read those saved logs.

## Related Algorithms

`src/related_algorithms.cpp` implements three comparison methods using the same
`CliqueUpperBound` interface and `UBFactory` as the proposed algorithms:

- `sea`: Gendron, Hertz and St-Louis, [Sequential Elimination (2008)](https://doi.org/10.1016/j.disopt.2008.01.001). Select a vertex with minimum closed-neighborhood bound and stop when further elimination cannot improve the result.
- `rsea`: Curzi, Hertz and Lari, [Repeated Sequential Elimination (2012), Section 3](https://www.gerad.ca/fr/papers/G-2012-80.pdf). Eliminate vertices until the residual graph is a clique, save each selected closed neighborhood, and apply SEA to the saved subgraphs in nonincreasing bound order.
- `discarding`: Szabo and Zavalnij, [Estimating Clique Size via Discarding Subgraphs (2021), Section 3](https://doi.org/10.31449/inf.v45i2.3107). Select a vertex with minimum open-neighborhood bound and eliminate vertices; add one to neighborhood bounds when bounding cliques in the original graph.

SEA and R-SEA resolve equal scores by ascending vertex id. Scores are cached only while
their induced neighborhood is unchanged; deleting a vertex invalidates its
neighbors' scores. Each run retains the minimum of its initial bound and the
valid global bounds obtained later, so a nonmonotone heuristic such as DSatur
cannot weaken the result. The initial bound computation is included in the
running time. R-SEA stores induced vertex sets, rather than copies of graphs.
DISCARDING applies both multiple-deletion rules from Section 3 of the paper:
delete all vertices tied at the minimum neighborhood bound, and delete vertices
whose neighborhood bounds do not exceed the largest neighborhood bound recorded
for previously deleted vertices. The group is selected using the values available
before any of its vertices are deleted. Only affected remaining neighborhoods are
recomputed after the group is removed. Both rules support arbitrary valid
upper-bound functions, including nonmonotone functions. Coloring-specific
shortcuts are omitted.

The public functions are `clique_UB_sea`, `clique_UB_rsea`, and
`clique_UB_discarding`, declared in `include/related_algorithms.h`. They leave the
input graph unchanged, write the best bound to `Parameters::upperbound`, and
return the supplied or discovered lower-bound clique. Supplied size-only lower
bounds retain their existing meaning. No clique vertices are printed for them.

The comparison batch uses the same four upper-bound functions as the regular batch. Runs stop early when the upper and lower bounds meet. A timeout preserves the partial log, exceptions are printed to standard error, and signal terminations are recorded in the run log. The runner reports the total number of failed or timed-out runs.

Results are written to:

```text
data/paper_picked_graphs/small_graphs/related_algorithms_results/<bound>/<algorithm>/<graph>.out
data/paper_picked_graphs/medium_graphs/related_algorithms_results/<bound>/<algorithm>/<graph>.out
```

The program logs the initial upper bound as soon as it is available and records the first time it reaches each smaller upper bound. Nine saved comparison runs reached the 1,500-second time limit before the initial SDP bound was available. Their logs contain only the run details and the timeout message.

Each recorded upper bound covers both removed and remaining vertices, including unprocessed subgraphs during the second stage of R-SEA. For completed runs, the final summary gives the lower and upper bounds, completion status, number of upper-bound evaluations, number of vertex eliminations, and runtime. When the bounds are equal, the program reports `Status: optimal` and prints the clique number. A run that finishes with a gap between the bounds reports `Status: completed`.

The existing parser can read comparison logs. The progress tables and plots use only the three proposed methods.

Configure the comparison batch in `run_related_algorithms()` in `src/main.cpp`. Rerunning this batch overwrites matching files in `related_algorithms_results/`.

## Configuration

Compile-time settings are in `include/config.h`:

```cpp
constexpr bool USE_SUPPORT = true;
constexpr bool RUN_TESTS = false;
constexpr bool OUTPUT = true;
constexpr int MOSEK_EDGE_LIMIT = 40000;
constexpr int MOSEK_THREAD_LIMIT = 1;
```

Important settings:

- `USE_SUPPORT` enables cached support certificates during truss and core reduction.
- `RUN_TESTS` enables internal invariant and regression checks.
- `OUTPUT` controls experiment logging.
- `CONSOLE_OUTPUT` is normally disabled for batch runs, but `ub_improve` is
  built with `CONSOLE_OUTPUT_OVERRIDE=true`.
- `MOSEK_EDGE_LIMIT` aborts SDP models whose selected edge/non-edge constraint
  set is too large. Set it to `0` to disable this limit.
- `MOSEK_THREAD_LIMIT` controls MOSEK threads. Set it to `0` to let MOSEK
  choose automatically.

## Tests

The `tests/` directory includes checks for the comparison algorithms and the batch runner. From the repository root, build the batch driver and test it on temporary small and medium graph sets.

```sh
make
python3 tests/related_algorithms_runner_test.py
```

The `RUN_TESTS` setting in `include/config.h` controls the internal checks in `tests/graph_reduction_tests.cpp`, which both C++ programs compile.

- clique validation,
- vertex and edge support invariants,
- truss-core idempotence on random graphs,
- comparison of `tc` and `tc_struc` on generated test graphs,
- struction lifting checks.

To run them, enable `RUN_TESTS`, enable console output if desired, and call
`apply_test_on_random_graphs()` from `src/main.cpp`.

## Paper Tables and Plots

The scripts in `scripts/` parse saved `.out` files and generate LaTeX
fragments in `scripts/generated/`.

The progress tables and plots use the labels `tc`, `rs`, and `tc+rs` for the algorithms in the `tc`, `struc`, and `tc_struc` folders, respectively. The scripts read the saved logs from `paper_results/<upper-bound>/<algorithm>/`.

| Output | Trivial and degree-density bounds | DSatur and SDP bounds |
| --- | --- | --- |
| Progress tables | `tc`, `rs`, `tc+rs` | `tc`, `rs`, `tc+rs` |
| 25-minute plots | `tc`, `tc+rs` | `tc`, `rs`, `tc+rs` |
| First-minute plots | `tc`, `rs`, `tc+rs` | Not included |

The tables mark interrupted runs with `T/O` and retain samples through the last recorded runtime. A logged 1500-second timeout supplies the run time for that experiment. The full progress plots carry the last recorded upper bound through 25 minutes. The `rs` curves use dotted lines.

Generate the small and medium result tables in `scripts/generated/progress_tables.tex`.

```sh
python3 scripts/generate_paper_table.py
```

Pass `small` to generate `scripts/generated/small_table.tex` or `medium` to generate `scripts/generated/medium_table.tex`.

`scripts/generate_related_algorithms_table.py` reads the saved `.out` logs in `paper_results/` and `related_algorithms_results/`, scores the comparisons, and writes the LaTeX table. Run this command from the repository root to save the table in `scripts/generated/`.

```sh
python3 scripts/generate_related_algorithms_table.py --output scripts/generated/related_algorithms_comparison.tex
```

The first command writes the 25-minute progress figure to `scripts/generated/progress_plots.tex`. The second writes the first-minute figure to `scripts/generated/first_minute_progress_plots.tex`.

```sh
python3 scripts/generate_progress_plots.py
python3 scripts/generate_first_minute_progress_plots.py
```

Generate the DSatur–Lovász density heatmap with the command below. It writes `scripts/generated/heatmap_comparison.tex`.

```sh
python3 scripts/generate_dsatur_lovasz_density_heatmap.py
```

## Random Test Graphs

`data/test_graphs/er_gen.py` generates Erdos-Renyi graphs in the main graph
format. It requires `networkx`.

Example:

```sh
cd data/test_graphs
python3 er_gen.py 50 0.3 10
```

## Standalone Lovasz Helper

The tool in `tools/compute_lovasz/` computes Lovasz theta on complement of a graph using  
MOSEK. It is separate from the root binaries and has its own `Makefile`.

This binary was used to manually test which number of cores is most suitable for computation of certain graphs.

Build:

```sh
cd tools/compute_lovasz
make
```

Run:

```sh
./mosek_comp_lovasz <number_of_cores> <graph_file>
```

This helper accepts DIMACS edge files, simple edge lists with optional headers,
and square `0/1` adjacency matrices. See `tools/compute_lovasz/README.md` for
details.

## Data Sources

The file `data/links_to_reps.txt` lists the external graph repositories used
when collecting benchmark instances.

- [IRIDIA maximum clique benchmark page](https://iridia.ulb.ac.be/~fmascia/maximum_clique/#detp_hat300-1)
- [Network Repository DIMACS graphs](https://networkrepository.com/dimacs.php)
- [OEIS A265032](https://oeis.org/A265032/a265032.html)
