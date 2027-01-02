#pragma once

#include <algorithm>
#include <array>
#include <cmath>

// Image-source geometry inside the Leslie cabinet, in the horizontal plane.
// The rotor axis is the origin and +y points at the microphones. Dimensions
// are engineering estimates, not measurements of a cabinet.
//
// An image source is only a real path when its specular points lie on the
// panels that exist. A side wall runs from the back (-kBackDepth) to the front
// louvre frame (+kFrontDepth), and it reflects only toward a receiver on its
// inner side. A microphone out past a wall's plane faces the wall's outside, so
// that image would "arrive" before the direct sound; it is not a path at all.
// The opposite wall still is. Visibility fades over kEdge instead of switching,
// standing in for diffraction at the edge, and is zero everywhere off the panel.
namespace hammond::dsp::leslie_geometry {

inline constexpr double kHalfWidth = 0.37;
inline constexpr double kBackDepth = 0.28;
inline constexpr double kFrontDepth = 0.30;
inline constexpr double kEdge = 0.08; // provisional diffraction fade width, m

enum class Path {
    SideWall,     // one bounce off the wall on side `side`
    BackWall,     // one bounce off the back
    Corner,       // back wall and the side wall on side `side`
    FrontThenBack // front louvre frame, then the back wall
};

struct Image {
    double x, y;   // image position
    double ux, uy; // mirrored horn axis
    Path path;
    double side;   // +1 right wall, -1 left wall, 0 neither
};

// (px, py) is the source and (ax, ay) the direction it faces.
[[nodiscard]] constexpr std::array<Image, 3> first_order(double px, double py,
                                                         double ax, double ay) noexcept {
    return {{{2.0 * kHalfWidth - px, py, -ax, ay, Path::SideWall, 1.0},
             {-2.0 * kHalfWidth - px, py, -ax, ay, Path::SideWall, -1.0},
             {px, -2.0 * kBackDepth - py, ax, -ay, Path::BackWall, 0.0}}};
}

[[nodiscard]] constexpr std::array<Image, 3> second_order(double px, double py,
                                                          double ax, double ay) noexcept {
    return {{{2.0 * kHalfWidth - px, -2.0 * kBackDepth - py, -ax, -ay, Path::Corner, 1.0},
             {-2.0 * kHalfWidth - px, -2.0 * kBackDepth - py, -ax, -ay, Path::Corner, -1.0},
             {px, py - 2.0 * (kBackDepth + kFrontDepth), ax, ay, Path::FrontThenBack, 0.0}}};
}

// 0 where the panel is missing, 1 well inside it.
[[nodiscard]] inline double edge_fade(double clearance_m) noexcept {
    const double t = std::clamp(clearance_m / kEdge, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// How much of `image` reaches a receiver at (mx, my), 0..1. Receivers are in
// front of the back wall (my >= 0).
[[nodiscard]] inline double visibility(const Image& image, double mx, double my) noexcept {
    // Fraction of the way from image to receiver where the line meets y = -back.
    const auto x_at_back = [&]() noexcept {
        const double t = (-kBackDepth - image.y) / (my - image.y);
        return image.x + t * (mx - image.x);
    };
    // y where the line meets the side wall.
    const auto y_at_side = [&]() noexcept {
        const double wall = image.side * kHalfWidth;
        const double t = (wall - image.x) / (mx - image.x);
        return image.y + t * (my - image.y);
    };
    switch (image.path) {
    case Path::SideWall: {
        const double inside = kHalfWidth - image.side * mx;
        if (inside <= 0.0) return 0.0;
        const double y = y_at_side();
        return edge_fade(inside) * edge_fade(std::min(y + kBackDepth, kFrontDepth - y));
    }
    case Path::Corner: {
        const double inside = kHalfWidth - image.side * mx;
        if (inside <= 0.0) return 0.0;
        // Unfold whichever crossing lies past the other wall.
        double x = x_at_back();
        if (image.side * x > kHalfWidth) x = 2.0 * image.side * kHalfWidth - x;
        double y = y_at_side();
        if (y < -kBackDepth) y = -2.0 * kBackDepth - y;
        return edge_fade(inside) * edge_fade(kHalfWidth + image.side * x)
             * edge_fade(kFrontDepth - y);
    }
    case Path::BackWall:
    case Path::FrontThenBack:
        return edge_fade(kHalfWidth - std::abs(x_at_back()));
    }
    return 0.0;
}

} // namespace hammond::dsp::leslie_geometry
