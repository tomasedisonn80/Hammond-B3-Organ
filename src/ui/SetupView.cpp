#include "SetupView.h"

#include "hammond/ProductionParams.h"

#include <algorithm>
#include <cmath>

namespace hammond::ui {
namespace {

#include "ServiceArt.inc"

constexpr std::uint32_t id(ExtendedParamId p) noexcept { return static_cast<std::uint32_t>(p); }

constexpr std::array<const Layer*, 3> kWheels{&kDigit0, &kDigit1, &kDigit2};
constexpr std::array<int, 3> kPlace{100, 10, 1};
constexpr int kLastSerial = 127;
constexpr int kFirstNote = 36;
constexpr float kLoopsPerSecond = 3.2F;  // Of the generator at speed.
constexpr Box kScale{1060, 1244, 1900, 1440}; // The key scale and the slot above it, on the artwork.

} // namespace

SetupView::SetupView(EditorModel& model, Lettering& lettering)
    : PartsScreen(model, lettering, "service.plate",
                  {{id(ExtendedParamId::LeakageLevel), "service.knob.leakage", kKnobLeakage, Grip::Dial},
                   {id(ExtendedParamId::Ageing), "service.knob.ageing", kKnobAgeing, Grip::Dial},
                   {id(ExtendedParamId::NoiseFloor), "service.knob.noise", kKnobNoise, Grip::Dial},
                   {id(ExtendedParamId::Ao28Drive), "service.knob.ao28_drive", kKnobAo28Drive, Grip::Dial},
                   {id(ExtendedParamId::KeyclickLevel), "service.knob.keyclick", kKnobKeyclick, Grip::Dial},
                   {id(ExtendedParamId::TapLoading), "service.knob.loading", kKnobLoading, Grip::Dial},
                   {id(ExtendedParamId::PedalSustain), "service.knob.pedal", kKnobPedal, Grip::Dial},
                   {id(ExtendedParamId::TonewheelModel), "service.knob.tonewheels", kKnobTonewheels, Grip::Stops, 24.0F},
                   {id(ExtendedParamId::Oversampling), "service.knob.oversampling", kKnobOversampling, Grip::Stops, 24.0F},
                   {id(ExtendedParamId::GeneratorRun), "service.toggle.run", kToggleRun, Grip::Switch, 16.0F},
                   {id(ExtendedParamId::Ao28Enabled), "service.toggle.ao28", kToggleAo28, Grip::Switch, 16.0F},
                   {id(ExtendedParamId::Ao28SwellContour), "service.toggle.contour", kToggleContour, Grip::Switch, 16.0F},
                   {id(ExtendedParamId::MidiSplitEnabled), "service.toggle.split", kToggleSplit, Grip::Switch, 16.0F},
                   {id(ExtendedParamId::DryBypassMode), "service.toggle.bypass", kToggleBypass, Grip::Switch, 16.0F}}) {}

void SetupView::prepare() {
    for (Sheet& sheet : wheels_) sheet.fit(canvas_);
    valves_.fit(canvas_);
    cursor_.fit(canvas_);
    if (canvas_ == fitted_ && !generator_.empty()) return;
    fitted_ = canvas_;
    if (const auto art = load_art("service.spin")) generator_.fit(*art, kSpin, canvas_);
}

void SetupView::rest() {
    for (Sheet& sheet : wheels_) sheet.rest();
    valves_.rest();
    cursor_.rest();
}

int SetupView::serial() const noexcept {
    return static_cast<int>(std::lround(model_.norm(id(ExtendedParamId::OrganSerial)) * kLastSerial));
}

int SetupView::split_note() const noexcept {
    const int steps = static_cast<int>(kNotes.size()) - 1;
    return std::clamp(static_cast<int>(std::lround(model_.norm(id(ExtendedParamId::MidiSplitNote)) * steps)), 0, steps);
}

// A lower wheel carries the next one round as it passes from 9 to 0.
std::array<int, 3> SetupView::wheel_frames() const noexcept {
    const float units = std::fmod(serial_, 10.0F);
    const float tens = std::floor(serial_ / 10.0F) + std::max(0.0F, units - 9.0F);
    const float hundreds = std::floor(serial_ / 100.0F) + std::max(0.0F, std::fmod(tens, 10.0F) - 9.0F);
    const auto frame = [](float digit, const Layer& wheel) {
        const int count = wheel.frames;
        return static_cast<int>(std::lround(std::fmod(digit, 10.0F) * static_cast<float>(count) / 10.0F)) % count;
    };
    return {frame(hundreds, kDigit0), frame(tens, kDigit1), frame(units, kDigit2)};
}

void SetupView::settle() {
    speed_ = model_.norm(id(ExtendedParamId::GeneratorRun)) >= 0.5 ? 1.0F : 0.0F;
    heat_ = model_.norm(id(ExtendedParamId::Ao28Enabled)) >= 0.5 ? 1.0F : 0.0F;
    arc_ = 0.0;
    serial_ = static_cast<float>(serial());
    wheel_frames_ = wheel_frames();
    cursor_x_ = kNotes[static_cast<std::size_t>(split_note())];
}

// --------------------------------------------------------------------- motion
void SetupView::advance(float seconds, Patches& dirty) {
    // The start motor takes a few seconds to bring the shaft up; it runs down slowly.
    const bool run = model_.norm(id(ExtendedParamId::GeneratorRun)) >= 0.5;
    approach(speed_, run ? 1.0F : 0.0F, seconds * (run ? 0.45F : 0.28F));
    const double swept = static_cast<double>(speed_ * kLoopsPerSecond * seconds) * kSpin.frames;
    if (swept > 0.0 || arc_ > 0.0) {
        turned_ = std::fmod(turned_ + swept, kSpin.frames);
        arc_ = swept > 0.0 ? std::max(swept, std::min(1.0, swept * 8.0)) : 0.0;
        dirty.add(generator_.box());
    }
    const float glow = heat_;
    const float goal = model_.norm(id(ExtendedParamId::Ao28Enabled)) >= 0.5 ? 1.0F : 0.0F;
    heat_ += (goal - heat_) * (1.0F - std::exp(-seconds / (goal > heat_ ? 1.3F : 0.7F)));
    if (std::fabs(goal - heat_) < 0.004F) heat_ = goal;
    if (std::lround(glow * 255.0F) != std::lround(heat_ * 255.0F)) dirty.add(art_box(kValves.region));

    const auto to = static_cast<float>(serial());
    approach(serial_, to, seconds * std::max(9.0F, std::fabs(to - serial_) * 6.0F));
    const auto frames = wheel_frames();
    for (std::size_t w = 0; w < frames.size(); ++w) {
        if (frames[w] != wheel_frames_[w]) dirty.add(art_box(kWheels[w]->region));
    }
    wheel_frames_ = frames;

    const Box before = cursor_sprite().box();
    if (approach(cursor_x_, kNotes[static_cast<std::size_t>(split_note())], seconds * 1600.0F)) {
        dirty.add(before);
        dirty.add(cursor_sprite().box());
    }
    if (held_extra() == Split) {
        const auto p = id(ExtendedParamId::MidiSplitNote);
        const int x = static_cast<int>(cursor_x_ * kArtScale);
        show_tag(reading(p, model_.norm(p)), {x - 20, kScale.y0, x + 20, kScale.y0 + 60});
    }
}

// ---------------------------------------------------------------- composition
Sprite SetupView::cursor_sprite() {
    Sprite s = cursor_.get(0, kCursor);
    s.x += static_cast<int>(std::lround(cursor_x_ * canvas_.scale));
    return s;
}

void SetupView::draw_under(SoftwareSurface& surface, Box clip) {
    generator_.draw(surface, clip, turned_ - arc_, turned_);
    if (heat_ < 1.0F) draw_sprite(surface, valves_.get(0, kValves, 0, kValves.region), clip, 1.0F - heat_);
    for (std::size_t w = 0; w < wheels_.size(); ++w) {
        const Layer& wheel = *kWheels[w];
        if (art_box(wheel.region).clipped(clip).empty()) continue;
        const int f = wheel_frames_[w];
        draw_sprite(surface, wheels_[w].get(static_cast<std::size_t>(f), wheel, f, wheel.region), clip);
    }
}

void SetupView::draw_over(SoftwareSurface& surface, Box clip) { draw_sprite(surface, cursor_sprite(), clip); }

// -------------------------------------------------------------------- playing
int SetupView::find_extra(float x, float y) {
    const auto inside = [&](const Box& b) {
        return x * kArtScale >= static_cast<float>(b.x0) && x * kArtScale < static_cast<float>(b.x1) &&
               y * kArtScale >= static_cast<float>(b.y0) && y * kArtScale < static_cast<float>(b.y1);
    };
    for (std::size_t w = 0; w < kWheels.size(); ++w) {
        if (inside(kWheels[w]->region)) return static_cast<int>(w);
    }
    return inside(kScale) ? static_cast<int>(Split) : kNone;
}

void SetupView::dial_serial(int to) {
    model_.change(id(ExtendedParamId::OrganSerial), static_cast<double>(std::clamp(to, 0, kLastSerial)) / kLastSerial);
}

void SetupView::grab_extra(int extra, float x, float y) {
    grab_x_ = x;
    grab_y_ = y;
    dragged_ = false;
    if (extra == Split) {
        model_.begin(id(ExtendedParamId::MidiSplitNote));
        drag_extra(extra, x, y);
    } else {
        grab_serial_ = serial();
        model_.begin(id(ExtendedParamId::OrganSerial));
    }
}

void SetupView::drag_extra(int extra, float x, float y) {
    if (extra == Split) {
        const auto nearest = std::min_element(kNotes.begin(), kNotes.end(), [&](float a, float b) { return std::fabs(a - x) < std::fabs(b - x); });
        const auto note = static_cast<int>(nearest - kNotes.begin());
        if (note != split_note()) model_.change(id(ExtendedParamId::MidiSplitNote), note / static_cast<double>(kNotes.size() - 1));
        return;
    }
    // Pushed up with a fingertip, a wheel brings the next number down.
    const int steps = static_cast<int>(std::lround((grab_y_ - y) / 14.0F));
    if (steps != 0) dragged_ = true;
    const int to = std::clamp(grab_serial_ + steps * kPlace[static_cast<std::size_t>(extra)], 0, kLastSerial);
    if (to != serial()) dial_serial(to);
}

void SetupView::drop_extra(int extra) {
    if (extra == Split) {
        model_.end(id(ExtendedParamId::MidiSplitNote));
        return;
    }
    if (!dragged_) { // A click above the middle counts up, below it down.
        const Box& r = kWheels[static_cast<std::size_t>(extra)]->region;
        const bool up = grab_y_ * kArtScale < static_cast<float>(r.y0 + r.y1) * 0.5F;
        dial_serial(serial() + (up ? 1 : -1) * kPlace[static_cast<std::size_t>(extra)]);
    }
    model_.end(id(ExtendedParamId::OrganSerial));
}

void SetupView::roll_extra(int extra, int by) {
    if (extra == Split) {
        const auto p = id(ExtendedParamId::MidiSplitNote);
        model_.set(p, model_.norm(p) + by / static_cast<double>(kNotes.size() - 1));
        const int x = static_cast<int>(kNotes[static_cast<std::size_t>(split_note())] * kArtScale);
        show_tag(reading(p, model_.norm(p)), {x - 20, kScale.y0, x + 20, kScale.y0 + 60});
        return;
    }
    const auto p = id(ExtendedParamId::OrganSerial);
    model_.begin(p);
    dial_serial(serial() + by * kPlace[static_cast<std::size_t>(extra)]);
    model_.end(p);
}

} // namespace hammond::ui
