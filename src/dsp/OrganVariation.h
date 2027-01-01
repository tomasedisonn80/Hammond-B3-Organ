#pragma once

// Deterministic "this particular organ" tolerances. A serial number picks one
// instrument; the ageing control sets how far its parts have drifted.

#include <cstdint>

namespace hammond::dsp {

// Repeatable value in [-1, 1) for one component of one organ.
[[nodiscard]] inline double component_tolerance(std::uint32_t serial,
                                                std::uint32_t component) noexcept {
    std::uint64_t z = (static_cast<std::uint64_t>(serial) << 32U) + component +
                      std::uint64_t{0x9e3779b97f4a7c15};
    z = (z ^ (z >> 30U)) * std::uint64_t{0xbf58476d1ce4e5b9};
    z = (z ^ (z >> 27U)) * std::uint64_t{0x94d049bb133111eb};
    z ^= z >> 31U;
    return static_cast<double>(z >> 11U) * 0x1.0p-52 - 1.0;
}

} // namespace hammond::dsp
