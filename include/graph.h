#pragma once

#include "base_types.h"
#include <memory>
#include <iostream>
#include <list>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Parameters;
class CliqueUpperBound;

// Helpers for iterating boost::dynamic_bitset vertex sets without exposing
// boost's unsigned sentinel at each call site.
inline int first_vertex(const dbs_t& b) {
    return static_cast<int>(b.find_first());
}

inline constexpr int npos_vertex() noexcept {
    return static_cast<int>(dbs_t::npos);
}

inline int next_vertex(const dbs_t& b, int pos) {
    return static_cast<int>(b.find_next(static_cast<size_t>(pos)));
}

// Mutable undirected graph with fixed maximum vertex id range [0, n_max).
// Active vertices are tracked separately from adjacency so reductions can
// remove vertices while preserving their original ids.
class Graph {
public:
    Graph() : n_max(0), m_max(0){}
    Graph(int n_max, int m_max) : n_max(n_max), m_max(m_max), n_current(0), m_current(0),
        vertices(n_max), vertex_indicator(n_max) {}

    // Current active graph size.
    int get_n_current() const;
    int get_n_max() const;
    int get_m_current() const;

    // Vertex operations update the active-vertex indicator. Removing a vertex
    // also removes all incident edges.
    void add_vertex(int v);
    void remove_vertex(int v);
    bool has_vertex(int v) const;
    int get_vertex_degree(int v) const;

    // Read-only access to the active vertex set and adjacency bitsets.
    const dbs_t& get_vertices() const;
    const dbs_t& get_neighborhood(int v) const;

    // Relabel the active graph into degeneracy order and remember enough state
    // for initial_order() to restore the previous labels.
    std::vector<int> degeneracy_order();
    void initial_order();

    // Edge operations maintain symmetric adjacency and m_current.
    void add_edge(int v1, int v2);
    void remove_edge(int v1, int v2);
    bool has_edge(int v1, int v2) const;

    // Returns active edges in canonical Edge order. The internal cache is
    // invalidated by graph mutations.
    const std::vector<Edge>& get_sorted_edges();


    // Lightweight induced-subgraph view. It stores only the vertex set and
    // delegates edge queries to the owning graph.
    class InducedGraphView {
    public:
        InducedGraphView(const Graph& g, const dbs_t& verts)
            : graph(g), vertices(verts) {}

        bool has_edge(int v1, int v2) const { return vertices.test(v1) && vertices.test(v2) && graph.has_edge(v1, v2); }
        bool has_vertex(int v) const { return vertices.test(v); }
        const dbs_t& get_vertices() const { return vertices; }
        const Graph& get_full_graph() const {return graph; }

    private:
        const Graph& graph;
        dbs_t vertices;
    };
    InducedGraphView make_view(const dbs_t& verts) const { return InducedGraphView(*this, verts); }

private:
    // n_max and m_max describe the original capacity; n_current and m_current
    // describe the active graph after reductions.
    int n_max, m_max, n_current, m_current;

    // vertices[v] is the adjacency bitset of v. vertex_indicator marks active
    // vertices, so an inactive vertex may still have capacity in vertices.
    std::vector<dbs_t> vertices;
    dbs_t vertex_indicator;

    // Cached sorted active-edge list.
    std::vector<Edge> sorted_edges;
    bool edges_are_sorted = false;

    // Saved relabeling used to undo degeneracy_order().
    std::vector<int> last_degeneracy_order;
    bool has_degeneracy_order = false;
};
