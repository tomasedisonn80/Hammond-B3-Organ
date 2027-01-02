#pragma once

#include "hammond/ProductionEngine.h"

#include <cstdint>

namespace hammond {

// Keys sounding now, whatever played them. Bit n is the nth key from the left.
struct HeldKeys {
    std::uint64_t upper{0};
    std::uint64_t lower{0};
    std::uint32_t pedals{0};

    [[nodiscard]] bool operator==(const HeldKeys&) const noexcept = default;
};

// What the editor needs to move like the instrument.
struct LiveTelemetry {
    RotorTelemetry rotor{};
    HeldKeys keys{};
    std::uint64_t blocks{0}; // Counts up while audio runs.
};

} // namespace hammond
