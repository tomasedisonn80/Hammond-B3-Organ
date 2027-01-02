#include "../src/ui/Jpeg.h"
#include "hammond/ui/Art.h"
#include "hammond/ui/Lettering.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace hammond::ui;

std::size_t failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    ++failures;
    std::cerr << "FAIL: " << what << '\n';
}
} // namespace

int main() {
    // The console's artwork is in the library and decodes at its full size.
    const auto plate = load_art("console.plate");
    check(plate && plate->width == 2560 && plate->height == 1488 && plate->opaque, "console plate decodes");
    const auto keys = load_art("console.keys0");
    check(keys && !keys->opaque, "keys have a cut-out edge");
    if (keys) {
        bool premultiplied = true;
        for (std::size_t i = 0; i < keys->rgba.size(); i += 4) {
            for (std::size_t c = 0; c < 3; ++c) premultiplied = premultiplied && keys->rgba[i + c] <= keys->rgba[i + 3];
        }
        check(premultiplied, "colour never exceeds coverage");
    }
    check(load_art("console.plate") == plate, "open editors share one copy");
    check(load_art("no such picture") == nullptr, "missing artwork is null");

    // Damaged files are refused or survive; they never read outside the data.
    const auto file = detail::art_file("header.nav.jpg");
    check(!file.empty(), "header artwork is embedded");
    for (const std::size_t length : {std::size_t{0}, std::size_t{3}, std::size_t{100}, std::size_t{400}, file.size() / 2}) {
        const std::vector<std::uint8_t> cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(std::min(length, file.size())));
        Pixmap out;
        if (!detail::decode_jpeg(cut, out)) check(out.rgba.empty(), "a refused picture is empty");
    }
    std::vector<std::uint8_t> noisy(file.begin(), file.end());
    for (std::size_t i = 700; i < noisy.size(); i += 97) noisy[i] = static_cast<std::uint8_t>(noisy[i] ^ 0x5AU);
    Pixmap ignored;
    (void)detail::decode_jpeg(noisy, ignored);

    // Strips of frames can be read one frame at a time.
    const auto needle = detail::art_file("rotary.needle.vu_left.jpg");
    const auto whole_strip = load_art("rotary.needle.vu_left");
    detail::Jpeg strip;
    check(whole_strip && strip.open(needle) && strip.any_row(), "strips have marked rows");
    if (whole_strip && strip.any_row()) {
        const auto stride = static_cast<std::size_t>(strip.width()) * 4U;
        for (const auto& [y0, y1] : {std::pair{0, 9}, std::pair{13, 14}, std::pair{321, 777}, std::pair{strip.height() - 5, strip.height()}}) {
            std::vector<std::uint8_t> rows(stride * static_cast<std::size_t>(y1 - y0));
            check(strip.read(y0, y1, rows.data()) && std::equal(rows.begin(), rows.end(), whole_strip->at(0, y0)),
                  "rows from " + std::to_string(y0) + " match the whole picture");
        }
        std::vector<std::uint8_t> short_file(needle.begin(), needle.begin() + static_cast<std::ptrdiff_t>(needle.size() / 2));
        check(!detail::Jpeg{}.open(short_file), "a strip with rows missing is refused");
    }

    // Coverage masks: runs, literals and the long form.
    std::vector<std::uint8_t> mask{'B', '3', 'A', '1', 100, 0, 2, 0, 0xFF, 100, 0, 0xBF, 98, 0, 1, 7, 9};
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> alpha;
    check(detail::decode_alpha(mask, width, height, alpha) && width == 100 && height == 2, "mask decodes");
    check(alpha.size() == 200 && alpha[0] == 255 && alpha[99] == 255 && alpha[100] == 0 && alpha[197] == 0 &&
              alpha[198] == 7 && alpha[199] == 9, "mask values");
    mask.pop_back();
    check(!detail::decode_alpha(mask, width, height, alpha), "short mask is refused");

    // Resampling keeps flat colour flat and lands on the shared pixel grid.
    Pixmap flat;
    flat.width = flat.height = 64;
    flat.rgba.assign(64U * 64U * 4U, 200U);
    for (std::size_t i = 3; i < flat.rgba.size(); i += 4) flat.rgba[i] = 255U;
    for (const float scale : {0.75F, 1.0F, 1.37F, 2.0F}) {
        const Sprite sprite = fit_art(flat, flat.box(), 101.0F, 35.0F, scale);
        bool same = !sprite.empty();
        for (std::size_t i = 0; i < sprite.image.rgba.size(); ++i) {
            const int want = i % 4U == 3U ? 255 : 200;
            same = same && std::abs(static_cast<int>(sprite.image.rgba[i]) - want) <= 1;
        }
        check(same, "flat colour at scale " + std::to_string(scale));
        check(sprite.x == static_cast<int>(101.0F * scale / kArtScale + 1e-3F), "left edge at scale " + std::to_string(scale));
    }

    // Lettering measures and marks the surface.
    Lettering lettering;
    const Lettering::Style style{14.0F, Lettering::Cut::Regular, 0.0F};
    check(lettering.width("HAMMOND", style) > 50.0F, "lettering has width");
    check(lettering.width("5\xE2\x85\x93'", style) > lettering.width("5'", style), "drawbar fractions are known");
    SoftwareSurface surface;
    surface.resize(200, 40);
    surface.clear({0, 0, 0, 255});
    lettering.draw(surface, "HAMMOND", 10.0F, 30.0F, style, {255, 255, 255, 255}, whole(surface));
    std::size_t lit = 0;
    for (std::size_t i = 0; i < 200U * 40U; ++i) lit += surface.rgba_data()[i * 4U] > 128U ? 1U : 0U;
    check(lit > 100 && lit < 2000, "lettering is drawn");

    std::cout << "test_ui_art: failures=" << failures << '\n';
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
