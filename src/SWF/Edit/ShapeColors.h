#pragma once

// Colors of DefineShape/DefineShape2/3/4 tags: solid and gradient fills and
// line colors of the style table at the start of the shape (the one that holds
// the colors of almost every shape; style tables inside the records are not
// read). Platform independent, unit tested.
#include "SwfMovie.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace HookCrashers::SWF::Edit {

struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
};

// Calls `edit` on every color of the shape's first style table; the tag is
// changed in place. False when the shape cannot be read (nothing is changed).
bool EditShapeColors(Tag& shape, const std::function<void(Rgb&)>& edit);
bool IsShapeTag(const Tag& tag);

// Maps the art's own main color to `target`: colors with the main color's hue
// (within 15 degrees, saturation 25% or more) get the target hue, and their
// saturation and brightness scaled so the main color becomes `target`. Greys,
// whites, blacks and other hues stay.
class HueMap {
public:
    // `samples`: every color of the art; the most common saturated hue is the main one.
    HueMap(const std::vector<Rgb>& samples, Rgb target);
    bool Valid() const { return m_valid; }
    void Apply(Rgb& color) const;

private:
    bool m_valid = false;
    double m_hue = 0, m_sat = 1, m_val = 1;            // main color of the art
    double m_targetHue = 0, m_targetSat = 1, m_targetVal = 1;
};

} // namespace HookCrashers::SWF::Edit
