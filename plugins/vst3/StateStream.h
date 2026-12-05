#pragma once

#include "hammond/ControlState.h"
#include "hammond/ProductionParams.h"
#include "pluginterfaces/base/ibstream.h"

namespace hammond::vst3 {

// Serialized UI/control-thread use only.
[[nodiscard]] Steinberg::tresult read_control_state(
    Steinberg::IBStream* stream, ControlSnapshot& destination) noexcept;

[[nodiscard]] Steinberg::tresult write_control_state(
    Steinberg::IBStream* stream, const ControlSnapshot& snapshot) noexcept;

// Additive B3CONTROLS5 stream I/O (accepts B3CONTROLS1-5 on read, writes B3CONTROLS5).
[[nodiscard]] Steinberg::tresult read_production_state(
    Steinberg::IBStream* stream, ProductionControls& destination) noexcept;

[[nodiscard]] Steinberg::tresult write_production_state(
    Steinberg::IBStream* stream, const ProductionControls& controls) noexcept;

} // namespace hammond::vst3
