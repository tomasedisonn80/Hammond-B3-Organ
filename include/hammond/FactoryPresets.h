#pragma once

#include "hammond/ProductionParams.h"

#include <cstddef>
#include <span>
#include <string_view>

namespace hammond {

inline constexpr std::size_t kFactoryPresetCount = 42;

struct FactoryPreset {
    std::string_view name{};
    std::string_view category{};
    std::string_view description{};
    ProductionControls controls{};
};

[[nodiscard]] std::span<const FactoryPreset, kFactoryPresetCount> factory_presets() noexcept;

[[nodiscard]] bool factory_preset_by_index(std::size_t index, FactoryPreset& destination) noexcept;

} // namespace hammond
