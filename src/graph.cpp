#include "graph.h"

// Standard library support for validation and container algorithms.
#include <algorithm>
#include <stdexcept>

int Graph::get_n_current() const {
    return n_current;
}

int Graph::get_n_max() const {
    return n_max;
}

int Graph::get_m_current() const {
    return m_current;
}

void Graph::add_vertex(int v){
    if(has_vertex(v))
        throw std::runtime_error("Error in add_vertex: v already exists.");
    if(v < 0 || v >= vertices.size())
        throw std::runtime_error("Error in add_vertex: v is out of bounds.");

    // Vertices are represented by bitsets; vertex_indicator marks the active
    // vertices in the current graph.
    vertices[v].resize(n_max);
    vertex_indicator.set(v);
    ++n_current;
    edges_are_sorted = false;
}

void Graph::remove_vertex(int v) {
    if(has_vertex(v)) {
        dbs_t& bset = vertices[v];
        // Remove all incident edges first so m_current stays consistent.
        for (int i = first_vertex(bset); i != npos_vertex(); i = next_vertex(bset, i)) {
            remove_edge(v, i);
        }
        bset.clear();
        vertex_indicator.reset(v);
    }
    else
        throw std::runtime_error("Error in remove_vertex: v does not exists.");
    --n_current;
    edges_are_sorted = false;
}

bool Graph::has_vertex(int v) const{
    if(v < 0 || v >= vertices.size()) return false;
    return vertex_indicator[v];
}

int Graph::get_vertex_degree(int v) const {
    if(!has_vertex(v))
        throw std::runtime_error("Error in get_vertex_degree: v does not exist");
    return vertices[v].count();
}

const dbs_t& Graph::get_vertices() const {
    return vertex_indicator;
}

const dbs_t& Graph::get_neighborhood(int v) const {
    if(!has_vertex(v)){
        throw std::runtime_error("Error in get_neighborhood: v does not exist");
    }
    return vertices[v];
}

std::vector<int> Graph::degeneracy_order() {
    const int n = n_current;
    const dbs_t& active = vertex_indicator;

    // Trivial cases have no useful relabeling to store.
    if (n <= 1) {
        std::vector<int> order;
        order.reserve(static_cast<std::size_t>(n));
        for (int v = first_vertex(active); v != npos_vertex(); v = next_vertex(active, v)) {
            order.push_back(v);
        }
        last_degeneracy_order.clear();
        has_degeneracy_order = false;
        return order;
    }

    // Compute degrees inside the currently active induced graph.
    std::vector<int> degree(n_max, -1);
    int max_degree = 0;
    for (int v = first_vertex(active); v != npos_vertex(); v = next_vertex(active, v)) {
        int deg = static_cast<int>((vertices[v] & active).count());
        degree[v] = deg;
        if (deg > max_degree) max_degree = deg;
    }

    // Build bucket offsets for a linear-time degeneracy ordering.
    std::vector<int> bin(static_cast<std::size_t>(max_degree) + 1, 0);
    for (int v = first_vertex(active); v != npos_vertex(); v = next_vertex(active, v)) {
        ++bin[static_cast<std::size_t>(degree[v])];
    }

    int start = 0;
    for (int d = 0; d <= max_degree; ++d) {
        int num = bin[static_cast<std::size_t>(d)];
        bin[static_cast<std::size_t>(d)] = start;
        start += num;
    }

    std::vector<int> vert(static_cast<std::size_t>(n));
    std::vector<int> pos(n_max, -1);
    for (int v = first_vertex(active); v != npos_vertex(); v = next_vertex(active, v)) {
        // vert stores vertices ordered by current degree, and pos is the
        // inverse map needed for bucket updates.
        int p = bin[static_cast<std::size_t>(degree[v])]++;
        pos[v] = p;
        vert[static_cast<std::size_t>(p)] = v;
    }

    for (int d = max_degree; d >= 1; --d) {
        bin[static_cast<std::size_t>(d)] = bin[static_cast<std::size_t>(d - 1)];
    }
    if (!bin.empty()) bin[0] = 0;

    // Matula-Beck style peeling: when v is removed, only later neighbors with
    // larger degree must move to the previous bucket.
    for (int i = 0; i < n; ++i) {
        int v = vert[static_cast<std::size_t>(i)];
        const dbs_t& Nv = vertices[v];
        for (int u = first_vertex(Nv); u != npos_vertex(); u = next_vertex(Nv, u)) {
            if (!active.test(u)) continue;
            if (pos[u] <= i) continue;
            if (degree[u] <= degree[v]) continue;

            int du = degree[u];
            int pu = pos[u];
            int pw = bin[static_cast<std::size_t>(du)];
            int w = vert[static_cast<std::size_t>(pw)];
            if (u != w) {
                vert[static_cast<std::size_t>(pu)] = w;
                vert[static_cast<std::size_t>(pw)] = u;
                pos[u] = pw;
                pos[w] = pu;
            }
            ++bin[static_cast<std::size_t>(du)];
            --degree[u];
        }
    }

    // Remember the old labels so initial_order() can undo this relabeling.
    std::vector<int> order = vert;
    last_degeneracy_order = order;
    has_degeneracy_order = true;

    // Map old vertex labels to dense labels following the degeneracy order.
    std::vector<int> mapping(n_max, -1);
    for (int i = 0; i < n; ++i) {
        int old_v = vert[static_cast<std::size_t>(i)];
        mapping[old_v] = i;
    }

    std::vector<dbs_t> new_vertices;
    new_vertices.reserve(static_cast<std::size_t>(n_max));
    for (int i = 0; i < n_max; ++i) {
        new_vertices.emplace_back(static_cast<std::size_t>(n_max));
    }
    dbs_t new_indicator(static_cast<std::size_t>(n_max));

    // Rebuild the active vertex bitset under the new labels.
    for (int old_v = first_vertex(active); old_v != npos_vertex(); old_v = next_vertex(active, old_v)) {
        int new_v = mapping[old_v];
        if (new_v >= 0) {
            new_indicator.set(static_cast<std::size_t>(new_v));
        }
    }

    int edge_count = 0;
    // Rebuild undirected adjacency under the new labels and count each edge once.
    for (int old_u = first_vertex(active); old_u != npos_vertex(); old_u = next_vertex(active, old_u)) {
        int new_u = mapping[old_u];
        const dbs_t& Nu = vertices[old_u];
        for (int old_v = first_vertex(Nu); old_v != npos_vertex(); old_v = next_vertex(Nu, old_v)) {
            if (!active.test(old_v)) continue;
            if (old_v < old_u) continue;
            int new_v = mapping[old_v];
            new_vertices[static_cast<std::size_t>(new_u)].set(static_cast<std::size_t>(new_v));
            new_vertices[static_cast<std::size_t>(new_v)].set(static_cast<std::size_t>(new_u));
            ++edge_count;
        }
    }

    vertices = std::move(new_vertices);
    vertex_indicator = std::move(new_indicator);
    m_current = edge_count;
    edges_are_sorted = false;

    return order;
}

void Graph::initial_order() {
    // Nothing to restore if no previous degeneracy relabeling was saved.
    if (!has_degeneracy_order || last_degeneracy_order.empty()) {
        return;
    }

    const dbs_t& active = vertex_indicator;
    const std::size_t order_size = last_degeneracy_order.size();

    // Restoration assumes current labels are indices in last_degeneracy_order.
    for (int v = first_vertex(active); v != npos_vertex(); v = next_vertex(active, v)) {
        if (static_cast<std::size_t>(v) >= order_size) {
            return;
        }
    }

    // mapping[current_label] = original_label.
    std::vector<int> mapping(n_max, -1);
    for (std::size_t i = 0; i < order_size; ++i) {
        mapping[static_cast<int>(i)] = last_degeneracy_order[i];
    }

    std::vector<dbs_t> new_vertices;
    new_vertices.reserve(static_cast<std::size_t>(n_max));
    for (int i = 0; i < n_max; ++i) {
        new_vertices.emplace_back(static_cast<std::size_t>(n_max));
    }
    dbs_t new_indicator(static_cast<std::size_t>(n_max));

    // Restore the active vertex set to original labels.
    for (int cur_v = first_vertex(active); cur_v != npos_vertex(); cur_v = next_vertex(active, cur_v)) {
        int old_v = mapping[cur_v];
        if (old_v >= 0) {
            new_indicator.set(static_cast<std::size_t>(old_v));
        }
    }

    int edge_count = 0;
    // Restore adjacency to original labels and count each undirected edge once.
    for (int cur_u = first_vertex(active); cur_u != npos_vertex(); cur_u = next_vertex(active, cur_u)) {
        int old_u = mapping[cur_u];
        if (old_u < 0) continue;
        const dbs_t& Nu = vertices[cur_u];
        for (int cur_v = first_vertex(Nu); cur_v != npos_vertex(); cur_v = next_vertex(Nu, cur_v)) {
            if (!active.test(cur_v)) continue;
            if (cur_v < cur_u) continue;
            int old_v = mapping[cur_v];
            if (old_v < 0) continue;
            new_vertices[static_cast<std::size_t>(old_u)].set(static_cast<std::size_t>(old_v));
            new_vertices[static_cast<std::size_t>(old_v)].set(static_cast<std::size_t>(old_u));
            ++edge_count;
        }
    }

    vertices = std::move(new_vertices);
    vertex_indicator = std::move(new_indicator);
    m_current = edge_count;
    edges_are_sorted = false;
    last_degeneracy_order.clear();
    has_degeneracy_order = false;
}

void Graph::add_edge(int v1, int v2) {
    if(!has_vertex(v1) || !has_vertex(v2)){
        throw std::runtime_error("Error in add_edge: One or both end points do not exist.");
    }
    if (v1 == v2){
        throw std::runtime_error("Error in add_edge: Self loops are not allowed.");
    }
    
    if(vertices[v1][v2]){
        throw std::runtime_error("Error in add_edge: Edge already exists.");
    }

    if(vertices[v2][v1]){
        throw std::runtime_error("Error in add_edge: Bug, edges are not synced");
    }

    // Store every edge symmetrically because the graph is undirected.
    vertices[v1].set(v2);
    vertices[v2].set(v1);
    ++m_current;
    edges_are_sorted = false;
}

void Graph::remove_edge(int v1, int v2) {
    if(!has_vertex(v1) || !has_vertex(v2)){
        throw std::runtime_error("Error in remove_edge: One or both end points do not exist.");
    }
    if (v1 == v2){
        throw std::runtime_error("Error in remove_edge: Self loops are not allowed.");
    }
    if(!has_edge(v1, v2)){
        throw std::runtime_error("Error in remove_edge: Edge already exists.");
    }
    if(!has_edge(v2, v1)){
        throw std::runtime_error("Error in remove_edge: Bug, edges are not synced");
    }

    // Remove both directions and invalidate the cached sorted edge order.
    vertices[v1].reset(v2);
    vertices[v2].reset(v1);
    --m_current;
    edges_are_sorted = false;
}

bool Graph::has_edge(int v1, int v2) const {
    if(!has_vertex(v1) || !has_vertex(v2)){
        return false;
    }
    return vertices[v1][v2];
}

const std::vector<Edge>& Graph::get_sorted_edges() {
    // sorted_edges is cached until a vertex or edge modification invalidates it.
    if(edges_are_sorted) return sorted_edges;
    edges_are_sorted = true;

    sorted_edges.clear();
    sorted_edges.resize(m_current);

    if (m_current == 0) {
        return sorted_edges;
    }

    std::vector<Edge> edges;
    edges.reserve(static_cast<std::size_t>(m_current));

    std::vector<int> common_sizes;
    common_sizes.reserve(edges.capacity());

    // Compute each undirected edge once together with its number of common
    // neighbors, which is used as the sorting key.
    int max_common = 0;
    for (int u = first_vertex(vertex_indicator); u != npos_vertex(); u = next_vertex(vertex_indicator, u)) {
        const auto& neighbors_u = vertices[u];
        for (int v = first_vertex(neighbors_u); v != npos_vertex(); v = next_vertex(neighbors_u, v)) {
            if (u >= v) continue;

            int cn = static_cast<int>((neighbors_u & vertices[v]).count());
            edges.emplace_back(u, v);
            common_sizes.push_back(cn);
            if (cn > max_common) {
                max_common = cn;
            }
        }
    }

    if (edges.empty()) {
        return sorted_edges;
    }

    // Counting sort by common-neighbor count.
    std::vector<std::size_t> offsets(static_cast<std::size_t>(max_common) + 1, 0);
    for (int cn : common_sizes) {
        ++offsets[static_cast<std::size_t>(cn)];
    }

    std::size_t run = 0;
    for (std::size_t i = 0; i < offsets.size(); ++i) {
        std::size_t count = offsets[i];
        offsets[i] = run;
        run += count;
    }

    for (std::size_t idx = 0; idx < edges.size(); ++idx) {
        auto bucket = static_cast<std::size_t>(common_sizes[idx]);
        auto pos = offsets[bucket]++;
        sorted_edges[pos] = edges[idx];
    }

    return sorted_edges;
}
