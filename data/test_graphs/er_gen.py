#!/usr/bin/env python3
import networkx as nx
import sys

def generate_erdos_renyi_graphs(n_vertices, edge_prob, num_graphs, output_prefix):
    """
    Generate N Erdos-Renyi random graphs and save them to files.
    
    Args:
        n_vertices: Number of vertices in each graph
        edge_prob: Probability of edge creation (e.g., 0.01, 0.05, 0.09)
        num_graphs: Number of graphs to generate
        output_prefix: Prefix for output files (e.g., "er200_01")
    """
    for i in range(1, num_graphs + 1):
        # Generate Erdos-Renyi random graph
        # G(n, p) model: n vertices, each edge exists with probability p
        G = nx.erdos_renyi_graph(n_vertices, edge_prob, seed=None)
        
        # Count edges
        m = G.number_of_edges()
        
        # Output filename
        filename = f"{output_prefix}_{i}.txt"
        
        # Write to file in the same format as your example
        with open(filename, 'w') as f:
            # First line: n m
            f.write(f"{n_vertices} {m}\n")
            
            # Write edges (sorted for consistency)
            edges = sorted(G.edges())
            for u, v in edges:
                # Vertices are 0-indexed in NetworkX, convert to 1-indexed
                f.write(f"{u+1} {v+1}\n")
        
        print(f"Generated {filename}: {n_vertices} vertices, {m} edges")

def main():
    if len(sys.argv) < 4:
        print("Usage: python3 er_gen.py <n_vertices> <edge_prob> <num_graphs>")
        print("Example: python3 er_gen.py 200 0.5 1000")
        print("\nThis will generate files: er200_5_1.txt, er200_5_2.txt, ..., er200_5_1000.txt")
        sys.exit(1)
    
    n_vertices = int(sys.argv[1])
    edge_prob = float(sys.argv[2])
    num_graphs = int(sys.argv[3])
    output_prefix = f"er{n_vertices}_{sys.argv[2].replace('.', '')[1:]}" #sys.argv[4]
    
    print(f"Generating {num_graphs} Erdos-Renyi graphs with:")
    print(f"  - {n_vertices} vertices")
    print(f"  - Edge probability: {edge_prob}")
    print(f"  - Output prefix: {output_prefix}")
    print()
    
    generate_erdos_renyi_graphs(n_vertices, edge_prob, num_graphs, output_prefix)
    print(f"\nSuccessfully generated {num_graphs} graphs!")

if __name__ == "__main__":
    main()