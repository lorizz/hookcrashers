#pragma once

// Plain types of the Movie API (platform independent; see docs/movie-api.md).
#include <cstdint>

struct HookCrashersMovie; // opaque: one movie being patched

// 2x3 matrix: scale/rotate-skew (1.0 = 100%) and translation in pixels.
struct HookCrashersMatrix {
    double scaleX = 1, scaleY = 1, rotate0 = 0, rotate1 = 0;
    double translateX = 0, translateY = 0;
};

// Color transform: channel = channel * multiply + add (r, g, b, a order;
// multiply 1.0 = unchanged, add in 0..255 units).
struct HookCrashersColorTransform {
    double multiply[4] = {1, 1, 1, 1};
    double add[4] = {0, 0, 0, 0};
};

// One PlaceObject2 of a timeline.
struct HookCrashersPlacement {
    std::uint16_t depth = 0;       // 0 when adding: first free depth
    std::uint16_t characterId = 0; // 0: none (a "move" of an existing depth)
    std::uint8_t hasMatrix = 0;
    std::uint8_t move = 0;
    HookCrashersMatrix matrix;
    char name[64] = {};            // instance name ("" = unnamed)
    std::uint8_t hasColorTransform = 0;
    HookCrashersColorTransform colorTransform;
};

// A solid polygon: `pointCount` (x, y) pairs in pixels, color 0xRRGGBBAA.
struct HookCrashersPolygon {
    const float* points = nullptr;
    std::uint32_t pointCount = 0;
    std::uint32_t rgba = 0xFFFFFFFF;
};
