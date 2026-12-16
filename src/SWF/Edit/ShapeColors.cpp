#include "ShapeColors.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace HookCrashers::SWF::Edit {
namespace {

constexpr std::uint16_t kDefineShape = 2, kDefineShape2 = 22, kDefineShape3 = 32, kDefineShape4 = 83;

class Bits {
public:
    Bits(const std::vector<std::uint8_t>& data, std::size_t at) : m_data(data), m_bit(at * 8) {}
    std::uint32_t U(int n) {
        std::uint32_t v = 0;
        for (int i = 0; i < n; ++i, ++m_bit) {
            if (m_bit / 8 >= m_data.size()) {
                m_ok = false;
                return 0;
            }
            v = (v << 1) | ((m_data[m_bit / 8] >> (7 - m_bit % 8)) & 1);
        }
        return v;
    }
    void Align() { m_bit = (m_bit + 7) / 8 * 8; }
    std::size_t Byte() const { return m_bit / 8; }
    void Seek(std::size_t byte) { m_bit = byte * 8; }
    bool Ok() const { return m_ok; }

private:
    const std::vector<std::uint8_t>& m_data;
    std::size_t m_bit;
    bool m_ok = true;
};

void SkipRect(Bits& b) {
    const int n = static_cast<int>(b.U(5));
    b.U(4 * n);
    b.Align();
}

void SkipMatrix(Bits& b) {
    if (b.U(1)) b.U(2 * static_cast<int>(b.U(5)));
    if (b.U(1)) b.U(2 * static_cast<int>(b.U(5)));
    b.U(2 * static_cast<int>(b.U(5)));
    b.Align();
}

// Offsets of every color of the FILLSTYLEARRAY + LINESTYLEARRAY at byte `at`;
// `at` is moved past them.
bool StyleArrayColors(const std::vector<std::uint8_t>& p, int shape, std::size_t& at, std::vector<std::size_t>& out) {
    Bits b(p, at);
    const std::size_t colorSize = shape >= 3 ? 4 : 3;
    auto need = [&p](std::size_t end) { return end <= p.size(); };
    auto count = [&](int& n) {
        if (!need(at + 1)) return false;
        n = p[at++];
        if (n == 0xFF && shape >= 2) {
            if (!need(at + 2)) return false;
            n = p[at] | (p[at + 1] << 8);
            at += 2;
        }
        return true;
    };
    int fills = 0;
    if (!count(fills)) return false;
    for (int i = 0; i < fills; ++i) {
        if (!need(at + 1)) return false;
        const int type = p[at++];
        if (type == 0x00) {
            if (!need(at + colorSize)) return false;
            out.push_back(at);
            at += colorSize;
        } else if (type == 0x10 || type == 0x12 || type == 0x13) {
            b.Seek(at);
            SkipMatrix(b);
            if (!b.Ok()) return false;
            at = b.Byte();
            if (!need(at + 1)) return false;
            const int n = p[at++] & 0x0F;
            for (int k = 0; k < n; ++k) {
                if (!need(at + 1 + colorSize)) return false;
                out.push_back(at + 1);
                at += 1 + colorSize;
            }
            if (type == 0x13) at += 2;
        } else if (type >= 0x40 && type <= 0x43) {
            at += 2;
            b.Seek(at);
            SkipMatrix(b);
            if (!b.Ok()) return false;
            at = b.Byte();
        } else {
            return false;
        }
    }
    int lines = 0;
    if (!count(lines)) return false;
    for (int i = 0; i < lines; ++i) {
        if (shape < 4) {
            if (!need(at + 2 + colorSize)) return false;
            out.push_back(at + 2);
            at += 2 + colorSize;
            continue;
        }
        if (!need(at + 4)) return false;
        at += 2; // width
        const int first = p[at];
        at += 2;
        if (((first >> 4) & 3) == 2) at += 2; // miter limit
        if (first & 0x08) {                    // fill instead of a color: solid only
            if (!need(at + 1) || p[at++] != 0x00) return false;
        }
        if (!need(at + 4)) return false;
        out.push_back(at);
        at += 4;
    }
    return true;
}

// Offsets of every color of the shape: the style table at the start and the
// new style tables of the style-change records.
bool ShapeColorOffsets(const std::vector<std::uint8_t>& p, int shape, std::vector<std::size_t>& out) {
    Bits b(p, 2);
    SkipRect(b);
    if (shape == 4) {
        SkipRect(b);
        b.U(8);
    }
    if (!b.Ok()) return false;
    std::size_t at = b.Byte();
    if (!StyleArrayColors(p, shape, at, out) || at >= p.size()) return false;
    int fillBits = p[at] >> 4, lineBits = p[at] & 0x0F;
    Bits r(p, at + 1);
    while (true) {
        if (!r.Ok()) return false;
        if (r.U(1)) { // edge
            const bool straight = r.U(1);
            const int bits = static_cast<int>(r.U(4)) + 2;
            if (straight) {
                if (r.U(1)) r.U(2 * bits);
                else r.U(1 + bits);
            } else {
                r.U(4 * bits);
            }
            continue;
        }
        const std::uint32_t flags = r.U(5);
        if (flags == 0) return r.Ok(); // end of shape
        if (flags & 0x01) r.U(2 * static_cast<int>(r.U(5)));
        if (flags & 0x02) r.U(fillBits);
        if (flags & 0x04) r.U(fillBits);
        if (flags & 0x08) r.U(lineBits);
        if (flags & 0x10) {
            r.Align();
            std::size_t next = r.Byte();
            if (!StyleArrayColors(p, shape, next, out) || next >= p.size()) return false;
            fillBits = p[next] >> 4;
            lineBits = p[next] & 0x0F;
            r.Seek(next + 1);
        }
    }
}

struct Hsv {
    double h = 0, s = 0, v = 0;
};

Hsv ToHsv(const Rgb& c) {
    const double r = c.r / 255.0, g = c.g / 255.0, b = c.b / 255.0;
    const double max = std::max({r, g, b}), min = std::min({r, g, b}), delta = max - min;
    Hsv out;
    out.v = max;
    out.s = max > 0 ? delta / max : 0;
    if (delta > 0) {
        double h = max == r ? std::fmod((g - b) / delta, 6.0) : max == g ? (b - r) / delta + 2 : (r - g) / delta + 4;
        h *= 60;
        out.h = h < 0 ? h + 360 : h;
    }
    return out;
}

Rgb ToRgb(Hsv in) {
    in.s = std::clamp(in.s, 0.0, 1.0);
    in.v = std::clamp(in.v, 0.0, 1.0);
    const double c = in.v * in.s, h = std::fmod(in.h, 360.0) / 60, x = c * (1 - std::fabs(std::fmod(h, 2.0) - 1));
    double r = 0, g = 0, b = 0;
    if (h < 1) r = c, g = x;
    else if (h < 2) r = x, g = c;
    else if (h < 3) g = c, b = x;
    else if (h < 4) g = x, b = c;
    else if (h < 5) r = x, b = c;
    else r = c, b = x;
    const double m = in.v - c;
    auto byte = [](double v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
    return {byte(r + m), byte(g + m), byte(b + m)};
}

double HueDistance(double a, double b) {
    const double d = std::fabs(a - b);
    return std::min(d, 360 - d);
}

constexpr double kPi = 3.14159265358979323846;
constexpr double kMinSaturation = 0.25;
constexpr double kHueRange = 45;
// Dark outlines are not the main color.
constexpr double kMinMainValue = 0.3;

} // namespace

bool IsShapeTag(const Tag& tag) {
    return tag.code == kDefineShape || tag.code == kDefineShape2 || tag.code == kDefineShape3 ||
           tag.code == kDefineShape4;
}

bool EditShapeColors(Tag& shape, const std::function<void(Rgb&)>& edit) {
    if (!IsShapeTag(shape)) return false;
    const int version = shape.code == kDefineShape ? 1 : shape.code == kDefineShape2 ? 2 : shape.code == kDefineShape3 ? 3 : 4;
    std::vector<std::size_t> offsets;
    if (!ShapeColorOffsets(shape.payload, version, offsets)) return false;
    for (const std::size_t at : offsets) {
        Rgb color {shape.payload[at], shape.payload[at + 1], shape.payload[at + 2]};
        edit(color);
        shape.payload[at] = color.r;
        shape.payload[at + 1] = color.g;
        shape.payload[at + 2] = color.b;
    }
    return true;
}

HueMap::HueMap(const std::vector<Rgb>& samples, Rgb target) {
    // Most common saturated hue, in 15-degree buckets.
    std::array<int, 24> buckets {};
    for (const Rgb& c : samples) {
        const Hsv hsv = ToHsv(c);
        if (hsv.s >= kMinSaturation && hsv.v >= kMinMainValue) ++buckets[static_cast<std::size_t>(hsv.h / 15) % 24];
    }
    const auto top = std::max_element(buckets.begin(), buckets.end());
    if (*top == 0) return;
    const double center = (static_cast<double>(top - buckets.begin()) + 0.5) * 15;
    double x = 0, y = 0, sat = 0, val = 0;
    int n = 0;
    for (const Rgb& c : samples) {
        const Hsv hsv = ToHsv(c);
        if (hsv.s < kMinSaturation || hsv.v < kMinMainValue || HueDistance(hsv.h, center) > 15) continue;
        x += std::cos(hsv.h * kPi / 180);
        y += std::sin(hsv.h * kPi / 180);
        sat += hsv.s;
        val += hsv.v;
        ++n;
    }
    double hue = std::atan2(y, x) * 180 / kPi;
    m_hue = hue < 0 ? hue + 360 : hue;
    m_sat = sat / n;
    m_val = val / n;
    const Hsv t = ToHsv(target);
    m_targetHue = t.h;
    m_targetSat = t.s;
    m_targetVal = t.v;
    m_valid = m_sat > 0 && m_val > 0;
}

void HueMap::Apply(Rgb& color) const {
    if (!m_valid) return;
    Hsv hsv = ToHsv(color);
    if (hsv.s < kMinSaturation || HueDistance(hsv.h, m_hue) > kHueRange) return;
    hsv.h = m_targetHue;
    hsv.s *= m_targetSat / m_sat;
    hsv.v *= m_targetVal / m_val;
    color = ToRgb(hsv);
}

} // namespace HookCrashers::SWF::Edit
