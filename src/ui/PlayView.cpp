#include "PlayView.h"

#include "hammond/ParameterBridge.h"

#include <algorithm>
#include <cmath>
#include <future>
#include <numbers>

namespace hammond::ui {
namespace {

#include "ConsoleArt.inc"

constexpr Box kPlateBox{0, 112, 2560, 1600}; // Below the header.
constexpr std::array<std::size_t, 5> kBarGroup{0, 9, 18, 20, 29}; // Upper A, B, pedals, lower A, B.
constexpr int kBarFrames = 17;
constexpr int kKeyFrames = 4;
constexpr int kBesideFallenKey = 3; // Up, next to a key that is down.
constexpr int kPresetKeys = 12;
constexpr float kBarKnob = 46.0F;   // Artwork pixels from a drawbar's near edge to its thumb block.
constexpr double kDragRange = 140.0;

// Scanner positions clockwise from V1, and the plate's own angle for each.
constexpr std::array<ScannerMode, 6> kModes{ScannerMode::V1, ScannerMode::C1, ScannerMode::V2,
                                            ScannerMode::C2, ScannerMode::V3, ScannerMode::C3};

constexpr std::uint32_t id(ExtendedParamId p) noexcept { return static_cast<std::uint32_t>(p); }

[[nodiscard]] constexpr bool is_sharp(std::size_t semitone) noexcept {
    const std::size_t pc = semitone % 12U;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

[[nodiscard]] int frame_of(float v) noexcept { return static_cast<int>(std::lround(v)); }

[[nodiscard]] int mode_index(ScannerMode mode) noexcept {
    return static_cast<int>(std::find(kModes.begin(), kModes.end(), mode) - kModes.begin());
}

// The knob strip starts at twelve o'clock in steps of 30 degrees; V1 sits at four o'clock.
[[nodiscard]] constexpr float knob_frame(int index) noexcept { return 4.0F + 2.0F * static_cast<float>(index); }

// Keys and pedals from the outside in: the one nearer the player's middle stands in front.
template <std::size_t N>
[[nodiscard]] std::array<std::size_t, N> outside_in(const auto& cuts) {
    std::array<std::size_t, N> order{};
    for (std::size_t i = 0; i < N; ++i) order[i] = i;
    const auto off_centre = [&](std::size_t n) { return std::abs(cuts[n][0].x + cuts[n][0].w / 2 - 1280); };
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (is_sharp(a) != is_sharp(b) && N != kBarsCuts.size()) return !is_sharp(a);
        return off_centre(a) > off_centre(b);
    });
    return order;
}

[[nodiscard]] constexpr const auto& key_cuts(std::size_t manual) noexcept { return manual == 0 ? kKeys0Cuts : kKeys1Cuts; }

[[nodiscard]] bool covers(const Sprite& s, int x, int y) noexcept {
    return !s.empty() && x >= s.x && y >= s.y && x < s.x + s.image.width && y < s.y + s.image.height &&
           s.image.at(x - s.x, y - s.y)[3] > 127;
}

[[nodiscard]] constexpr bool holds(const Box& b, float x, float y) noexcept {
    return x >= static_cast<float>(b.x0) && x < static_cast<float>(b.x1) &&
           y >= static_cast<float>(b.y0) && y < static_cast<float>(b.y1);
}

[[nodiscard]] constexpr float near_edge(std::size_t bar, int frame) noexcept {
    const Cut& c = kBarsCuts[bar][static_cast<std::size_t>(frame)];
    return static_cast<float>(c.y + c.h);
}

} // namespace

PlayView::PlayView(EditorModel& model, Lettering& lettering)
    : Screen(model, lettering), plate_("console.plate"), shade_("console.shade"), bars_("console.bars"),
      pedals_("console.pedals"), swell_("console.swell"), tag_("console.tag"),
      keys_{Sheet("console.keys0"), Sheet("console.keys1")}, tabs_left_("console.tabs_l"),
      tabs_right_("console.tabs_r"), knob_("console.knob"), toggles_("console.toggles"),
      lever_("console.lever"), pots_("console.pots") {
    for (std::size_t group = 0; group < kBarGroup.size(); ++group) {
        const std::size_t count = group == 2 ? 2U : kDrawbarCount;
        for (std::size_t i = 0; i < count; ++i) {
            const auto at = static_cast<std::uint8_t>(i);
            bar_ids_[kBarGroup[group] + i] = group == 2
                ? console_param_id(EventType::PedalDrawbar, Manual::Lower, at)
                : console_param_id(EventType::BankDrawbar, group < 2 ? Manual::Upper : Manual::Lower,
                                   static_cast<std::uint8_t>((group == 1 || group == 4 ? kDrawbarCount : 0U) + i));
        }
    }
    tablet_ids_ = {id(ExtendedParamId::VibratoUpper), id(ExtendedParamId::VibratoLower),
                   console_param_id(EventType::Percussion, Manual::Upper, 0),
                   console_param_id(EventType::Percussion, Manual::Upper, 2),
                   console_param_id(EventType::Percussion, Manual::Upper, 3),
                   console_param_id(EventType::Percussion, Manual::Upper, 1)};
    preset_ids_ = {console_param_id(EventType::SelectPreset, Manual::Upper, 0),
                   console_param_id(EventType::SelectPreset, Manual::Lower, 0)};
    swell_id_ = console_param_id(EventType::Expression, Manual::Upper, 0);
}

std::array<Sheet*, 14> PlayView::sheets() noexcept {
    return {&keys_[0], &keys_[1], &bars_, &plate_, &pedals_, &shade_, &swell_, &pots_,
            &tabs_left_, &tabs_right_, &knob_, &toggles_, &lever_, &tag_};
}

void PlayView::prepare(const Canvas& canvas) {
    if (canvas == canvas_) return;
    canvas_ = canvas;
    ahead_ = 0;
    const auto all = sheets();
    for (Sheet* sheet : all) sheet->fit(canvas);
    std::array<std::future<void>, 4> reading; // Decoding is most of the time it takes to open.
    for (std::size_t hand = 0; hand < reading.size(); ++hand) {
        reading[hand] = std::async(std::launch::async, [&all, hand] {
            for (std::size_t i = hand; i < all.size(); i += 4U) all[i]->load();
        });
    }
    for (auto& hand : reading) hand.get();
}

void PlayView::cut_ahead() {
    // Keys, then drawbars with their shadows, pedals, swell and knobs; the switches are few enough to wait.
    constexpr std::size_t kKeyCuts = 2U * kKeys * kKeyFrames;
    constexpr std::size_t kBarPoses = kBarCount * kBarFrames;
    constexpr std::size_t kPedalCuts = kPedals * 3U;
    constexpr std::size_t kSwellPoses = kSwellCuts[0].size();
    constexpr auto kPotPoses = static_cast<std::size_t>(kPots.frames);
    constexpr std::size_t kAll = kKeyCuts + kBarPoses + kPedalCuts + kSwellPoses + 2U * kPotPoses;
    if (ahead_ > kAll) return;
    for (int n = 0; n < 10 && ahead_ < kAll; ++n) {
        std::size_t at = ahead_++;
        if (at < kKeyCuts) {
            (void)key_sprite(at / (kKeys * kKeyFrames), at / kKeyFrames % kKeys, static_cast<int>(at % kKeyFrames));
        } else if ((at -= kKeyCuts) < kBarPoses) {
            (void)bar_sprite(at / kBarFrames, static_cast<int>(at % kBarFrames));
            (void)bar_shade(at / kBarFrames, static_cast<int>(at % kBarFrames));
        } else if ((at -= kBarPoses) < kPedalCuts) {
            (void)pedal_sprite(at / 3U, static_cast<int>(at % 3U));
        } else if ((at -= kPedalCuts) < kSwellPoses) {
            (void)swell_sprite(static_cast<int>(at));
        } else {
            at -= kSwellPoses;
            const int frame = static_cast<int>(at % kPotPoses);
            (void)pots_.get(at, kPots, frame, kPotCuts[at / kPotPoses]);
        }
    }
    if (ahead_ < kAll) return;
    ++ahead_;
    for (Sheet* sheet : sheets()) sheet->rest();
}

// ------------------------------------------------------------------- motion
PlayView::Pose PlayView::target() const {
    Pose goal;
    const auto& keys = model_.live.keys;
    for (std::size_t m = 0; m < 2; ++m) {
        const std::uint64_t sounding = m == 0 ? keys.upper : keys.lower;
        for (std::size_t k = kPresetKeys; k < kKeys; ++k) {
            goal.keys[m][k] = ((sounding >> (k - kPresetKeys)) & 1U) != 0U ? 2.0F : 0.0F;
        }
        // Preset keys lock down. Cancel lets them all go and springs back itself.
        PresetSelection latched{};
        if (control_preset_selection(model_.controls.console, static_cast<Manual>(m), latched) &&
            latched != PresetSelection::Cancel) {
            goal.keys[m][static_cast<std::size_t>(latched)] = 2.0F;
        }
    }
    for (std::size_t p = 0; p < kPedals; ++p) goal.pedals[p] = ((keys.pedals >> p) & 1U) != 0U ? 2.0F : 0.0F;
    for (std::size_t b = 0; b < kBarCount; ++b) {
        goal.bars[b] = static_cast<float>(model_.norm(bar_ids_[b])) * static_cast<float>(kBarFrames - 1);
    }
    for (std::size_t t = 0; t < kTablets; ++t) goal.tablets[t] = model_.norm(tablet_ids_[t]) >= 0.5 ? 2.0F : 0.0F;
    goal.toggles[1] = model_.controls.extended.generator_run ? 2.0F : 0.0F;
    goal.pots = {static_cast<float>(model_.norm(id(ExtendedParamId::Ao28Drive)) * (kPots.frames - 1)),
                 static_cast<float>(model_.norm(id(ExtendedParamId::SpringReverbMix)) * (kPots.frames - 1))};
    goal.knob = knob_frame(mode_index(model_.controls.extended.scanner_mode));
    goal.lever = static_cast<float>(model_.norm(id(ExtendedParamId::LeslieSpeed)) * (kLever.frames - 1));
    goal.swell = static_cast<float>(model_.norm(swell_id_) * static_cast<double>(kSwellCuts[0].size() - 1));
    goal.tag = tag_hold_ > 0.0F ? 1.0F : 0.0F;
    if (held_.kind == Kind::Key) goal.keys[held_.index / kKeys][held_.index % kKeys] = 2.0F;
    if (held_.kind == Kind::Pedal) goal.pedals[held_.index] = 2.0F;
    if (held_.kind == Kind::Toggle && held_.index == 0) goal.toggles[0] = 2.0F;
    return goal;
}

bool PlayView::approach(const Pose& goal, float seconds) {
    bool moved = false;
    // Frames per second: how fast a hand, a spring or a detent moves each part.
    const auto go = [&](float& at, float to, float rate) {
        if (at == to) return;
        const float step = rate * seconds;
        at = std::fabs(to - at) <= step ? to : at + std::copysign(step, to - at);
        moved = true;
    };
    for (std::size_t m = 0; m < 2; ++m) {
        for (std::size_t k = 0; k < kKeys; ++k) go(pose_.keys[m][k], goal.keys[m][k], 65.0F);
    }
    for (std::size_t p = 0; p < kPedals; ++p) go(pose_.pedals[p], goal.pedals[p], 32.0F);
    for (std::size_t b = 0; b < kBarCount; ++b) go(pose_.bars[b], goal.bars[b], 130.0F);
    for (std::size_t t = 0; t < kTablets; ++t) go(pose_.tablets[t], goal.tablets[t], 40.0F);
    for (std::size_t t = 0; t < 2; ++t) go(pose_.toggles[t], goal.toggles[t], 50.0F);
    for (std::size_t p = 0; p < 2; ++p) go(pose_.pots[p], goal.pots[p], 500.0F);
    go(pose_.knob, goal.knob, 45.0F);
    go(pose_.lever, goal.lever, 90.0F);
    go(pose_.swell, goal.swell, 120.0F);
    go(pose_.tag, goal.tag, goal.tag > 0.0F ? 12.0F : 5.0F);
    return moved;
}

int PlayView::key_frame(const Pose& pose, std::size_t manual, std::size_t key) const noexcept {
    const int depth = frame_of(pose.keys[manual][key]);
    if (depth != 0 || is_sharp(key)) return depth;
    // Its flank shows when the next natural towards the middle is down.
    const auto& cut = key_cuts(manual)[key][0];
    const int step = cut.x + cut.w / 2 < 1280 ? 1 : -1;
    for (int n = static_cast<int>(key) + step; n >= 0 && n < static_cast<int>(kKeys); n += step) {
        const auto next = static_cast<std::size_t>(n);
        if (!is_sharp(next)) return frame_of(pose.keys[manual][next]) != 0 ? kBesideFallenKey : 0;
    }
    return 0;
}

// -------------------------------------------------------------------- artwork
const Sprite& PlayView::key_sprite(std::size_t manual, std::size_t key, int frame) {
    const auto f = static_cast<std::size_t>(frame);
    return keys_[manual].get(key * kKeyFrames + f, key_cuts(manual)[key][f]);
}
const Sprite& PlayView::bar_sprite(std::size_t bar, int frame) {
    const auto f = static_cast<std::size_t>(frame);
    return bars_.get(bar * kBarFrames + f, kBarsCuts[bar][f]);
}
const Sprite& PlayView::pedal_sprite(std::size_t pedal, int frame) {
    const auto f = static_cast<std::size_t>(frame);
    return pedals_.get(pedal * 3U + f, kPedalsCuts[pedal][f]);
}
const Sprite& PlayView::swell_sprite(int frame) {
    const auto f = static_cast<std::size_t>(frame);
    return swell_.get(f, kSwellCuts[0][f]);
}
const Sprite& PlayView::bar_shade(std::size_t bar, int frame) {
    // Every fourth bar shares a frame; its shadow falls to the right of it.
    Box box = kBarReach[bar];
    box = Box{box.x0 - 22, kShade.region.y0, box.x0 + 104, kShade.region.y1}.clipped(kShade.region);
    Box half{(box.x0 - kShade.region.x0) / 2, 0, (box.x1 - kShade.region.x0) / 2, kShade.region.height() / 2};
    const int top = (static_cast<int>(bar % 4U) * kBarFrames + frame) * half.height();
    half.y0 += top;
    half.y1 += top;
    return shade_.get_half(bar * kBarFrames + static_cast<std::size_t>(frame), half, box.x0, box.y0);
}

// ---------------------------------------------------------------- composition
void PlayView::paint(SoftwareSurface& surface, Box clip) {
    clip = clip.clipped(whole(surface));
    if (clip.empty()) return;
    draw_sprite(surface, plate_.get(0, {{kPlateBox}, 1}, 0, kPlateBox), clip);

    // Drawbar shadows cross each other, so the darkest wins before any light is taken.
    const Box panel = canvas_.box({static_cast<float>(kShade.region.x0) / kArtScale, static_cast<float>(kShade.region.y0) / kArtScale,
                                   static_cast<float>(kShade.region.width()) / kArtScale,
                                   static_cast<float>(kShade.region.height()) / kArtScale}).clipped(clip);
    if (!panel.empty()) {
        light_.assign(static_cast<std::size_t>(panel.width()) * static_cast<std::size_t>(panel.height()), 255U);
        for (std::size_t b = 0; b < kBarCount; ++b) {
            const Sprite& s = bar_shade(b, frame_of(pose_.bars[b]));
            const Box at = s.box().clipped(panel);
            for (int y = at.y0; y < at.y1; ++y) {
                const std::uint8_t* from = s.image.at(at.x0 - s.x, y - s.y);
                std::uint8_t* to = light_.data() + static_cast<std::ptrdiff_t>(y - panel.y0) * panel.width() + (at.x0 - panel.x0);
                for (int x = at.x0; x < at.x1; ++x, from += 4, ++to) *to = std::min(*to, from[0]);
            }
        }
        for (int y = panel.y0; y < panel.y1; ++y) {
            const std::uint8_t* from = light_.data() + static_cast<std::ptrdiff_t>(y - panel.y0) * panel.width();
            std::uint8_t* to = surface.rgba_data() +
                (static_cast<std::ptrdiff_t>(y) * surface.width() + panel.x0) * 4;
            for (int x = panel.x0; x < panel.x1; ++x, ++from, to += 4) {
                for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>((to[c] * *from + 127U) / 255U);
            }
        }
    }

    for (std::size_t t = 0; t < kTablets; ++t) {
        const int f = frame_of(pose_.tablets[t]);
        auto& sheet = t < 2 ? tabs_left_ : tabs_right_;
        draw_sprite(surface, sheet.get(t * 3U + static_cast<std::size_t>(f), t < 2 ? kTabsL : kTabsR, f, kTabletCuts[t]), clip);
    }
    const int turn = (frame_of(pose_.knob) % kKnob.frames + kKnob.frames) % kKnob.frames;
    draw_sprite(surface, knob_.get(static_cast<std::size_t>(turn), kKnob, turn, kKnob.region), clip);
    for (std::size_t t = 0; t < 2; ++t) {
        const int f = frame_of(pose_.toggles[t]);
        draw_sprite(surface, toggles_.get(t * 3U + static_cast<std::size_t>(f), kToggles, f, kToggleCuts[t]), clip);
        const int p = frame_of(pose_.pots[t]);
        draw_sprite(surface, pots_.get(t * static_cast<std::size_t>(kPots.frames) + static_cast<std::size_t>(p), kPots, p, kPotCuts[t]), clip);
    }
    const int lever = frame_of(pose_.lever);
    draw_sprite(surface, lever_.get(static_cast<std::size_t>(lever), kLever, lever, kLever.region), clip);

    static const auto kBarOrder = outside_in<kBarCount>(kBarsCuts);
    static const std::array kKeyOrder{outside_in<kKeys>(kKeys0Cuts), outside_in<kKeys>(kKeys1Cuts)};
    static const auto kPedalOrder = outside_in<kPedals>(kPedalsCuts);
    for (const std::size_t b : kBarOrder) draw_sprite(surface, bar_sprite(b, frame_of(pose_.bars[b])), clip);
    for (std::size_t m = 0; m < 2; ++m) {
        for (const std::size_t k : kKeyOrder[m]) draw_sprite(surface, key_sprite(m, k, key_frame(pose_, m, k)), clip);
    }
    for (const std::size_t p : kPedalOrder) draw_sprite(surface, pedal_sprite(p, frame_of(pose_.pedals[p])), clip);
    draw_sprite(surface, swell_sprite(frame_of(pose_.swell)), clip);
    draw_tag(surface, clip);
}

void PlayView::render(SoftwareSurface& surface, const Canvas& canvas, bool settle) {
    prepare(canvas);
    if (settle) pose_ = target();
    paint(surface, canvas.box({0.0F, kHeaderHeight, static_cast<float>(kCanvasWidth),
                               static_cast<float>(kCanvasHeight) - kHeaderHeight}));
}

Box PlayView::animate(SoftwareSurface& surface, const Canvas& canvas, double seconds) {
    prepare(canvas);
    cut_ahead();
    const Pose before = pose_;
    const std::string text_before = tag_text_;
    const Box tag_before = tag_box();
    const bool dragging = held_.kind == Kind::Pot || held_.kind == Kind::Swell;
    if (!dragging) tag_hold_ = std::max(0.0F, tag_hold_ - static_cast<float>(seconds));
    if (tagged_.kind != Kind::None) {
        const std::uint32_t p = parameter(tagged_);
        const double value = model_.norm(p);
        tag_text_ = tagged_.kind == Kind::Swell ? "SWELL  " : tagged_.index == 0 ? "DRIVE  " : "REVERB  ";
        tag_text_ += std::to_string(static_cast<int>(std::lround(value * 100.0))) + "%";
    }
    if (!approach(target(), static_cast<float>(seconds)) && tag_text_ == text_before) return {};

    std::vector<Box> dirty;
    const auto touch = [&](Box b) {
        b = b.clipped(whole(surface));
        if (b.empty()) return;
        for (std::size_t i = 0; i < dirty.size();) { // Overlapping patches are painted once.
            if (dirty[i].clipped(b).empty()) {
                ++i;
                continue;
            }
            b = b.joined(dirty[i]);
            dirty[i] = dirty.back();
            dirty.pop_back();
            i = 0;
        }
        dirty.push_back(b);
    };
    const auto both = [&](float a, float b, auto&& box) {
        if (frame_of(a) == frame_of(b)) return;
        touch(box(frame_of(a)));
        touch(box(frame_of(b)));
    };
    for (std::size_t m = 0; m < 2; ++m) {
        for (std::size_t k = 0; k < kKeys; ++k) {
            const int a = key_frame(before, m, k);
            const int b = key_frame(pose_, m, k);
            if (a == b) continue;
            touch(key_sprite(m, k, a).box());
            touch(key_sprite(m, k, b).box());
        }
    }
    for (std::size_t p = 0; p < kPedals; ++p) {
        both(before.pedals[p], pose_.pedals[p], [&](int f) { return pedal_sprite(p, f).box(); });
    }
    for (std::size_t b = 0; b < kBarCount; ++b) {
        both(before.bars[b], pose_.bars[b], [&](int f) { return bar_sprite(b, f).box().joined(bar_shade(b, f).box()); });
    }
    const auto art_box = [&](const Box& b) {
        return canvas_.box({static_cast<float>(b.x0) / kArtScale, static_cast<float>(b.y0) / kArtScale,
                            static_cast<float>(b.width()) / kArtScale, static_cast<float>(b.height()) / kArtScale});
    };
    for (std::size_t t = 0; t < kTablets; ++t) {
        both(before.tablets[t], pose_.tablets[t], [&](int) { return art_box(kTabletCuts[t]); });
    }
    for (std::size_t t = 0; t < 2; ++t) {
        both(before.toggles[t], pose_.toggles[t], [&](int) { return art_box(kToggleCuts[t]); });
        both(before.pots[t], pose_.pots[t], [&](int) { return art_box(kPotCuts[t]); });
    }
    both(before.knob, pose_.knob, [&](int) { return art_box(kKnob.region); });
    both(before.lever, pose_.lever, [&](int) { return art_box(kLever.region); });
    both(before.swell, pose_.swell, [&](int f) { return swell_sprite(f).box(); });
    if (before.tag != pose_.tag || tag_text_ != text_before) {
        touch(tag_before);
        touch(tag_box());
    }
    Box all;
    for (const Box& b : dirty) {
        paint(surface, b);
        all = all.joined(b);
    }
    return all;
}

// ---------------------------------------------------------------- value plate
Box PlayView::tag_box() const noexcept {
    if (tagged_.kind == Kind::None) return {};
    // Hung just above the control it speaks for.
    const Box at = tagged_.kind == Kind::Swell ? Box{1302, 1150, 1494, 1410} : kPotCuts[tagged_.index];
    const int x = (at.x0 + at.x1) / 2 - kTag.region.width() / 2;
    const int y = at.y0 - kTag.region.height() - 4;
    return canvas_.box({static_cast<float>(x) / kArtScale, static_cast<float>(y) / kArtScale,
                        static_cast<float>(kTag.region.width()) / kArtScale,
                        static_cast<float>(kTag.region.height()) / kArtScale});
}

void PlayView::draw_tag(SoftwareSurface& surface, Box clip) {
    const Box at = tag_box();
    if (pose_.tag <= 0.0F || at.clipped(clip).empty()) return;
    Sprite plate = tag_.get(0, kTag, 0, kTag.region);
    plate.x = at.x0;
    plate.y = at.y0;
    draw_sprite(surface, plate, clip, pose_.tag);
    const float k = canvas_.scale;
    lettering_.draw_centered(surface, tag_text_, static_cast<float>(at.x0 + at.x1) * 0.5F,
                             static_cast<float>(at.y0 + at.y1) * 0.5F + 2.8F * k, {7.5F * k, Lettering::Cut::Regular, 0.14F},
                             {214, 186, 128, static_cast<std::uint8_t>(pose_.tag * 255.0F)}, clip,
                             static_cast<float>(at.width()) - 30.0F * k);
}

// -------------------------------------------------------------------- playing
PlayView::Part PlayView::find(float x, float y) {
    const int sx = canvas_.x + static_cast<int>(x * canvas_.scale);
    const int sy = canvas_.y + static_cast<int>(y * canvas_.scale);
    const float ax = x * kArtScale;
    const float ay = y * kArtScale;
    if (covers(swell_sprite(frame_of(pose_.swell)), sx, sy)) return {Kind::Swell, 0};
    for (const bool sharp : {true, false}) { // Sharps lie on top.
        for (std::size_t m = 0; m < 2; ++m) {
            for (std::size_t k = 0; k < kKeys; ++k) {
                if (is_sharp(k) == sharp && covers(key_sprite(m, k, key_frame(pose_, m, k)), sx, sy)) {
                    return {Kind::Key, m * kKeys + k};
                }
            }
        }
        for (std::size_t p = 0; p < kPedals; ++p) {
            if (is_sharp(p) == sharp && covers(pedal_sprite(p, frame_of(pose_.pedals[p])), sx, sy)) return {Kind::Pedal, p};
        }
    }
    // A drawbar answers anywhere along its travel; cuts overlap a little, so take the nearest.
    Part found{};
    float best = 22.0F;
    for (std::size_t b = 0; b < kBarCount; ++b) {
        const Cut& near_cut = kBarsCuts[b][kBarFrames - 1];
        const Cut& far_cut = kBarsCuts[b][0];
        if (ay < static_cast<float>(far_cut.y) || ay >= near_edge(b, kBarFrames - 1)) continue;
        const float middle = static_cast<float>(ay < near_edge(b, 0) ? far_cut.x + far_cut.w / 2 : near_cut.x + near_cut.w / 2);
        if (std::fabs(ax - middle) < best) {
            best = std::fabs(ax - middle);
            found = {Kind::Bar, b};
        }
    }
    if (found.kind != Kind::None) return found;
    for (std::size_t t = 0; t < kTablets; ++t) {
        if (holds(kTabletCuts[t], ax, ay)) return {Kind::Tablet, t};
    }
    if (holds(kKnob.region, ax, ay)) return {Kind::Knob, 0};
    for (std::size_t t = 0; t < 2; ++t) {
        if (holds(kToggleCuts[t], ax, ay)) return {Kind::Toggle, t};
        if (holds(kPotCuts[t], ax, ay)) return {Kind::Pot, t};
    }
    // The lettering round the lever works like the lever.
    const Box& lever = kLever.region;
    if (holds({lever.x0 - 34, lever.y0, lever.x1 + 54, lever.y1 + 24}, ax, ay)) return {Kind::Lever, 0};
    return {};
}

std::uint32_t PlayView::parameter(const Part& part) const noexcept {
    switch (part.kind) {
    case Kind::Bar: return bar_ids_[part.index];
    case Kind::Tablet: return tablet_ids_[part.index];
    case Kind::Knob: return id(ExtendedParamId::ScannerMode);
    case Kind::Toggle: return id(ExtendedParamId::GeneratorRun);
    case Kind::Lever: return id(ExtendedParamId::LeslieSpeed);
    case Kind::Pot: return part.index == 0 ? id(ExtendedParamId::Ao28Drive) : id(ExtendedParamId::SpringReverbMix);
    case Kind::Swell: return swell_id_;
    case Kind::Key:
    case Kind::Pedal:
    case Kind::None: break;
    }
    return 0;
}

void PlayView::press(const Part& part, bool down) {
    if (part.kind == Kind::Pedal) {
        model_.pedal(static_cast<std::uint8_t>(36U + part.index), down);
    } else if (part.kind == Kind::Key) {
        const std::size_t manual = part.index / kKeys;
        const std::size_t key = part.index % kKeys;
        if (key >= kPresetKeys) {
            model_.note(static_cast<Manual>(manual), static_cast<std::uint8_t>(36U + key - kPresetKeys), down);
        } else if (down) {
            double norm = 0.0;
            if (plain_to_normalized(preset_ids_[manual], static_cast<double>(key), norm)) model_.set(preset_ids_[manual], norm);
        }
    }
}

void PlayView::drag_bar(float y) {
    const float edge = y * kArtScale + offset_;
    int best = 0;
    for (int step = 1; step <= 8; ++step) {
        if (std::fabs(near_edge(held_.index, step * 2) - edge) < std::fabs(near_edge(held_.index, best * 2) - edge)) best = step;
    }
    if (best == grab_step_) return;
    grab_step_ = best;
    model_.change(parameter(held_), best / 8.0);
}

void PlayView::turn_knob(int by, bool wrap) {
    const int count = static_cast<int>(kModes.size());
    int next = mode_index(model_.controls.extended.scanner_mode) + by;
    next = wrap ? (next % count + count) % count : std::clamp(next, 0, count - 1);
    const auto mode = kModes[static_cast<std::size_t>(next)];
    if (mode != model_.controls.extended.scanner_mode) {
        model_.set(id(ExtendedParamId::ScannerMode), static_cast<double>(mode) / 5.0);
    }
}

void PlayView::pointer_down(float x, float y) {
    pointer_up();
    held_ = find(x, y);
    moved_ = false;
    grab_x_ = x;
    grab_y_ = y;
    switch (held_.kind) {
    case Kind::None:
        break;
    case Kind::Key:
    case Kind::Pedal:
        press(held_, true);
        break;
    case Kind::Bar: {
        // Taken by its knob it moves with the hand; pressed elsewhere the knob comes to the pointer.
        grab_step_ = static_cast<int>(std::lround(model_.norm(parameter(held_)) * 8.0));
        const float edge = near_edge(held_.index, grab_step_ * 2);
        const float reach = edge - y * kArtScale;
        offset_ = reach >= 0.0F && reach < kBarKnob ? reach : kBarKnob * 0.5F;
        model_.begin(parameter(held_));
        drag_bar(y);
        break;
    }
    case Kind::Tablet:
        model_.set(parameter(held_), model_.norm(parameter(held_)) >= 0.5 ? 0.0 : 1.0);
        break;
    case Kind::Toggle: {
        // START is sprung and only ever starts; RUN stays where it is put.
        const bool running = model_.controls.extended.generator_run;
        if (held_.index == 1 || !running) model_.set(parameter(held_), running ? 0.0 : 1.0);
        break;
    }
    case Kind::Knob: {
        const float cx = static_cast<float>(kKnob.region.x0 + kKnob.region.x1) * 0.5F / kArtScale;
        const float cy = static_cast<float>(kKnob.region.y0 + kKnob.region.y1) * 0.5F / kArtScale;
        if (std::hypot(x - cx, y - cy) > 17.0F) { // On the lettering round it.
            const double clock = std::atan2(x - cx, cy - y) * 6.0 / (2.0 * std::numbers::pi); // Sixths from twelve.
            const int index = ((static_cast<int>(std::lround(clock)) - 2) % 6 + 6) % 6;
            turn_knob(index - mode_index(model_.controls.extended.scanner_mode), false);
            moved_ = true; // The release must not turn it again.
        }
        break;
    }
    case Kind::Lever: {
        const float middle = static_cast<float>(kLever.region.x0 + kLever.region.x1) * 0.5F / kArtScale + 3.0F;
        const auto speed = x < middle - 14.0F ? LeslieSpeed::Slow : x > middle + 14.0F ? LeslieSpeed::Fast : LeslieSpeed::Stop;
        model_.set(parameter(held_), static_cast<double>(speed) / 2.0);
        break;
    }
    case Kind::Pot:
    case Kind::Swell:
        grab_norm_ = model_.norm(parameter(held_));
        model_.begin(parameter(held_));
        tagged_ = held_;
        tag_hold_ = 1.2F;
        break;
    }
}

void PlayView::pointer_move(float x, float y) {
    switch (held_.kind) {
    case Kind::Key:
    case Kind::Pedal: { // Sliding along the keys plays each in turn.
        const Part next = find(x, y);
        const bool same_row = next.kind == held_.kind &&
            (held_.kind == Kind::Pedal || (next.index / kKeys == held_.index / kKeys && next.index % kKeys >= kPresetKeys &&
                                           held_.index % kKeys >= kPresetKeys));
        if (!same_row || next == held_) break;
        press(held_, false);
        held_ = next;
        press(held_, true);
        break;
    }
    case Kind::Bar:
        drag_bar(y);
        break;
    case Kind::Knob: {
        const int steps = static_cast<int>(((x - grab_x_) - (y - grab_y_)) / 16.0F);
        if (steps == 0) break;
        turn_knob(steps, false);
        grab_x_ = x;
        grab_y_ = y;
        moved_ = true;
        break;
    }
    case Kind::Pot:
    case Kind::Swell:
        model_.change(parameter(held_), grab_norm_ + static_cast<double>(grab_y_ - y) / kDragRange);
        break;
    case Kind::None:
    case Kind::Tablet:
    case Kind::Toggle:
    case Kind::Lever:
        break;
    }
}

void PlayView::pointer_up() {
    const Part released = held_;
    held_ = {};
    switch (released.kind) {
    case Kind::Key:
    case Kind::Pedal:
        press(released, false);
        break;
    case Kind::Knob:
        if (!moved_) turn_knob(1, true);
        break;
    case Kind::Bar:
    case Kind::Pot:
    case Kind::Swell:
        model_.end(parameter(released));
        break;
    case Kind::None:
    case Kind::Tablet:
    case Kind::Toggle:
    case Kind::Lever:
        break;
    }
}

void PlayView::pointer_leave() { tag_hold_ = 0.0F; }

void PlayView::wheel(float x, float y, float notches) {
    if (held_.kind != Kind::None || notches == 0.0F) return;
    const Part over = find(x, y);
    const double by = notches > 0.0F ? 1.0 : -1.0;
    if (over.kind == Kind::Bar) { // Rolling towards the player pulls it out.
        model_.set(parameter(over), model_.norm(parameter(over)) - by / 8.0);
    } else if (over.kind == Kind::Knob) {
        turn_knob(static_cast<int>(by), false);
    } else if (over.kind == Kind::Pot || over.kind == Kind::Swell) {
        model_.set(parameter(over), model_.norm(parameter(over)) + by * 0.04);
        tagged_ = over;
        tag_hold_ = 1.2F;
    }
}

} // namespace hammond::ui
