#pragma once

#include <mosek.h>
#include <vector>

namespace sdp_certificate {

// Both SDP certificates have diagonal t-1. Off-diagonal floating-point
// coefficients are treated as exact dyadic numbers, except where set_difference
// explicitly encloses the rounding error of an affine reconstruction.
class Matrix {
public:
    explicit Matrix(int dimension);

    void set(int row, int column, double value);
    void set_difference(int row, int column, double lhs, double rhs);

    // suggested is only a starting point, never a trusted bound. fallback must
    // already be a valid combinatorial upper bound. Failed checks cannot lower it.
    int verified_upper_bound(MSKenv_t env, int suggested, int fallback) const;

private:
    bool verifies(MSKenv_t env, int integer_bound) const;

    int dimension_;
    std::vector<double> entries_;
    std::vector<double> row_errors_;
    bool finite_ = true;
};

} // namespace sdp_certificate
