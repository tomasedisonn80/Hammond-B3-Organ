#pragma once

// Wooden panels as small banks of resonant modes: the Leslie cabinet ringing
// with its woofer, and the console knocking when keys and pedals move.
// Mode frequencies, Qs and levels are estimates for plywood and hardwood
// panels of these sizes, not measurements of a particular instrument.

#include "Common.h"

#include <array>
#include <cstddef>

namespace hammond::dsp {

struct WoodMode {
    double hz, q, left, right;
};

template <std::size_t N>
struct ModalBank {
    std::array<Biquad, N> modes{};
    std::array<double, N> left{}, right{};

    void prepare(double fs, const std::array<WoodMode, N>& table) noexcept {
        for (std::size_t i = 0; i < N; ++i) {
            modes[i].set_bandpass(fs, table[i].hz, table[i].q);
            left[i] = table[i].left;
            right[i] = table[i].right;
        }
        reset();
    }

    void reset() noexcept {
        for (auto& m : modes) m.reset();
    }

    // Adds the panel radiation, as heard on each side, to l and r.
    void process(double x, double& l, double& r) noexcept {
        for (std::size_t i = 0; i < N; ++i) {
            const double y = modes[i].process(x);
            modes[i].z1 = flush_denormal(modes[i].z1);
            modes[i].z2 = flush_denormal(modes[i].z2);
            l += left[i] * y;
            r += right[i] * y;
        }
    }
};

// Walls, back panels and shelves of a 122/147 cabinet. Alternating signs: a
// panel moves in or against the speaker, so the sum is coloured, not boosted.
inline constexpr std::array<WoodMode, 6> kLeslieCabinetModes{{
    {68.0, 14.0, 0.11, 0.10},
    {121.0, 22.0, -0.13, -0.09},
    {176.0, 26.0, 0.08, 0.12},
    {263.0, 30.0, -0.11, -0.06},
    {347.0, 28.0, 0.05, -0.09},
    {487.0, 24.0, -0.07, 0.05},
}};

// Keys bottoming on the console's key bed and cheek blocks.
inline constexpr std::array<WoodMode, 4> kKeyBedModes{{
    {183.0, 11.0, 0.9, 0.7},
    {394.0, 14.0, 0.7, 0.9},
    {742.0, 12.0, -0.5, -0.3},
    {1310.0, 9.0, 0.2, 0.35},
}};

// Pedals landing: the pedalboard frame, kick panel and floor.
inline constexpr std::array<WoodMode, 3> kPedalBoardModes{{
    {57.0, 7.0, 3.0, 2.85},
    {94.0, 10.0, -2.4, -2.55},
    {211.0, 12.0, 1.05, 0.9},
}};

// The mechanical noise of playing, as the room hears it. Inputs are one impulse
// per key or pedal movement, weighted by how hard it lands.
struct ConsoleThumps {
    ModalBank<4> keys{};
    ModalBank<3> pedals{};
    OnePole key_felt{}, pedal_felt{};
    double key_alpha{0.15}, pedal_alpha{0.04};
    std::uint32_t ringing{0}, ring_frames{48000};

    void prepare(double fs) noexcept {
        keys.prepare(fs, kKeyBedModes);
        pedals.prepare(fs, kPedalBoardModes);
        // Felt stops soften the blow. Gains keep it the same at every rate.
        key_alpha = 1.0 - std::exp(-kTwoPi * 1500.0 / fs);
        pedal_alpha = 1.0 - std::exp(-kTwoPi * 320.0 / fs);
        ring_frames = static_cast<std::uint32_t>(fs);
        reset();
    }

    void reset() noexcept {
        keys.reset();
        pedals.reset();
        key_felt.reset();
        pedal_felt.reset();
        ringing = 0;
    }

    void process(double key_hit, double pedal_hit, double gain, double& l, double& r) noexcept {
        if (key_hit != 0.0 || pedal_hit != 0.0) ringing = ring_frames;
        if (ringing == 0) return;
        if (--ringing == 0) {
            reset();
            return;
        }
        double tl = 0.0;
        double tr = 0.0;
        // An impulse of 1/alpha starts the felt pulse at unit height.
        keys.process(key_felt.process(key_hit, key_alpha), tl, tr);
        pedals.process(pedal_felt.process(pedal_hit, pedal_alpha), tl, tr);
        l += gain * tl;
        r += gain * tr;
    }
};

} // namespace hammond::dsp
