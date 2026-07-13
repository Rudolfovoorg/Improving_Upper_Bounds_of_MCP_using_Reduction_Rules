#pragma once

#include <boost/dynamic_bitset.hpp>

#include <algorithm>

// Dynamic bitsets represent sets of vertex ids throughout the codebase.
// A set bit means that the corresponding vertex is present in the set.
using dbs_t = boost::dynamic_bitset<>;

// Canonical representation of an undirected edge. The endpoints are stored in
// increasing order, so Edge(2, 5) and Edge(5, 2) have the same representation.
class Edge {
public:
    Edge() : v1(-1), v2(-1) {}
    Edge(int v1, int v2) : v1(std::min(v1, v2)), v2(std::max(v1, v2)) {}
    int v1, v2;
};
