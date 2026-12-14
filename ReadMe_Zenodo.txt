Dataset for the article “Improving Upper Bounds for the Maximum Clique Problem using Reduction Rules”
Created on 2026-07-13 by Aljaž Krpan and Janez Povh
Last updated on 2026-12-13

GENERAL INFORMATION
-------------------

This dataset contains the benchmark graphs, experimental results and C++17 source code used to study upper bounds on the clique number of a graph. The clique number is the size of a maximum clique. The study compares three reduction methods with three existing algorithms for the Maximum Clique Problem (MCP).

The main experiments cover 40 small and 33 medium benchmark graphs. For each graph, we tested six algorithms with four upper-bound functions. Together, these two benchmark sets contain 1,752 run logs, including partial logs from interrupted runs. The Python scripts generate the tables and figures in the article from the saved results.

Data collection began in mid-2025. The latest timestamp in the archived experiment logs is 2026-11-19.

Authors and contact information

Aljaž Krpan – Lead researcher
Rudolfovo – Science and Technology Centre Novo mesto
Podbreznik 15, 8000 Novo mesto, Slovenia
aljaz.krpan@rudolfovo.eu

Janez Povh – Supervisor
Rudolfovo – Science and Technology Centre Novo mesto
Podbreznik 15, 8000 Novo mesto, Slovenia
janez.povh@rudolfovo.eu
ORCID 0000-0002-9856-1476
SICRIS ID 22649

Funding

The Slovenian Research and Innovation Agency (ARIS) co-funded this research through the project Quantum Solver for Hard Binary Quadratic Problems (Grant No. J7-50186) and the annual work programme of Rudolfovo. The QEC4QEA project (Grant Agreement No. 101194322) also co-funded this research. The European High Performance Computing Joint Undertaking (EuroHPC JU) and participating countries, including Slovenia, funded QEC4QEA under the Horizon Europe research and innovation programme.

SHARING AND ACCESS
------------------

Data licence – Creative Commons Attribution 4.0 International (CC BY 4.0)
GitHub repository – https://github.com/Rudolfovoorg/Improving_Upper_Bounds_of_MCP_using_Reduction_Rules

FILES AND DIRECTORIES
---------------------

The main benchmark sets are in data/paper_picked_graphs/small_graphs/ and data/paper_picked_graphs/medium_graphs/. Each directory contains graph files, a lower_bounds.lbs file and two sets of experiment logs.

- paper_results/ contains the logs for the three proposed methods.
- related_algorithms_results/ contains the logs for the three comparison algorithms.

Within each results directory, the first folder identifies the upper-bound function and the second identifies the algorithm. The log file has the same base name as the graph file. For example, the run for C125-9.txt with DSatur and the combined reduction method is in data/paper_picked_graphs/small_graphs/paper_results/DSatur/tc_struc/C125-9.out.

Other data and software

- data/unproven_graphs/ contains C500-9, C1000-9 and C2000-9. Its paper_results/ directory contains separate logs for these three instances.
- data/test_graphs/ contains 150 Erdős–Rényi test graphs and the Python script er_gen.py used to generate random graphs.
- data/links_to_reps.txt lists the sources of the benchmark graphs.
- include/ and src/ contain the C++ headers and source files for the graph representation, bounds, algorithms and experiment drivers.
- tests/ contains checks for graph reductions, the comparison algorithms, semidefinite programming (SDP) certificates and the batch driver.
- scripts/ contains Python scripts that process the logs. The scripts/generated/ directory contains the LaTeX tables, progress plots and density heatmap.
- tools/compute_lovasz/ contains a separate MOSEK program that computes the Lovász theta function of the complement of the input graph.

METHODS
-------

Benchmark sources

- IRIDIA maximum clique benchmarks – https://iridia.ulb.ac.be/~fmascia/maximum_clique/#detp_hat300-1
- Network Repository DIMACS graphs – https://networkrepository.com/dimacs.php
- OEIS A265032 – https://oeis.org/A265032/a265032.html

Experiment design

Each run on the small and medium benchmark sets had a time limit of 1,500 seconds (25 minutes). The separate experiments in data/unproven_graphs/ used different settings.

Algorithms and folder names

- tc applies truss-core reduction.
- struc applies struction alone. The article labels this method rs.
- tc_struc combines truss-core reduction and struction. The article labels this method tc+rs.
- sea applies Sequential Elimination (SEA).
- rsea applies Repeated Sequential Elimination (R-SEA).
- discarding applies the DISCARDING algorithm.

Upper-bound functions and folder names

- Trivial (trivial) uses the number of vertices in the current graph.
- Degree (degree_density) combines bounds based on the maximum degree and the number of edges.
- DSatur (dsatur) uses the number of colours in a proper vertex colouring produced by DSatur.
- Lovasz (sdp) uses an adaptive SDP bound. By default, the implementation uses strict vector colouring when the edge density of the current graph is below 0.5. For densities of 0.5 or greater, it computes the Lovász theta function of the complement of that graph.

Software and reproduction

To regenerate the tables and figures from the saved logs, use Python 3 and the commands in the “Paper Tables and Plots” section of README.md. These scripts use the Python standard library. Generating new random graphs with er_gen.py also requires NetworkX.

To build and run the experiments, use a C++17 compiler, Make, Boost headers and the MOSEK 11.1 C API headers and library. The batch driver uses POSIX process functions. The SDP computations require a MOSEK licence. See README.md for installation, build and execution instructions.

The batch driver writes new results for the proposed methods to results/ in each benchmark directory. The reporting scripts read the saved results from paper_results/. Running the comparison algorithms again overwrites matching files in related_algorithms_results/. Use a working copy of the archive to preserve the original logs.

DATA FORMATS AND VARIABLES
--------------------------

Graph files (.txt)

The first line gives the number of vertices (n) and the number of edges (m). Each of the next m lines gives the endpoints u and v of one undirected edge. Vertex labels range from 1 to n.

    n m
    u1 v1
    u2 v2
    ...

Known lower bounds (lower_bounds.lbs)

Each line contains a graph filename and a known clique size, separated by whitespace. For example, “C125-9.txt 34” gives a lower bound of 34 vertices. Match entries by filename. The file may also list graphs outside the current benchmark set.

Experiment logs (.out and .txt)

- “Computing graph” identifies the input file.
- “lb” or “lowerbound” gives the lower bound on the clique number. “ub” or “Current upperbound” gives the upper bound. Both are measured in vertices.
- “Start time” gives the date and time at which a run or reduction step began. “at time” gives elapsed time at a progress update. “Execute time” gives the duration of a step or of the whole run. Units are days (d), hours (h), minutes (m), seconds (s) and milliseconds (ms). A blank duration represents zero recorded milliseconds.
- “Vertex queue/removed” and “Edge queue/removed” give the number of items still in the queue and the number removed during the reduction step, in that order.
- “Clique number” gives the exact clique size when the bounds meet.
- “Clique vertices” lists one-based vertex labels when a clique is available. If the run starts with a known clique size alone, the log may contain a list of repeated 1s. These are placeholders and cannot be used to reconstruct a clique.

Completed comparison runs also report the following fields.

- “Final lower bound” and “Final upper bound” give the bounds at the end of the run.
- “Status: optimal” means the bounds are equal. “Status: completed” means the algorithm finished with a gap between the bounds.
- “Upper-bound calls” counts evaluations of the upper-bound function.
- “Vertex eliminations” counts elimination operations across all stages and subgraphs. The same vertex can appear in several subgraphs.

A “[timeout]” entry means that the run reached the time limit. Of the 443 batch logs with this entry, 18 contain no initial upper bound. Some other logs end without a final summary or a timeout entry. Treat missing bounds as unavailable.

C2000-9 debug log

The file data/unproven_graphs/paper_results/k_core_debug_log_C2000-9.txt records each vertex removal. Each line gives the zero-based vertex ID, the upper bound on the clique number of the graph induced by its remaining neighbours, and the elapsed time in seconds since the reduction began. Add 1 to the vertex ID to obtain its label in C2000-9.txt.
