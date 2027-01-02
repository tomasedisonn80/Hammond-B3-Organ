#include "RotaryView.h"

#include "hammond/ProductionParams.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <string>
#include <utility>

namespace hammond::ui {
namespace {

#include "RotaryArt.inc"

constexpr std::uint32_t id(ExtendedParamId p) noexcept { return static_cast<std::uint32_t>(p); }

// Where tools/ui3d/rotary.py put the microphones for each setting.
constexpr float kFocal = 2176.0F;
constexpr float kMicMiddle = 302.0F;     // Logical x between the two stands.
constexpr float kMicRise = 0.425F;       // Camera height above the swivel, metres.
constexpr float kAxis = -41.0F;          // Logical y of the camera's axis.
constexpr float kMicDepth = 2.5F;        // Camera distance the pictures were taken at.
constexpr float kMicDensity = 2.4F;      // Their pixels per logical pixel.
constexpr Rect kRoom{0.0F, kHeaderHeight, 592.0F, static_cast<float>(kCanvasHeight) - kHeaderHeight}; // Left of the rack.
constexpr float spread_offset(float spread) noexcept { return 46.0F + 164.0F * spread; }
constexpr float distance_depth(float distance) noexcept { return 2.95F - 0.80F * distance; }

// The horn looks the same after half a turn, the drum only after a whole one.
constexpr double kHornFramesPerTurn = 2.0 * kHorn.frames;
constexpr double kDrumFramesPerTurn = kDrum.frames;

// How the plate shows them, in turns (see rest() in tools/ui3d/rotary.py).
constexpr std::array<double, 2> kParked{35.0 / 360.0, 20.0 / 360.0};

// The engine counts both angles from the front of the cabinet towards the left
// microphone, which seen from above is clockwise; the pictures were taken turning
// the other way. At their zero the horns lie across the cabinet and the drum
// opens to the front. The engine's drum angle runs backwards.
[[nodiscard]] double horn_turns(const RotorTelemetry& heard) noexcept { return -0.25 - heard.horn_angle_turns; }
[[nodiscard]] double drum_turns(const RotorTelemetry& heard) noexcept { return -heard.drum_angle_turns; }

// 0 VU stands for -9 dBFS peaks; the scale ends 3 dB above it.
constexpr float kNeedlePerPeak = 1.995F;
constexpr float kNeedleEnd = 1.06F;
constexpr float kNeedleRate = 13.5F;    // Radians per second.
constexpr float kNeedleDamping = 0.81F;

constexpr std::array<const Layer*, 2> kNeedles{&kNeedleVuLeft, &kNeedleVuRight};

[[nodiscard]] int needle_frame(float at) noexcept {
    const int last = kNeedleVuLeft.frames - 1;
    return std::clamp(static_cast<int>(std::lround(at / kNeedleEnd * static_cast<float>(last))), 0, last);
}

} // namespace

RotaryView::RotaryView(EditorModel& model, Lettering& lettering)
    : PartsScreen(model, lettering, "rotary.plate",
                  {{id(ExtendedParamId::OutputGainDb), "rotary.knob.gain", kKnobGain, Grip::Dial},
                   {id(ExtendedParamId::EqLowDb), "rotary.knob.eq_low", kKnobEqLow, Grip::Dial},
                   {id(ExtendedParamId::EqMidDb), "rotary.knob.eq_mid", kKnobEqMid, Grip::Dial},
                   {id(ExtendedParamId::EqHighDb), "rotary.knob.eq_high", kKnobEqHigh, Grip::Dial},
                   {id(ExtendedParamId::SpringReverbMix), "rotary.knob.spring_mix", kKnobSpringMix, Grip::Dial},
                   {id(ExtendedParamId::SpringReverbDecay), "rotary.knob.spring_decay", kKnobSpringDecay, Grip::Dial},
                   {id(ExtendedParamId::RoomReverbMix), "rotary.knob.room_mix", kKnobRoomMix, Grip::Dial},
                   {id(ExtendedParamId::RoomReverbSize), "rotary.knob.room_size", kKnobRoomSize, Grip::Dial},
                   {id(ExtendedParamId::LeslieMicDistance), "rotary.knob.mic_distance", kKnobMicDistance, Grip::Dial},
                   {id(ExtendedParamId::LeslieMicSpread), "rotary.knob.mic_spread", kKnobMicSpread, Grip::Dial},
                   {id(ExtendedParamId::LeslieAmpDrive), "rotary.knob.drive", kKnobDrive, Grip::Dial},
                   {id(ExtendedParamId::LeslieHornDrumBalance), "rotary.knob.balance", kKnobBalance, Grip::Dial},
                   {id(ExtendedParamId::LeslieRiseTime), "rotary.knob.rise", kKnobRise, Grip::Dial},
                   {id(ExtendedParamId::LeslieFallTime), "rotary.knob.fall", kKnobFall, Grip::Dial},
                   {id(ExtendedParamId::LimiterEnabled), "rotary.toggle.limiter", kToggleLimiter, Grip::Switch, 10.0F},
                   {id(ExtendedParamId::EqEnabled), "rotary.toggle.eq", kToggleEq, Grip::Switch, 10.0F},
                   {id(ExtendedParamId::SpringReverbEnabled), "rotary.toggle.spring", kToggleSpring, Grip::Switch, 10.0F},
                   {id(ExtendedParamId::RoomReverbEnabled), "rotary.toggle.room", kToggleRoom, Grip::Switch, 10.0F},
                   {id(ExtendedParamId::LeslieEnabled), "rotary.toggle.cabinet", kToggleCabinet, Grip::Switch, 10.0F},
                   {id(ExtendedParamId::LeslieModel), "rotary.toggle.model", kToggleModel, Grip::Switch, 10.0F},
                   {id(ExtendedParamId::LeslieSpeed), "rotary.lever", kLever, Grip::Throw, 33.0F}}) {}

std::unique_ptr<RotaryView::Reels> RotaryView::read_reels(Canvas canvas) {
    auto reels = std::make_unique<Reels>();
    reels->canvas = canvas;
    const auto read = [&](std::size_t r, std::string_view still, std::string_view swept, const Layer& layer) {
        auto other = std::async(std::launch::async, load_art, swept);
        const auto sharp = load_art(still);
        const auto smeared = other.get();
        if (sharp && smeared) reels->rotors[r].fit(*sharp, *smeared, layer, canvas);
    };
    auto drum = std::async(std::launch::async, [&] { read(1, "rotary.drum", "rotary.drum.swept", kDrum); });
    read(0, "rotary.horn", "rotary.horn.swept", kHorn);
    drum.get();
    return reels;
}

void RotaryView::prepare() {
    for (Sheet& sheet : meters_) sheet.fit(canvas_);
    if (canvas_ != placed_canvas_) placed_spread_ = -1.0F;
}

// The reels are read in the background once the page is up. Until they come, and
// again while the window is dragged to another size, the rotors stand as they do
// on the plate.
void RotaryView::fetch_reels() {
    if (reels_ && reels_->canvas == canvas_) return;
    if (!coming_.valid()) {
        coming_ = std::async(std::launch::async, read_reels, canvas_);
    } else if (coming_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const bool first = !reels_;
        reels_ = coming_.get();
        for (std::size_t r = 0; r < 2; ++r) {
            rotors_[r].fresh = true;
            if (first) stand(r, kParked[r]); // They set off from where they were seen to stand.
        }
    }
}

void RotaryView::stand(std::size_t r, double turns) {
    Rotor& rotor = rotors_[r];
    rotor.turns = turns;
    rotor.to = turns * (r == 0 ? kHornFramesPerTurn : kDrumFramesPerTurn);
    rotor.from = rotor.to;
}

void RotaryView::settle() {
    const auto& heard = model_.live.rotor;
    for (std::size_t r = 0; r < 2; ++r) {
        rotors_[r].hz = 0.0;
        stand(r, r == 0 ? horn_turns(heard) : drum_turns(heard));
        needles_[r].at = std::clamp((r == 0 ? heard.peak_left : heard.peak_right) * kNeedlePerPeak, 0.0F, kNeedleEnd);
        needles_[r].speed = 0.0F;
        needle_frames_[r] = needle_frame(needles_[r].at);
    }
    spread_ = static_cast<float>(model_.norm(id(ExtendedParamId::LeslieMicSpread)));
    distance_ = static_cast<float>(model_.norm(id(ExtendedParamId::LeslieMicDistance)));
    place_mics();
}

// --------------------------------------------------------------------- motion
bool RotaryView::turn(Rotor& rotor, double target_hz, double heard_turns, bool heard, double frames_per_turn, double seconds) {
    if (heard) {
        rotor.hz = target_hz;
    } else { // No motor, only the drag of the belt and the air.
        rotor.hz *= std::exp(-seconds / 1.5);
        if (std::fabs(rotor.hz) < 0.03) rotor.hz = 0.0;
    }
    double swept = rotor.hz * seconds;
    if (heard) { // Lean towards the angle in the sound, too gently to be seen as a jump.
        double behind = heard_turns - (rotor.turns + swept);
        behind -= std::round(behind);
        const double slack = std::fabs(rotor.hz) * seconds * 0.5;
        swept += std::clamp(behind * 0.1, -slack, slack);
    }
    if (swept == 0.0 && rotor.from == rotor.to) return std::exchange(rotor.fresh, false);
    rotor.turns += swept;
    rotor.turns -= std::floor(rotor.turns);
    // The shutter stays open from one picture to the next.
    rotor.to = rotor.turns * frames_per_turn;
    rotor.from = rotor.to - swept * frames_per_turn;
    return true;
}

void RotaryView::advance(float seconds, Patches& dirty) {
    fetch_reels();
    const LiveTelemetry& live = model_.live;
    const bool news = live.blocks != last_blocks_ || live.rotor.horn_angle_turns != last_angle_;
    last_blocks_ = live.blocks;
    last_angle_ = live.rotor.horn_angle_turns;
    silence_ = news ? 0.0F : silence_ + seconds;
    const bool sounding = silence_ < 0.2F;
    const bool heard = sounding && live.rotor.leslie_active; // Switched out, the motors lose their supply.
    if (turn(rotors_[0], -live.rotor.horn_hz, horn_turns(live.rotor), heard, kHornFramesPerTurn, seconds)) dirty.add(art_box(kHorn.region));
    if (turn(rotors_[1], live.rotor.drum_hz, drum_turns(live.rotor), heard, kDrumFramesPerTurn, seconds)) dirty.add(art_box(kDrum.region));

    for (std::size_t m = 0; m < 2; ++m) {
        Needle& needle = needles_[m];
        const float peak = sounding ? (m == 0 ? live.rotor.peak_left : live.rotor.peak_right) : 0.0F;
        const float pull = std::min(peak * kNeedlePerPeak, kNeedleEnd);
        for (float left = seconds; left > 0.0F;) {
            const float step = std::min(left, 0.004F);
            left -= step;
            needle.speed += ((pull - needle.at) * kNeedleRate - 2.0F * kNeedleDamping * needle.speed) * kNeedleRate * step;
            needle.at += needle.speed * step;
            if (needle.at < 0.0F || needle.at > kNeedleEnd) { // Against a stop.
                needle.at = std::clamp(needle.at, 0.0F, kNeedleEnd);
                needle.speed = 0.0F;
            }
        }
        const int frame = needle_frame(needle.at);
        if (frame != needle_frames_[m]) dirty.add(art_box(kNeedles[m]->region));
        needle_frames_[m] = frame;
    }

    const auto spread = static_cast<float>(model_.norm(id(ExtendedParamId::LeslieMicSpread)));
    const auto distance = static_cast<float>(model_.norm(id(ExtendedParamId::LeslieMicDistance)));
    const float step = held_extra() != kNone ? 1.0F : 4.0F * seconds;
    approach(spread_, spread, step);
    approach(distance_, distance, step);
    if (spread_ != placed_spread_ || distance_ != placed_distance_) {
        for (std::size_t side = 0; side < 2; ++side) dirty.add(mic_box(side));
        place_mics();
        for (std::size_t side = 0; side < 2; ++side) dirty.add(mic_box(side));
    }
    if (held_extra() != kNone && dragged_ != 0U) tag_mic(static_cast<std::size_t>(held_extra()), dragged_);
    if (pointed_ != kNone) { // Linger over a rotor and it tells its speed.
        pointed_for_ += seconds;
        if (pointed_for_ > 0.35F) {
            const Rotor& rotor = rotors_[static_cast<std::size_t>(pointed_)];
            const int rpm = static_cast<int>(std::lround(std::fabs(rotor.hz) * 60.0));
            show_tag(std::to_string(rpm) + " RPM", pointed_ == 0 ? kHorn.region : kDrum.region, 0.2F);
        }
    }
}

// Hung over the microphone it is about.
void RotaryView::tag_mic(std::size_t side, std::uint32_t parameter) {
    const Box b = mics_[side].body.box();
    const auto art = [this](int v, int origin) {
        return static_cast<int>(std::lround(static_cast<float>(v - origin) / canvas_.scale * kArtScale));
    };
    show_tag(reading(parameter, model_.norm(parameter)),
             {art(b.x0, canvas_.x), art(b.y0, canvas_.y), art(b.x1, canvas_.x), art(b.y1, canvas_.y)});
}

// ---------------------------------------------------------------- composition
void RotaryView::place_mics() {
    placed_spread_ = spread_;
    placed_distance_ = distance_;
    placed_canvas_ = canvas_;
    if (!mic_art_) mic_art_ = load_art("rotary.mics");
    if (!mic_art_) return;
    const float depth = distance_depth(distance_);
    // Nearer the camera than in its picture, a microphone is larger by this much.
    const float scale = canvas_.scale * kArtScale * kMicDepth / (depth * kMicDensity);
    const float y = kAxis + kFocal * kMicRise / depth;
    const auto turned = static_cast<std::size_t>(std::lround(spread_ * static_cast<float>(kMics[0].size() - 1)));
    for (std::size_t side = 0; side < 2; ++side) {
        Mic& mic = mics_[side];
        mic.x = kMicMiddle + (side == 0 ? -1.0F : 1.0F) * spread_offset(spread_);
        mic.y = y;
        const auto fit = [&](const Cut& c) {
            const float to_art = kArtScale / scale;
            Sprite s = fit_art(*mic_art_, {c.u, c.v, c.u + c.w, c.v + c.h}, mic.x * canvas_.scale * to_art + static_cast<float>(c.x),
                               mic.y * canvas_.scale * to_art + static_cast<float>(c.y), scale);
            s.x += canvas_.x;
            s.y += canvas_.y;
            return s;
        };
        mic.body = fit(kMics[side][turned]);
        mic.pole = fit(kPoles[side][0]);
    }
}

Box RotaryView::mic_box(std::size_t side) const noexcept {
    return mics_[side].body.box().joined(mics_[side].pole.box()).clipped(canvas_.box(kRoom));
}

void RotaryView::draw_under(SoftwareSurface& surface, Box clip) {
    for (std::size_t r = 0; r < 2 && reels_ && reels_->canvas == canvas_; ++r) {
        reels_->rotors[r].draw(surface, clip, rotors_[r].from, rotors_[r].to);
    }
    for (std::size_t m = 0; m < 2; ++m) {
        const Layer& needle = *kNeedles[m];
        if (art_box(needle.region).clipped(clip).empty()) continue;
        const int f = needle_frames_[m];
        draw_sprite(surface, meters_[m].get(static_cast<std::size_t>(f), needle, f, needle.region), clip);
    }
}

void RotaryView::draw_over(SoftwareSurface& surface, Box clip) {
    clip = clip.clipped(canvas_.box(kRoom));
    for (const Mic& mic : mics_) {
        draw_sprite(surface, mic.pole, clip);
        draw_sprite(surface, mic.body, clip);
    }
}

// -------------------------------------------------------------------- playing
int RotaryView::find_extra(float x, float y) {
    if (x >= kRoom.w) return kNone;
    const int sx = canvas_.x + static_cast<int>(x * canvas_.scale);
    const int sy = canvas_.y + static_cast<int>(y * canvas_.scale);
    const int reach = std::max(1, static_cast<int>(4.0F * canvas_.scale)); // Thin clips and stands are hard to hit.
    for (const std::size_t side : {std::size_t{1}, std::size_t{0}}) {
        for (const Sprite* s : {&mics_[side].body, &mics_[side].pole}) {
            for (int dx = -reach; dx <= reach; dx += reach) {
                const int px = sx + dx - s->x;
                const int py = sy - s->y;
                if (!s->empty() && px >= 0 && py >= 0 && px < s->image.width && py < s->image.height && s->image.at(px, py)[3] > 127) {
                    return static_cast<int>(side);
                }
            }
        }
    }
    return kNone;
}

void RotaryView::grab_extra(int extra, float x, float y) {
    const Mic& mic = mics_[static_cast<std::size_t>(extra)];
    dragged_ = 0;
    grab_x_ = x;
    grab_y_ = y;
    grab_dx_ = mic.x - x;
    grab_dy_ = mic.y - y;
}

void RotaryView::drag_extra(int extra, float x, float y) {
    if (dragged_ == 0U) { // The first few pixels say which way the stand is being moved.
        if (std::hypot(x - grab_x_, y - grab_y_) < 3.0F) return;
        dragged_ = std::fabs(x - grab_x_) >= std::fabs(y - grab_y_) ? id(ExtendedParamId::LeslieMicSpread)
                                                                     : id(ExtendedParamId::LeslieMicDistance);
        model_.begin(dragged_);
    }
    if (dragged_ == id(ExtendedParamId::LeslieMicSpread)) {
        const float out = (x + grab_dx_ - kMicMiddle) * (extra == LeftMic ? -1.0F : 1.0F);
        model_.change(dragged_, static_cast<double>((out - spread_offset(0.0F)) / (spread_offset(1.0F) - spread_offset(0.0F))));
    } else {
        const float depth = kFocal * kMicRise / std::max(1.0F, y + grab_dy_ - kAxis);
        model_.change(dragged_, static_cast<double>((distance_depth(0.0F) - depth) / (distance_depth(0.0F) - distance_depth(1.0F))));
    }
}

void RotaryView::drop_extra(int) {
    if (dragged_ != 0U) model_.end(dragged_);
    dragged_ = 0;
}

void RotaryView::roll_extra(int extra, int by) {
    const std::uint32_t p = id(ExtendedParamId::LeslieMicDistance);
    model_.set(p, model_.norm(p) + by * 0.04);
    tag_mic(static_cast<std::size_t>(extra), p);
}

void RotaryView::hover(float x, float y) {
    const auto inside = [&](const Box& b) {
        return x * kArtScale >= static_cast<float>(b.x0) && x * kArtScale < static_cast<float>(b.x1) &&
               y * kArtScale >= static_cast<float>(b.y0) && y * kArtScale < static_cast<float>(b.y1);
    };
    const int over = inside(kHorn.region) ? 0 : inside(kDrum.region) ? 1 : kNone;
    if (over != pointed_) pointed_for_ = 0.0F;
    pointed_ = over;
}

} // namespace hammond::ui
