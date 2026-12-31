#pragma once

// Gaussian elimination for the small dense systems of the valve solvers. Every
// loop bound is a constant, so the compiler unrolls and vectorizes the rows.

#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace hammond::dsp {

template <std::size_t N, std::size_t C, bool Pivot>
inline void eliminate_column(std::array<std::array<double, N>, N>& jac,
                             std::array<double, N>& f) noexcept {
    if constexpr (Pivot) {
        std::size_t pivot = C;
        for (std::size_t r = C + 1; r < N; ++r) {
            if (std::fabs(jac[r][C]) > std::fabs(jac[pivot][C])) pivot = r;
        }
        if (pivot != C) {
            std::swap(jac[pivot], jac[C]);
            std::swap(f[pivot], f[C]);
        }
    }
    const double scale = 1.0 / jac[C][C];
    for (std::size_t r = C + 1; r < N; ++r) {
        const double m = jac[r][C] * scale;
        // Whole rows: the columns left of the pivot are never read again.
        for (std::size_t k = 0; k < N; ++k) jac[r][k] -= m * jac[C][k];
        f[r] -= m * f[C];
    }
}

// Leaves jac upper triangular and f transformed to match.
template <std::size_t N, bool Pivot, std::size_t... C>
inline void eliminate(std::array<std::array<double, N>, N>& jac, std::array<double, N>& f,
                      std::index_sequence<C...>) noexcept {
    (eliminate_column<N, C, Pivot>(jac, f), ...);
}

} // namespace hammond::dsp
