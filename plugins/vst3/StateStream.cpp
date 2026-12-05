#include "StateStream.h"

#include "hammond/ControlStateIO.h"
#include "hammond/ProductionParams.h"

#include <array>
#include <cstddef>
#include <new>
#include <sstream>
#include <string>
#include <vector>

namespace hammond::vst3 {
namespace {

Steinberg::tresult read_all_bytes(
    Steinberg::IBStream* stream, std::size_t max_bytes, std::string& out) noexcept {
    if (stream == nullptr) return Steinberg::kInvalidArgument;
    try {
        std::vector<char> bytes(max_bytes + 1U);
        std::size_t size = 0;
        for (;;) {
            const auto requested = static_cast<Steinberg::int32>(bytes.size() - size);
            Steinberg::int32 received = 0;
            const auto result = stream->read(bytes.data() + size, requested, &received);
            if (received < 0 || received > requested) return Steinberg::kResultFalse;
            if (result != Steinberg::kResultOk &&
                !(result == Steinberg::kResultFalse && received == 0)) {
                return Steinberg::kResultFalse;
            }
            if (received == 0) break;
            size += static_cast<std::size_t>(received);
            if (size > max_bytes) return Steinberg::kResultFalse;
        }
        out.assign(bytes.data(), size);
        return Steinberg::kResultOk;
    } catch (const std::bad_alloc&) {
        return Steinberg::kOutOfMemory;
    } catch (...) {
        return Steinberg::kInternalError;
    }
}

Steinberg::tresult write_all_bytes(
    Steinberg::IBStream* stream, const std::string& bytes) {
    if (stream == nullptr) return Steinberg::kInvalidArgument;
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto requested = static_cast<Steinberg::int32>(bytes.size() - offset);
        Steinberg::int32 written = 0;
        const auto result = stream->write(const_cast<char*>(bytes.data() + offset), requested, &written);
        if (result != Steinberg::kResultOk || written <= 0 || written > requested) {
            return Steinberg::kResultFalse;
        }
        offset += static_cast<std::size_t>(written);
    }
    return Steinberg::kResultOk;
}

} // namespace

Steinberg::tresult read_control_state(
    Steinberg::IBStream* stream, ControlSnapshot& destination) noexcept {
    std::string raw;
    const auto status = read_all_bytes(stream, kMaxControlStateBytes, raw);
    if (status != Steinberg::kResultOk) return status;
    try {
        std::istringstream input{raw};
        std::string error;
        ControlSnapshot candidate{};
        if (!parse_controls(input, candidate, error)) return Steinberg::kResultFalse;
        destination = candidate;
        return Steinberg::kResultOk;
    } catch (const std::bad_alloc&) {
        return Steinberg::kOutOfMemory;
    } catch (...) {
        return Steinberg::kInternalError;
    }
}

Steinberg::tresult write_control_state(
    Steinberg::IBStream* stream, const ControlSnapshot& snapshot) noexcept {
    if (stream == nullptr) return Steinberg::kInvalidArgument;
    try {
        std::string bytes;
        std::string error;
        if (!serialize_controls(snapshot, bytes, error) ||
            bytes.size() > kMaxControlStateBytes) {
            return Steinberg::kResultFalse;
        }
        return write_all_bytes(stream, bytes);
    } catch (const std::bad_alloc&) {
        return Steinberg::kOutOfMemory;
    } catch (...) {
        return Steinberg::kInternalError;
    }
}

Steinberg::tresult read_production_state(
    Steinberg::IBStream* stream, ProductionControls& destination) noexcept {
    std::string raw;
    const auto status = read_all_bytes(stream, kMaxProductionControlStateBytes, raw);
    if (status != Steinberg::kResultOk) return status;
    try {
        std::istringstream input{raw};
        std::string error;
        ProductionControls candidate = destination;
        if (!parse_production_controls(input, candidate, error)) return Steinberg::kResultFalse;
        destination = candidate;
        return Steinberg::kResultOk;
    } catch (const std::bad_alloc&) {
        return Steinberg::kOutOfMemory;
    } catch (...) {
        return Steinberg::kInternalError;
    }
}

Steinberg::tresult write_production_state(
    Steinberg::IBStream* stream, const ProductionControls& controls) noexcept {
    if (stream == nullptr) return Steinberg::kInvalidArgument;
    try {
        std::string bytes;
        std::string error;
        if (!serialize_production_controls(controls, bytes, error) ||
            bytes.size() > kMaxProductionControlStateBytes) {
            return Steinberg::kResultFalse;
        }
        return write_all_bytes(stream, bytes);
    } catch (const std::bad_alloc&) {
        return Steinberg::kOutOfMemory;
    } catch (...) {
        return Steinberg::kInternalError;
    }
}

} // namespace hammond::vst3
