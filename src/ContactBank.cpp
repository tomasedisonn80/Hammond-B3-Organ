#include "hammond/ContactBank.h"

#include <algorithm>
#include <cmath>

namespace hammond {
namespace {

[[nodiscard]] bool valid_duration(double seconds) noexcept {
    return std::isfinite(seconds) && seconds >= kMinContactTravelSeconds &&
           seconds <= kMaxContactTravelSeconds;
}

[[nodiscard]] bool valid_acceleration(double value) noexcept {
    return std::isfinite(value) && value >= 0.0 && value < 1.0;
}

} // namespace

ContactProfile make_ideal_contact_profile() noexcept {
    return ContactProfile{};
}

ContactProfile make_nominal_contact_profile() noexcept {
    ContactProfile profile;
    profile.mode = ContactMode::LinearTravel;
    return profile;
}

ContactProfile make_vintage_contact_profile() noexcept {
    ContactProfile profile;
    profile.mode = ContactMode::LinearTravel;
    auto splitmix = [](std::uint64_t& state) noexcept -> double {
        state += std::uint64_t{0x9e3779b97f4a7c15ULL};
        std::uint64_t z = state;
        z = (z ^ (z >> 30U)) * std::uint64_t{0xbf58476d1ce4e5b9ULL};
        z = (z ^ (z >> 27U)) * std::uint64_t{0x94d049bb133111ebULL};
        z = z ^ (z >> 31U);
        return static_cast<double>(z >> 11U) * 0x1.0p-53; // [0, 1)
    };
    // Authentic vintage B-3 comb wear: each of the 122 keys has unique
    // non-monotonic 9-contact vertical heights across ~2.5-6.5 ms travel.
    for (std::size_t manual = 0; manual < kManualCount; ++manual) {
        for (std::size_t key = 0; key < kManualKeyCount; ++key) {
            std::uint64_t rng = 0x517cc1b727220a95ULL ^
                (static_cast<std::uint64_t>(manual + 1) * 0x9e3779b97f4a7c15ULL) ^
                (static_cast<std::uint64_t>(key + 17) * 0xbf58476d1ce4e5b9ULL);
            auto& kp = profile.keys[manual][key];
            kp.press_seconds = 0.0038 + 0.0014 * splitmix(rng);   // 3.8..5.2 ms nominal
            kp.release_seconds = 0.0058 + 0.0022 * splitmix(rng); // 5.8..8.0 ms nominal
            // Each key's spring and pivot friction shape how it moves.
            kp.press_acceleration = 0.15 + 0.30 * splitmix(rng);
            kp.release_acceleration = 0.30 + 0.40 * splitmix(rng);
            const double wear = key_contact_wear(static_cast<Manual>(manual), key);
            // Deterministic permutation of 9 height slots with organic micro-jitter.
            std::array<std::size_t, kDrawbarCount> order{0, 1, 2, 3, 4, 5, 6, 7, 8};
            for (std::size_t i = kDrawbarCount - 1; i > 0; --i) {
                const auto j = static_cast<std::size_t>(splitmix(rng) * static_cast<double>(i + 1));
                std::swap(order[i], order[std::min(j, i)]);
            }
            for (std::size_t c = 0; c < kDrawbarCount; ++c) {
                const double slot = static_cast<double>(order[c]);
                // Bent wires leave uneven gaps: some pairs close almost
                // together, and wear widens both the scatter and the drag.
                const double jitter = (splitmix(rng) - 0.5) * (0.07 + 0.09 * wear);
                const double on = std::clamp(0.11 + slot * 0.095 + jitter, 0.07, 0.94);
                const double hyst = 0.035 + 0.025 * splitmix(rng) + 0.02 * wear;
                const double off = std::clamp(on - hyst, 0.02, on - 0.015);
                kp.on_thresholds[c] = on;
                kp.off_thresholds[c] = off;
            }
        }
    }
    return profile;
}

double key_contact_wear(Manual manual, std::size_t key_index) noexcept {
    // Keys around the middle of each manual have been played far more than the
    // ends; on top of that every key has aged differently.
    const double centre = manual == Manual::Upper ? 34.0 : 24.0;
    const double distance = (static_cast<double>(key_index) - centre) / 16.0;
    const double played = 1.0 / (1.0 + distance * distance);
    std::uint32_t hash = static_cast<std::uint32_t>(manual) * 61U +
                         static_cast<std::uint32_t>(key_index);
    hash = (hash ^ 0x27d4eb2fU) * 0x9e3779b1U;
    hash ^= hash >> 15U;
    hash *= 0x85ebca6bU;
    const double own = static_cast<double>(hash >> 24U) / 255.0;
    return 0.55 * played + 0.45 * own;
}

bool is_valid_contact_profile(const ContactProfile& profile) noexcept {
    if (!is_valid_contact_mode(profile.mode)) {
        return false;
    }
    for (const auto& manual : profile.keys) {
        for (const auto& key : manual) {
            if (!valid_duration(key.press_seconds) || !valid_duration(key.release_seconds) ||
                !valid_acceleration(key.press_acceleration) ||
                !valid_acceleration(key.release_acceleration)) {
                return false;
            }
            for (std::size_t contact = 0; contact < kDrawbarCount; ++contact) {
                const double on = key.on_thresholds[contact];
                const double off = key.off_thresholds[contact];
                if (!std::isfinite(on) || !std::isfinite(off) || off < 0.0 ||
                    off >= on || on > 1.0) {
                    return false;
                }
            }
        }
    }
    return true;
}

Status ContactBank::prepare(const ContactProfile& profile, double sample_rate) noexcept {
    if (!is_supported_sample_rate(sample_rate)) {
        return Status::InvalidSpec;
    }
    if (!is_valid_contact_profile(profile)) {
        return Status::InvalidProfile;
    }

    std::array<std::array<Key, kManualKeyCount>, kManualCount> candidate{};
    for (std::size_t manual = 0; manual < kManualCount; ++manual) {
        for (std::size_t key = 0; key < kManualKeyCount; ++key) {
            auto& prepared = candidate[manual][key];
            prepared.profile = profile.keys[manual][key];
            prepared.press_step = 1.0 / (sample_rate * prepared.profile.press_seconds);
            prepared.active_press_step = prepared.press_step;
            prepared.release_step = 1.0 / (sample_rate * prepared.profile.release_seconds);
        }
    }
    keys_ = candidate;
    sample_rate_ = sample_rate;
    moving_keys_ = 0;
    mode_ = profile.mode;
    prepared_ = true;
    return Status::Ok;
}

Status ContactBank::reconfigure_sample_rate(double sample_rate) noexcept {
    if (!prepared_) {
        return Status::NotPrepared;
    }
    if (!is_supported_sample_rate(sample_rate)) {
        return Status::InvalidSpec;
    }
    if (sample_rate == sample_rate_) {
        return Status::Ok;
    }

    // Keep candidate coefficients and rebased segment histories local until
    // every owned key has validated. No contact is resolved at this boundary:
    // rate changes supply no elapsed time and must preserve hysteresis exactly.
    auto candidate = keys_;
    for (auto& manual : candidate) {
        for (auto& key : manual) {
            if (!valid_duration(key.profile.press_seconds) ||
                !valid_duration(key.profile.release_seconds)) {
                return Status::InvalidProfile;
            }
            const double press_step = 1.0 / (sample_rate * key.profile.press_seconds);
            const double release_step = 1.0 / (sample_rate * key.profile.release_seconds);
            if (!std::isfinite(press_step) || press_step <= 0.0 ||
                !std::isfinite(release_step) || release_step <= 0.0) {
                return Status::InvalidProfile;
            }
            const double scale = key.press_step > 0.0 ? (key.active_press_step / key.press_step) : 1.0;
            key.press_step = press_step;
            key.active_press_step = press_step * scale;
            key.release_step = release_step;
            if (key.state.position != key.state.target) {
                key.travel_origin = key.state.position;
                key.travel_frames = 0;
            }
        }
    }
    keys_ = candidate;
    sample_rate_ = sample_rate;
    return Status::Ok;
}

bool ContactBank::set_key_target(Manual manual, std::uint32_t midi_note, bool down) noexcept {
    return set_position_target(manual, midi_note, down ? 1.0 : 0.0);
}

bool ContactBank::set_key_target_with_velocity(Manual manual, std::uint32_t midi_note,
                                               bool down, std::uint8_t velocity) noexcept {
    Key* key = checked_key(manual, midi_note);
    if (key == nullptr) {
        return false;
    }
    if (down && mode_ == ContactMode::LinearTravel && velocity > 0) {
        const double norm_v = std::clamp(static_cast<double>(velocity) / 127.0, 0.0, 1.0);
        // Exponential, as finger speed is: a hard strike closes all nine wires
        // within a few milliseconds, a slow press spreads them audibly apart
        // (about 25 ms at the softest).
        const double speed_mult = 0.16 * std::pow(12.5, norm_v);
        key->active_press_step = key->press_step * speed_mult;
    } else if (down) {
        key->active_press_step = key->press_step;
    }
    return set_position_target(manual, midi_note, down ? 1.0 : 0.0);
}

bool ContactBank::set_position_target(Manual manual, std::uint32_t midi_note,
                                      double target) noexcept {
    if (!std::isfinite(target) || target < 0.0 || target > 1.0 ||
        (mode_ == ContactMode::Ideal && target != 0.0 && target != 1.0)) {
        return false;
    }
    Key* key = checked_key(manual, midi_note);
    if (key == nullptr) {
        return false;
    }
    target = target == 0.0 ? 0.0 : target;
    if (key->state.target == target) {
        return true;
    }
    const bool was_moving = (key->state.position != key->state.target);
    key->state.target = target;
    key->travel_origin = key->state.position;
    key->travel_frames = 0;
    if (mode_ == ContactMode::Ideal) {
        key->state.position = target;
        key->state.closed.fill(target != 0.0);
    }
    const bool is_moving = (key->state.position != key->state.target);
    if (!was_moving && is_moving) {
        ++moving_keys_;
    } else if (was_moving && !is_moving && moving_keys_ > 0U) {
        --moving_keys_;
    }
    return true;
}

bool ContactBank::panic_manual(Manual manual) noexcept {
    if (!prepared_ || !is_valid_manual(manual)) {
        return false;
    }
    for (auto& key : keys_[static_cast<std::size_t>(manual)]) {
        if (key.state.position != key.state.target && moving_keys_ > 0U) {
            --moving_keys_;
        }
        key.state = ContactKeySnapshot{};
        key.active_press_step = key.press_step;
        key.travel_origin = 0.0;
        key.travel_frames = 0;
    }
    return true;
}

bool ContactBank::advance_frame() noexcept {
    std::size_t ignored = 0;
    return advance_frame_transitions(nullptr, 0, ignored);
}

bool ContactBank::advance_frame_transitions(
    ContactTransition* out_transitions,
    std::size_t capacity,
    std::size_t& out_count) noexcept {
    out_count = 0;
    if (!prepared_ || mode_ == ContactMode::Ideal || moving_keys_ == 0U) {
        return false;
    }
    bool changed = false;
    for (std::size_t manual_idx = 0; manual_idx < kManualCount; ++manual_idx) {
        const auto manual = static_cast<Manual>(manual_idx);
        auto& manual_keys = keys_[manual_idx];
        for (std::size_t key_idx = 0; key_idx < kManualKeyCount; ++key_idx) {
            auto& key = manual_keys[key_idx];
            if (key.state.position == key.state.target) {
                continue;
            }
            ++key.travel_frames;
            const double elapsed_frames = static_cast<double>(key.travel_frames);
            const bool pressing = key.state.target > key.travel_origin;
            const double step = !pressing ? key.release_step
                : (key.active_press_step > 0.0 ? key.active_press_step : key.press_step);
            const double accel = pressing ? key.profile.press_acceleration
                                          : key.profile.release_acceleration;
            // Fraction of a full stroke: linear when accel is zero.
            const double stroke = elapsed_frames * step;
            const double travelled = stroke * (1.0 - accel + accel * stroke);
            key.state.position = pressing
                ? std::min(key.state.target, key.travel_origin + travelled)
                : std::max(key.state.target, key.travel_origin - travelled);
            if (key.state.position == key.state.target && moving_keys_ > 0U) {
                --moving_keys_;
            }
            const double nominal = pressing ? key.press_step : key.release_step;
            const float speed = nominal > 0.0
                ? static_cast<float>(step / nominal * (1.0 - accel + 2.0 * accel * stroke))
                : 1.0F;
            for (std::size_t contact = 0; contact < kDrawbarCount; ++contact) {
                const bool previous = key.state.closed[contact];
                if (previous) {
                    if (key.state.position <= key.profile.off_thresholds[contact]) {
                        key.state.closed[contact] = false;
                    }
                } else if (key.state.position >= key.profile.on_thresholds[contact]) {
                    key.state.closed[contact] = true;
                }
                if (previous != key.state.closed[contact]) {
                    changed = true;
                    if (out_transitions != nullptr && out_count < capacity) {
                        out_transitions[out_count++] = ContactTransition{
                            manual,
                            static_cast<std::uint8_t>(key_idx),
                            static_cast<std::uint8_t>(contact),
                            key.state.closed[contact],
                            speed};
                    }
                }
            }
        }
    }
    return changed;
}

const ContactBank::Key* ContactBank::checked_key(Manual manual,
                                                std::uint32_t midi_note) const noexcept {
    std::size_t key = 0;
    if (!prepared_ || !is_valid_manual(manual) || !manual_midi_to_key_index(midi_note, key)) {
        return nullptr;
    }
    return &keys_[static_cast<std::size_t>(manual)][key];
}

ContactBank::Key* ContactBank::checked_key(Manual manual, std::uint32_t midi_note) noexcept {
    std::size_t key = 0;
    if (!prepared_ || !is_valid_manual(manual) || !manual_midi_to_key_index(midi_note, key)) {
        return nullptr;
    }
    return &keys_[static_cast<std::size_t>(manual)][key];
}

bool ContactBank::key_snapshot(Manual manual, std::uint32_t midi_note,
                                ContactKeySnapshot& destination) const noexcept {
    const Key* key = checked_key(manual, midi_note);
    if (key == nullptr) {
        return false;
    }
    destination = key->state;
    return true;
}

bool ContactBank::position(Manual manual, std::uint32_t midi_note,
                           double& destination) const noexcept {
    const Key* key = checked_key(manual, midi_note);
    if (key == nullptr) {
        return false;
    }
    destination = key->state.position;
    return true;
}

bool ContactBank::position_target(Manual manual, std::uint32_t midi_note,
                                  double& destination) const noexcept {
    const Key* key = checked_key(manual, midi_note);
    if (key == nullptr) {
        return false;
    }
    destination = key->state.target;
    return true;
}

bool ContactBank::key_target(Manual manual, std::uint32_t midi_note,
                             bool& destination) const noexcept {
    const Key* key = checked_key(manual, midi_note);
    if (key == nullptr) {
        return false;
    }
    destination = key->state.target > 0.0;
    return true;
}

bool ContactBank::contact_closed(Manual manual, std::uint32_t midi_note,
                                 std::size_t contact, bool& destination) const noexcept {
    const Key* key = checked_key(manual, midi_note);
    if (key == nullptr || contact >= kDrawbarCount) {
        return false;
    }
    destination = key->state.closed[contact];
    return true;
}

bool ContactBank::any_closed(Manual manual, std::size_t contact,
                             bool& destination) const noexcept {
    if (!prepared_ || !is_valid_manual(manual) || contact >= kDrawbarCount) {
        return false;
    }
    for (const auto& key : keys_[static_cast<std::size_t>(manual)]) {
        if (key.state.closed[contact]) {
            destination = true;
            return true;
        }
    }
    destination = false;
    return true;
}

} // namespace hammond
