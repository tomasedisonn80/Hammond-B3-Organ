#pragma once

#include "hammond/ProductionEngine.h"

#include <algorithm>
#include <atomic>
#include <cstdint>

namespace hammond {

// What an open editor shows moving. Each keys field has one bit per key, the
// leftmost key in bit 0.
struct HeldKeys {
    std::uint64_t upper{0};
    std::uint64_t lower{0};
    std::uint32_t pedals{0};

    [[nodiscard]] bool operator==(const HeldKeys&) const noexcept = default;
};

struct LiveTelemetry {
    RotorTelemetry rotor{};
    HeldKeys keys{};
    // Counts audio blocks, so a reader can tell a stopped host from a held value.
    std::uint32_t blocks{0};
};

[[nodiscard]] inline HeldKeys held_keys(const Engine& engine) noexcept {
    HeldKeys held{};
    for (std::uint32_t key = 0; key < kManualKeyCount; ++key) {
        const auto note = kMinManualMidiNote + key;
        held.upper |= static_cast<std::uint64_t>(engine.key_down(Manual::Upper, note)) << key;
        held.lower |= static_cast<std::uint64_t>(engine.key_down(Manual::Lower, note)) << key;
    }
    for (std::uint32_t pedal = 0; pedal < kPedalCount; ++pedal) {
        const PedalId id{static_cast<std::uint8_t>(pedal + 1)};
        held.pedals |= static_cast<std::uint32_t>(engine.pedal_down(id)) << pedal;
    }
    return held;
}

// One audio thread publishes, one interface thread reads. Lock-free; every field
// stands alone, so a read that lands mid-publish is still a valid picture.
class LiveTelemetryMailbox {
public:
    void publish(const RotorTelemetry& rotor, const HeldKeys& keys) noexcept {
        horn_angle_.store(rotor.horn_angle_turns, std::memory_order_relaxed);
        drum_angle_.store(rotor.drum_angle_turns, std::memory_order_relaxed);
        horn_hz_.store(rotor.horn_hz, std::memory_order_relaxed);
        drum_hz_.store(rotor.drum_hz, std::memory_order_relaxed);
        active_.store(rotor.leslie_active, std::memory_order_relaxed);
        raise(peak_left_, rotor.peak_left);
        raise(peak_right_, rotor.peak_right);
        upper_.store(keys.upper, std::memory_order_relaxed);
        lower_.store(keys.lower, std::memory_order_relaxed);
        pedals_.store(keys.pedals, std::memory_order_relaxed);
        blocks_.fetch_add(1, std::memory_order_release);
    }

    // Peaks are the highest since the previous read, which starts them again.
    [[nodiscard]] LiveTelemetry read() noexcept {
        LiveTelemetry live{};
        live.blocks = blocks_.load(std::memory_order_acquire);
        live.rotor.horn_angle_turns = horn_angle_.load(std::memory_order_relaxed);
        live.rotor.drum_angle_turns = drum_angle_.load(std::memory_order_relaxed);
        live.rotor.horn_hz = horn_hz_.load(std::memory_order_relaxed);
        live.rotor.drum_hz = drum_hz_.load(std::memory_order_relaxed);
        live.rotor.leslie_active = active_.load(std::memory_order_relaxed);
        live.rotor.peak_left = peak_left_.exchange(0.0F, std::memory_order_relaxed);
        live.rotor.peak_right = peak_right_.exchange(0.0F, std::memory_order_relaxed);
        live.keys.upper = upper_.load(std::memory_order_relaxed);
        live.keys.lower = lower_.load(std::memory_order_relaxed);
        live.keys.pedals = pedals_.load(std::memory_order_relaxed);
        return live;
    }

private:
    static void raise(std::atomic<float>& peak, float value) noexcept {
        peak.store(std::max(peak.load(std::memory_order_relaxed), value),
                   std::memory_order_relaxed);
    }

    std::atomic<double> horn_angle_{0.0};
    std::atomic<double> drum_angle_{0.0};
    std::atomic<double> horn_hz_{0.0};
    std::atomic<double> drum_hz_{0.0};
    std::atomic<float> peak_left_{0.0F};
    std::atomic<float> peak_right_{0.0F};
    std::atomic<bool> active_{false};
    std::atomic<std::uint64_t> upper_{0};
    std::atomic<std::uint64_t> lower_{0};
    std::atomic<std::uint32_t> pedals_{0};
    std::atomic<std::uint32_t> blocks_{0};
};

} // namespace hammond
