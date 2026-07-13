# Improving Upper Bounds of MCP Using Reduction Rules

This repository contains C++17 code and experiment data for improving upper
bounds for the Maximum Clique Problem (MCP). The implementation combines
truss-core based reduction rules with several clique upper bounds. It also
contains a struction variant that records how cliques in reduced graphs lift
back to the original graph.

The repository includes benchmark instances, saved experiment logs, and Python
scripts that convert those logs into LaTeX tables and plots.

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
    and Lovasz theta on dense graphs
- Upper-bound improvement algorithms:
  - `tc`: truss-core based upper-bound improvement
  - `tc_struc`: truss-core improvement with struction and clique lifting
- Batch experiment driver for the paper benchmark sets.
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
|-- tools/compute_lovasz/       standalone MOSEK Lovasz theta program
|-- Makefile                    root C++ build
`-- dependencies.txt            basic system dependency note
```

The saved paper logs are stored below
`data/paper_picked_graphs/*/paper_results/`. Generated LaTeX fragments are
stored below `scripts/generated/`.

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

Build in debug mode:

```sh
make BUILD=debug
make BUILD=debug ub_improve
```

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

The output reports the final clique number when the lower and upper bounds
meet, and it prints clique vertices with 1-based labels.

The optional `initial_lowerbound` and `initial_upperbound` arguments are
warm-start values. The initial lower bound is used only as a size, not as a
verified list of clique vertices.

## Batch Experiments

The `main` binary runs the paper-style batch experiments. The benchmark folder,
timeout, and resume point are configured directly in `src/main.cpp` inside
`run_experiments()`.

By default, it uses:

```text
data/paper_picked_graphs/small_graphs
```

Run:

```sh
./build/bin/main
```

The batch driver tests four upper-bound families. The folder names `Degree`
and `Lovasz` are legacy labels: `Degree` runs the `degree_density` upper bound,
and `Lovasz` runs the adaptive `sdp` upper bound.

```text
Trivial, Degree, DSatur, Lovasz
```

and both algorithms:

```text
tc, tc_struc
```

The output layout is:

```text
data/paper_picked_graphs/<set>/results/<upper-bound>/<algorithm>/<graph>.out
```

The checked-in paper logs use the similar directory name `paper_results`.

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

Internal tests are compiled into the project and are controlled by
`RUN_TESTS` in `include/config.h`. The available checks include:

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

Generate result tables:

```sh
python3 scripts/generate_paper_table.py small
python3 scripts/generate_paper_table.py medium
```

Generate progress plots:

```sh
python3 scripts/generate_progress_plots.py
python3 scripts/generate_first_minute_progress_plots.py
python3 scripts/generate_dsatur_lovasz_density_heatmap.py
```

Repair older DSatur logs that miss an initial upper-bound line:

```sh
python3 scripts/repair_dsatur_tc_missing_upperbounds.py
```

This repair script scans only `DSatur/tc/*.out` files under
`data/paper_picked_graphs/*/paper_results/` and edits only logs that are missing
an initial `Current upperbound is:` line.

## Random Test Graphs

`data/test_graphs/er_gen.py` generates Erdos-Renyi graphs in the main graph
format. It requires `networkx`.

Example:

```sh
cd data/test_graphs
python3 er_gen.py 50 0.3 10
```

## Standalone Lovasz Helper

The tool in `tools/compute_lovasz/` computes Lovasz theta on a graph using
MOSEK. It is separate from the root binaries and has its own `Makefile`.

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
