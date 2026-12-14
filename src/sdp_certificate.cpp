#include "sdp_certificate.h"

#include <algorithm>
#include <cfenv>
#include <cfloat>
#include <cmath>
#include <limits>
#include <stdexcept>
#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#if defined(__FAST_MATH__)
#error "SDP certificate verification requires IEEE arithmetic without fast-math."
#endif

namespace sdp_certificate {
namespace {

constexpr double infinity = std::numeric_limits<double>::infinity();

// One nextafter step encloses an exact elementary operation evaluated in
// round-to-nearest, including subnormal results. Only nonnegative inputs are
// passed to the upward operations below.
double up(double value) { return std::nextafter(value, infinity); }
double down(double value) { return std::nextafter(value, -infinity); }
double add_up(double lhs, double rhs) {
    if (lhs == 0.0) return rhs;
    if (rhs == 0.0) return lhs;
    return up(lhs + rhs);
}
double multiply_up(double lhs, double rhs) { return up(lhs * rhs); }
double divide_up(double lhs, double rhs) { return up(lhs / rhs); }

bool ieee_arithmetic() {
    if (!std::numeric_limits<double>::is_iec559 || FLT_EVAL_METHOD != 0 ||
        std::fegetround() != FE_TONEAREST) return false;
#if defined(__SSE__)
    // Rump's underflow bounds assume gradual underflow, not FTZ or DAZ.
    if ((_mm_getcsr() & ((1u << 15) | (1u << 6))) != 0) return false;
#endif
    return true;
}

} // namespace

Matrix::Matrix(int dimension)
    : dimension_(dimension),
      entries_(static_cast<std::size_t>(std::max(dimension, 0)) *
               static_cast<std::size_t>(std::max(dimension, 0)), 0.0),
      row_errors_(static_cast<std::size_t>(std::max(dimension, 0)), 0.0) {
    if (dimension < 0) throw std::invalid_argument("Negative SDP certificate dimension.");
}

void Matrix::set(int row, int column, double value) {
    if (row < 0 || column < 0 || row >= dimension_ || column >= dimension_ || row == column)
        throw std::out_of_range("Invalid SDP certificate off-diagonal entry.");
    if (row < column) std::swap(row, column);
    entries_[static_cast<std::size_t>(column) * dimension_ + row] = value;
    finite_ = finite_ && std::isfinite(value);
}

void Matrix::set_difference(int row, int column, double lhs, double rhs) {
    const double value = lhs - rhs;
    set(row, column, value);
    if (!std::isfinite(lhs) || !std::isfinite(rhs) || !std::isfinite(value)) {
        finite_ = false;
        return;
    }
    // A full adjacent spacing is a conservative bound on subtraction rounding.
    // Each off-diagonal error contributes to both symmetric row sums.
    const double radius = std::max(up(value) - value, value - down(value));
    row_errors_[row] = add_up(row_errors_[row], radius);
    row_errors_[column] = add_up(row_errors_[column], radius);
    finite_ = finite_ && std::isfinite(radius) &&
              std::isfinite(row_errors_[row]) && std::isfinite(row_errors_[column]);
}

bool Matrix::verifies(MSKenv_t env, int integer_bound) const {
    if (!finite_ || integer_bound < 1 || dimension_ == 0 || !ieee_arithmetic()) return false;

    // In exact arithmetic a+1 < integer_bound+1, so positive definiteness
    // certifies floor(t) <= integer_bound even when floating-point a+1 would
    // round back up to integer_bound+1. We never round that objective down.
    const double a = down(static_cast<double>(integer_bound));
    const double n = static_cast<double>(dimension_);
    const double unit_roundoff = std::numeric_limits<double>::epsilon() / 2.0;
    const double nu = multiply_up(n + 1.0, unit_roundoff);
    if (!(nu < 0.5)) return false;
    const double gamma = divide_up(nu, down(1.0 - nu));

    // Rump (2006), Theorem 2.3 and Corollary 2.7:
    // https://www.tuhh.de/ti3/paper/rump/Ru06c.pdf
    // With constant diagonal a, alpha_ij <= gamma_(n+1), so
    // ||Delta(A)||_2 <= n * (gamma*a/(1-gamma) + 3*(2*n+a)*eta).
    // Subtract this bound and the construction-error row-sum bound before
    // ordinary Cholesky. Successful factorization then proves that the exact
    // reconstructed certificate matrix is positive definite.
    const double diagonal_error = multiply_up(gamma, divide_up(a, down(1.0 - gamma)));
    const double underflow_error = multiply_up(
        multiply_up(3.0, add_up(2.0 * n, a)), std::numeric_limits<double>::denorm_min());
    const double factorization_error = multiply_up(n, add_up(diagonal_error, underflow_error));
    const double construction_error = *std::max_element(row_errors_.begin(), row_errors_.end());
    const double shift = add_up(factorization_error, construction_error);
    const double shifted_diagonal = down(a - shift);
    if (!std::isfinite(shift) || !(shifted_diagonal > 0.0)) return false;

    std::vector<double> factor = entries_;
    for (int i = 0; i < dimension_; ++i)
        factor[static_cast<std::size_t>(i) * dimension_ + i] = shifted_diagonal;
    if (MSK_potrf(env, MSK_UPLO_LO, dimension_, factor.data()) != MSK_RES_OK ||
        !ieee_arithmetic()) return false;
    for (int column = 0; column < dimension_; ++column) {
        if (!(factor[static_cast<std::size_t>(column) * dimension_ + column] > 0.0)) return false;
        for (int row = column; row < dimension_; ++row)
            if (!std::isfinite(factor[static_cast<std::size_t>(column) * dimension_ + row])) return false;
    }
    return true;
}

int Matrix::verified_upper_bound(MSKenv_t env, int suggested, int fallback) const {
    if (dimension_ == 0) return 0;
    if (fallback < 1 || fallback > dimension_)
        throw std::invalid_argument("Invalid SDP certificate fallback bound.");
    if (!finite_ || !ieee_arithmetic()) return fallback;

    int failed = std::max(1, std::min(suggested, fallback));
    if (failed == fallback) return fallback;
    if (verifies(env, failed)) return failed;

    // Usually the original integer candidate is verified in one factorization.
    // If it is not, repair it by raising the diagonal. Exponential search avoids
    // testing every intervening integer after a very inaccurate early stop.
    int step = 1;
    int verified = fallback;
    while (failed < fallback - 1) {
        const int candidate = failed + std::min(step, fallback - failed);
        if (candidate == fallback) break; // the fallback is independently valid
        if (verifies(env, candidate)) {
            verified = candidate;
            break;
        }
        failed = candidate;
        step = std::min(step, (fallback - failed) / 2) * 2;
        if (step == 0) step = 1;
    }
    while (verified - failed > 1) {
        const int candidate = failed + (verified - failed) / 2;
        if (verifies(env, candidate)) verified = candidate;
        else failed = candidate;
    }
    return verified;
}

} // namespace sdp_certificate
