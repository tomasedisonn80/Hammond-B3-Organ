#include "PartsScreen.h"

#include "hammond/ProductionParams.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <future>
#include <numbers>
#include <utility>

namespace hammond::ui {
namespace {

constexpr Box kPlate{0, 112, 2560, 1600}; // Below the header.
constexpr double kDragRange = 150.0;      // Logical pixels for a dial's whole turn.
constexpr float kIdle = 3.0F;             // Seconds of rest before artwork is let go.
constexpr auto kDoubleClick = std::chrono::milliseconds(350);

[[nodiscard]] int frame_of(float v) noexcept { return static_cast<int>(std::lround(v)); }

[[nodiscard]] float middle_x(const Box& b) noexcept { return static_cast<float>(b.x0 + b.x1) * 0.5F / kArtScale; }
[[nodiscard]] float middle_y(const Box& b) noexcept { return static_cast<float>(b.y0 + b.y1) * 0.5F / kArtScale; }

} // namespace

void Patches::add(Box b) {
    b = b.clipped(limit_);
    if (b.empty()) return;
    for (std::size_t i = 0; i < boxes_.size();) {
        if (boxes_[i].clipped(b).empty()) {
            ++i;
            continue;
        }
        b = b.joined(boxes_[i]);
        boxes_[i] = boxes_.back();
        boxes_.pop_back();
        i = 0;
    }
    boxes_.push_back(b);
}

PartsScreen::PartsScreen(EditorModel& model, Lettering& lettering, std::string_view plate, std::vector<Control> controls)
    : Screen(model, lettering), plate_(plate), controls_(std::move(controls)), poses_(controls_.size(), 0.0F),
      tag_("console.tag") {
    for (const Control& c : controls_) sheets_.emplace_back(c.art);
}

void PartsScreen::fit(const Canvas& canvas) {
    if (canvas != canvas_) {
        if (idle_ > kIdle || !opened_) read_artwork(); // Every control is about to be cut for the new size.
        opened_ = true;
        idle_ = 0.0F;
    }
    canvas_ = canvas;
    plate_.fit(canvas);
    tag_.fit(canvas);
    for (Sheet& sheet : sheets_) sheet.fit(canvas);
    if (tag_size_.empty()) {
        if (const auto art = load_art("console.tag")) tag_size_ = art->box();
    }
    prepare();
}

void PartsScreen::read_artwork() {
    constexpr std::size_t kHands = 4;
    std::array<std::future<void>, kHands> reading;
    for (std::size_t hand = 0; hand < kHands; ++hand) {
        reading[hand] = std::async(std::launch::async, [this, hand] {
            for (std::size_t i = hand; i < sheets_.size(); i += kHands) sheets_[i].load();
        });
    }
    plate_.load();
    for (auto& hand : reading) hand.get();
}

Box PartsScreen::art_box(const Box& b) const noexcept {
    return canvas_.box({static_cast<float>(b.x0) / kArtScale, static_cast<float>(b.y0) / kArtScale,
                        static_cast<float>(b.width()) / kArtScale, static_cast<float>(b.height()) / kArtScale});
}

bool PartsScreen::approach(float& at, float to, float step) noexcept {
    if (at == to) return false;
    at = std::fabs(to - at) <= step ? to : at + std::copysign(step, to - at);
    return true;
}

float PartsScreen::goal(std::size_t control) const noexcept {
    const Control& c = controls_[control];
    return static_cast<float>(model_.norm(c.id)) * static_cast<float>(c.strip.frames - 1);
}

// ---------------------------------------------------------------- composition
void PartsScreen::paint(SoftwareSurface& surface, Box clip) {
    clip = clip.clipped(whole(surface));
    if (clip.empty()) return;
    draw_sprite(surface, plate_.get(0, {kPlate, 1}, 0, kPlate), clip);
    draw_under(surface, clip);
    for (std::size_t i = 0; i < controls_.size(); ++i) {
        const Layer& strip = controls_[i].strip;
        if (art_box(strip.region).clipped(clip).empty()) continue;
        const int f = frame_of(poses_[i]);
        draw_sprite(surface, sheets_[i].get(static_cast<std::size_t>(f), strip, f, strip.region), clip);
    }
    draw_over(surface, clip);
    draw_tag(surface, clip);
}

void PartsScreen::render(SoftwareSurface& surface, const Canvas& canvas, bool now) {
    fit(canvas);
    if (now) {
        for (std::size_t i = 0; i < controls_.size(); ++i) poses_[i] = goal(i);
        tag_shown_ = 0.0F;
        tag_hold_ = 0.0F;
        settle();
    }
    tag_painted_ = tag_text_;
    tag_painted_box_ = tag_box();
    paint(surface, canvas.box({0.0F, kHeaderHeight, static_cast<float>(kCanvasWidth),
                               static_cast<float>(kCanvasHeight) - kHeaderHeight}));
}

Box PartsScreen::animate(SoftwareSurface& surface, const Canvas& canvas, double elapsed) {
    fit(canvas);
    const auto seconds = static_cast<float>(elapsed);
    const Box page = canvas.box({0.0F, kHeaderHeight, static_cast<float>(kCanvasWidth), static_cast<float>(kCanvasHeight) - kHeaderHeight});
    Patches dirty(page.clipped(whole(surface)));
    for (std::size_t i = 0; i < controls_.size(); ++i) {
        const Control& c = controls_[i];
        const int before = frame_of(poses_[i]);
        const float rate = c.grip == Grip::Dial ? 420.0F : c.grip == Grip::Switch ? 60.0F : 75.0F;
        approach(poses_[i], goal(i), rate * seconds);
        if (frame_of(poses_[i]) != before) {
            dirty.add(art_box(c.strip.region));
            idle_ = 0.0F;
        }
    }
    if (held_ != kNone || held_extra_ != kNone) idle_ = 0.0F;
    if (const float before = idle_; before <= kIdle && (idle_ += seconds) > kIdle) {
        for (Sheet& sheet : sheets_) sheet.rest();
        plate_.rest();
        rest();
    }
    if (held_ != kNone) tag_control(static_cast<std::size_t>(held_));
    advance(seconds, dirty);

    const bool keep = held_ != kNone || held_extra_ != kNone;
    if (!keep) tag_hold_ = std::max(0.0F, tag_hold_ - seconds);
    const float shown = tag_shown_;
    approach(tag_shown_, tag_hold_ > 0.0F ? 1.0F : 0.0F, (tag_hold_ > 0.0F ? 12.0F : 5.0F) * seconds);
    const Box at = tag_box();
    if (shown != tag_shown_ || (tag_shown_ > 0.0F && (tag_text_ != tag_painted_ || at.x0 != tag_painted_box_.x0 || at.y0 != tag_painted_box_.y0))) {
        dirty.add(tag_painted_box_);
        dirty.add(at);
        tag_painted_ = tag_text_;
        tag_painted_box_ = at;
    }
    Box all;
    for (const Box& b : dirty.boxes()) {
        paint(surface, b);
        all = all.joined(b);
    }
    return all;
}

// ---------------------------------------------------------------- value tag
std::string PartsScreen::reading(std::uint32_t id, double norm) {
    // Cabinet to capsule, and the angle between the pair, as src/dsp/LeslieCabinet.h takes them.
    if (id == static_cast<std::uint32_t>(ExtendedParamId::LeslieMicDistance)) {
        char feet[16]{};
        std::snprintf(feet, sizeof(feet), "%.1f FT", (0.28 + 1.22 * norm) / 0.3048);
        return feet;
    }
    if (id == static_cast<std::uint32_t>(ExtendedParamId::LeslieMicSpread)) {
        return std::to_string(static_cast<int>(std::lround(180.0 * norm))) + " DEG";
    }
    return format_extended_parameter(id, norm);
}

void PartsScreen::show_tag(std::string text, Box over, float seconds) {
    tag_text_ = std::move(text);
    tag_over_ = over;
    tag_hold_ = seconds;
}

void PartsScreen::tag_control(std::size_t control) {
    const Control& c = controls_[control];
    if (c.grip == Grip::Dial) show_tag(reading(c.id, model_.norm(c.id)), c.strip.region);
}

Box PartsScreen::tag_box() const noexcept {
    if (tag_text_.empty() || tag_size_.empty()) return {};
    const int w = tag_size_.width();
    const int h = tag_size_.height();
    const int x = std::clamp((tag_over_.x0 + tag_over_.x1) / 2 - w / 2, 8, kPlate.x1 - w - 8);
    int y = tag_over_.y0 - h - 4;
    if (y < kPlate.y0 + 8) y = tag_over_.y1 + 4; // No room under the lid.
    const Box corner = art_box({x, y, x + w, y + h});
    return corner;
}

void PartsScreen::draw_tag(SoftwareSurface& surface, Box clip) {
    const Box at = tag_box();
    if (tag_shown_ <= 0.0F || at.clipped(clip).empty()) return;
    Sprite tag = tag_.get(0, {tag_size_, 1}, 0, tag_size_);
    tag.x = at.x0;
    tag.y = at.y0;
    draw_sprite(surface, tag, clip, tag_shown_);
    const float k = canvas_.scale;
    lettering_.draw_centered(surface, tag_text_, static_cast<float>(at.x0 + at.x1) * 0.5F,
                             static_cast<float>(at.y0 + at.y1) * 0.5F + 2.8F * k, {7.5F * k, Lettering::Cut::Regular, 0.14F},
                             {214, 186, 128, static_cast<std::uint8_t>(tag_shown_ * 255.0F)}, clip,
                             static_cast<float>(at.width()) - 30.0F * k);
}

// -------------------------------------------------------------------- playing
int PartsScreen::find(float x, float y) const noexcept {
    for (std::size_t i = 0; i < controls_.size(); ++i) {
        const Control& c = controls_[i];
        const Box& r = c.strip.region;
        if (c.grip == Grip::Dial) {
            const float radius = static_cast<float>(std::min(r.width(), r.height())) * 0.5F / kArtScale;
            if (std::hypot(x - middle_x(r), y - middle_y(r)) <= radius) return static_cast<int>(i);
        } else if (x >= static_cast<float>(r.x0) / kArtScale - c.room && x < static_cast<float>(r.x1) / kArtScale + c.room &&
                   y >= static_cast<float>(r.y0) / kArtScale - c.room && y < static_cast<float>(r.y1) / kArtScale + c.room) {
            return static_cast<int>(i);
        }
    }
    return kNone;
}

void PartsScreen::turn_stop(std::size_t control, int by, bool wrap) {
    const std::uint32_t id = controls_[control].id;
    const int now = static_cast<int>(std::lround(model_.norm(id) * 2.0));
    const int next = wrap ? ((now + by) % 3 + 3) % 3 : std::clamp(now + by, 0, 2);
    if (next != now) model_.set(id, next / 2.0);
}

void PartsScreen::pointer_down(float x, float y) {
    pointer_up();
    unhover();
    grab_x_ = x;
    grab_y_ = y;
    moved_ = false;
    if (held_extra_ = find_extra(x, y); held_extra_ != kNone) {
        last_pressed_ = kNone;
        grab_extra(held_extra_, x, y);
        return;
    }
    const int pressed = find(x, y);
    if (pressed == kNone) {
        last_pressed_ = kNone;
        return;
    }
    const auto at = static_cast<std::size_t>(pressed);
    const Control& c = controls_[at];
    const auto now = std::chrono::steady_clock::now();
    const bool twice = pressed == last_pressed_ && now - last_press_ < kDoubleClick;
    last_pressed_ = twice ? kNone : pressed;
    last_press_ = now;
    switch (c.grip) {
    case Grip::Dial: {
        ExtendedParameterDescriptor desc{};
        double rest = 0.0;
        if (twice && extended_parameter_descriptor(c.id, desc) && extended_plain_to_normalized(c.id, desc.default_plain, rest)) {
            model_.set(c.id, rest);
            tag_control(at);
            return;
        }
        held_ = pressed;
        grab_norm_ = model_.norm(c.id);
        model_.begin(c.id);
        tag_control(at);
        break;
    }
    case Grip::Switch:
        model_.set(c.id, model_.norm(c.id) >= 0.5 ? 0.0 : 1.0);
        break;
    case Grip::Stops: {
        const Box& r = c.strip.region;
        const float dx = x - middle_x(r);
        const float dy = middle_y(r) - y;
        held_ = pressed;
        if (std::hypot(dx, dy) > static_cast<float>(std::min(r.width(), r.height())) * 0.25F) { // On its lettering.
            const double degrees = std::atan2(dx, dy) * 180.0 / std::numbers::pi;
            model_.set(c.id, degrees < -25.0 ? 0.0 : degrees > 25.0 ? 1.0 : 0.5);
            moved_ = true; // The release must not turn it again.
        }
        break;
    }
    case Grip::Throw: {
        const float third = static_cast<float>(c.strip.region.width()) / kArtScale * 0.18F;
        const float dx = x - middle_x(c.strip.region);
        model_.set(c.id, dx < -third ? 0.0 : dx > third ? 1.0 : 0.5);
        held_ = pressed;
        break;
    }
    }
}

void PartsScreen::pointer_move(float x, float y) {
    if (held_extra_ != kNone) {
        drag_extra(held_extra_, x, y);
        return;
    }
    if (held_ == kNone) {
        hover(x, y);
        return;
    }
    const auto at = static_cast<std::size_t>(held_);
    const Control& c = controls_[at];
    if (c.grip == Grip::Dial) {
        if (std::fabs(y - grab_y_) >= 1.0F) last_pressed_ = kNone; // A drag is not half of a double click.
        model_.change(c.id, grab_norm_ + static_cast<double>(grab_y_ - y) / kDragRange);
        tag_control(at);
    } else if (c.grip == Grip::Stops) {
        const int steps = static_cast<int>(((x - grab_x_) - (y - grab_y_)) / 18.0F);
        if (steps == 0) return;
        turn_stop(at, steps, false);
        grab_x_ = x;
        grab_y_ = y;
        moved_ = true;
    } else if (c.grip == Grip::Throw) {
        const float third = static_cast<float>(c.strip.region.width()) / kArtScale * 0.18F;
        const float dx = x - middle_x(c.strip.region);
        const double to = dx < -third ? 0.0 : dx > third ? 1.0 : 0.5;
        if (to != model_.norm(c.id)) model_.set(c.id, to);
    }
}

void PartsScreen::pointer_up() {
    if (held_extra_ != kNone) {
        const int extra = held_extra_;
        held_extra_ = kNone;
        drop_extra(extra);
    }
    if (held_ == kNone) return;
    const auto at = static_cast<std::size_t>(held_);
    held_ = kNone;
    if (controls_[at].grip == Grip::Dial) model_.end(controls_[at].id);
    if (controls_[at].grip == Grip::Stops && !moved_) turn_stop(at, 1, true);
}

void PartsScreen::pointer_leave() {
    unhover();
    drop_tag();
}

void PartsScreen::wheel(float x, float y, float notches) {
    const int by = std::clamp(static_cast<int>(std::lround(notches)), -5, 5);
    if (held_ != kNone || held_extra_ != kNone || by == 0) return;
    if (const int extra = find_extra(x, y); extra != kNone) {
        roll_extra(extra, by);
        return;
    }
    const int over = find(x, y);
    if (over == kNone) return;
    const auto at = static_cast<std::size_t>(over);
    const Control& c = controls_[at];
    switch (c.grip) {
    case Grip::Dial: {
        ExtendedParameterDescriptor desc{};
        // Half a decibel, or four hundredths of the scale.
        const double step = extended_parameter_descriptor(c.id, desc) && desc.unit == "dB" ? 0.5 / (desc.maximum - desc.minimum) : 0.04;
        model_.set(c.id, model_.norm(c.id) + by * step);
        tag_control(at);
        break;
    }
    case Grip::Switch:
        if ((by > 0) != (model_.norm(c.id) >= 0.5)) model_.set(c.id, by > 0 ? 1.0 : 0.0);
        break;
    case Grip::Stops:
    case Grip::Throw:
        turn_stop(at, by, false);
        break;
    }
}

} // namespace hammond::ui
