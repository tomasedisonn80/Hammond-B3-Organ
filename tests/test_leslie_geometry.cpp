// Cabinet image sources: no audible path may beat the direct sound, visibility
// must be continuous, and left and right must mirror.
#include "../src/dsp/LeslieGeometry.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace hammond::dsp::leslie_geometry;

namespace {

constexpr double kPi = 3.14159265358979323846;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        std::exit(1);
    }
}

// Visits every image for a source at `angle` on radius `radius`.
template <typename Fn>
void each_image(double radius, double angle, bool second, Fn&& fn) {
    const double s = std::sin(angle), c = std::cos(angle);
    for (const auto& image : first_order(radius * s, radius * c, s, c)) fn(image);
    if (!second) return;
    for (const auto& image : second_order(radius * s, radius * c, s, c)) fn(image);
}

// The same placement the cabinet uses.
void sweep(double radius, double spread_scale, bool second) {
    long heard = 0;
    for (int di = 0; di <= 50; ++di) {
        const double dist = 0.28 + (di / 50.0) * 1.22;
        for (int si = 0; si <= 40; ++si) {
            const double half = 0.5 * (si / 40.0) * spread_scale * kPi;
            for (const double side : {1.0, -1.0}) {
                const double mx = side * dist * std::sin(half);
                const double my = dist * std::cos(half);
                for (int a = 0; a < 360; ++a) {
                    const double angle = a * kPi / 180.0;
                    const double sx = radius * std::sin(angle), sy = radius * std::cos(angle);
                    const double direct = std::hypot(mx - sx, my - sy);
                    each_image(radius, angle, second, [&](const Image& image) {
                        const double v = visibility(image, mx, my);
                        check(std::isfinite(v) && v >= 0.0 && v <= 1.0, "visibility range");
                        if (v <= 0.0) return;
                        ++heard;
                        check(std::hypot(mx - image.x, my - image.y) > direct,
                              "reflection arrives after the direct sound");
                    });
                }
            }
        }
    }
    check(heard > 0, "some reflections remain");
}

void continuity() {
    // A microphone crossing every edge in 1 mm steps: no jumps.
    for (int a = 0; a < 360; a += 5) {
        for (const double my : {0.0, 0.1, 0.27, 0.6, 1.2}) {
            double last[6]{};
            for (int i = 0; i <= 3000; ++i) {
                const double mx = -1.5 + i * 0.001;
                int n = 0;
                each_image(0.19, a * kPi / 180.0, true, [&](const Image& image) {
                    const double v = visibility(image, mx, my);
                    if (i > 0) check(std::abs(v - last[n]) < 0.08, "visibility is continuous");
                    last[n++] = v;
                });
            }
        }
    }
}

void mirror() {
    for (int a = 0; a < 360; ++a) {
        const double angle = a * kPi / 180.0;
        const double mx = 0.2, my = 0.5;
        double left = 0.0, right = 0.0;
        each_image(0.19, angle, true, [&](const Image& i) {
            right += visibility(i, mx, my) / std::hypot(mx - i.x, my - i.y);
        });
        each_image(0.19, -angle, true, [&](const Image& i) {
            left += visibility(i, -mx, my) / std::hypot(-mx - i.x, my - i.y);
        });
        check(std::abs(left - right) < 1e-9, "left and right mirror");
    }
}

// At the default mics each side loses its near wall and keeps the far one.
void default_placement() {
    const double dist = 0.28 + 0.35 * 1.22, half = 0.5 * 0.75 * kPi;
    const double mx = dist * std::sin(half), my = dist * std::cos(half);
    int far_heard = 0;
    for (int a = 0; a < 360; ++a) {
        const double s = std::sin(a * kPi / 180.0), c = std::cos(a * kPi / 180.0);
        const auto images = first_order(0.19 * s, 0.19 * c, s, c);
        check(visibility(images[0], mx, my) == 0.0, "near wall is not heard from outside it");
        far_heard += visibility(images[1], mx, my) > 0.5;
    }
    check(far_heard > 180, "far wall still reflects");
}

} // namespace

int main() {
    sweep(0.19, 1.0, true);   // horn
    sweep(0.07, 0.45, false); // drum
    continuity();
    mirror();
    default_placement();
    std::puts("leslie geometry ok");
    return 0;
}
