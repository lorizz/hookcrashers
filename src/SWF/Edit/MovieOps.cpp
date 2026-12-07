#include "MovieOps.h"

#include "As2Assembler.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace HookCrashers::SWF::Edit {
namespace {

std::string Trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r");
    return s.substr(a, b - a + 1);
}

// Index of the match (absolute) inside the body of `function`.
bool Locate(const As2::Code& code, int function, const std::vector<std::string>& pattern, int occurrence,
            int& match, std::string& error) {
    const int begin = function + 1, end = code.actions[function].bodyEnd;
    std::vector<int> matches;
    for (int at = begin; (at = code.Find(pattern, at, end)) >= 0; ++at) matches.push_back(at);
    if (matches.empty()) {
        error = "pattern not found in " + As2::Code::FunctionName(code.actions[function]);
        return false;
    }
    if (occurrence == 0) {
        if (matches.size() != 1) {
            error = "pattern matches " + std::to_string(matches.size()) + " times in " +
                    As2::Code::FunctionName(code.actions[function]) + " (pass an occurrence)";
            return false;
        }
        match = matches[0];
        return true;
    }
    if (occurrence < 0 || occurrence > static_cast<int>(matches.size())) {
        error = "pattern occurrence " + std::to_string(occurrence) + " not found (" + std::to_string(matches.size()) + " matches)";
        return false;
    }
    match = matches[occurrence - 1];
    return true;
}

bool ReplaceRange(As2::Code& c, int f, int from, int to, const std::vector<As2::Action>& actions, std::string& error) {
    if (from <= f || to > c.actions[f].bodyEnd || from > to) {
        error = "replaced range leaves " + As2::Code::FunctionName(c.actions[f]);
        return false;
    }
    for (int i = from; i < to; ++i) {
        if (As2::IsFunction(c.actions[i].code) && c.actions[i].bodyEnd > to) {
            error = "replaced range splits a nested function";
            return false;
        }
    }
    for (int i = f + 1; i < c.actions[f].bodyEnd; ++i) {
        if (i >= from && i < to) continue;
        if (c.actions[i].target > from && c.actions[i].target < to) {
            error = "a branch outside the replaced range jumps into it";
            return false;
        }
    }
    c.Replace(from, to, actions);
    return true;
}

} // namespace

std::vector<std::string> SplitPattern(const std::string& pattern) {
    std::vector<std::string> lines;
    std::stringstream in(pattern);
    for (std::string line; std::getline(in, line);) {
        line = Trim(line);
        if (!line.empty()) lines.push_back(line);
    }
    return lines;
}

bool InsertCode(Movie& movie, const std::string& function, const std::string& pattern, int occurrence,
                int offset, const std::string& code, std::string& error) {
    std::vector<As2::Action> actions;
    if (!As2::Assemble(code, actions, error)) return false;
    const auto lines = SplitPattern(pattern);
    return movie.EditFunction(function, [&](As2::Code& c, int f) {
        const int begin = f + 1, end = c.actions[f].bodyEnd;
        int at;
        if (lines.empty()) {
            if (offset == -1) {
                c.InsertAtFunctionEnd(f, actions);
                return true;
            }
            at = begin + offset;
        } else {
            int match;
            if (!Locate(c, f, lines, occurrence, match, error)) return false;
            at = match + offset;
        }
        if (at < begin || at > end) {
            error = "insert position outside " + function;
            return false;
        }
        if (at == end) c.InsertAtFunctionEnd(f, actions);
        else c.Insert(at, actions);
        return true;
    }, error);
}

bool ReplaceCode(Movie& movie, const std::string& function, const std::string& pattern, int occurrence,
                 int offset, int count, const std::string& code, std::string& error) {
    std::vector<As2::Action> actions;
    if (!As2::Assemble(code, actions, error)) return false;
    const auto lines = SplitPattern(pattern);
    if (lines.empty()) {
        error = "ReplaceCode needs a pattern";
        return false;
    }
    const int length = count < 0 ? static_cast<int>(lines.size()) : count;
    return movie.EditFunction(function, [&](As2::Code& c, int f) {
        int match;
        if (!Locate(c, f, lines, occurrence, match, error)) return false;
        return ReplaceRange(c, f, match + offset, match + offset + length, actions, error);
    }, error);
}

bool ReplaceBetween(Movie& movie, const std::string& function, const std::string& startPattern, int occurrence,
                    const std::string& endPattern, const std::string& code, std::string& error) {
    std::vector<As2::Action> actions;
    if (!As2::Assemble(code, actions, error)) return false;
    const auto start = SplitPattern(startPattern), end = SplitPattern(endPattern);
    if (start.empty() || end.empty()) {
        error = "ReplaceBetween needs two patterns";
        return false;
    }
    return movie.EditFunction(function, [&](As2::Code& c, int f) {
        int from;
        if (!Locate(c, f, start, occurrence, from, error)) return false;
        const int to = c.Find(end, from + static_cast<int>(start.size()), c.actions[f].bodyEnd);
        if (to < 0) {
            error = "end pattern not found after the start pattern in " + function;
            return false;
        }
        return ReplaceRange(c, f, from, to, actions, error);
    }, error);
}

bool AppendCode(Movie& movie, const std::string& besideFunction, const std::string& code, std::string& error) {
    std::vector<As2::Action> actions;
    if (!As2::Assemble(code, actions, error)) return false;
    bool found = false;
    const bool done = movie.EditCode([&](As2::Code& c, bool& changed) {
        if (c.FindFunction(besideFunction) < 0) return false;
        found = true;
        // The block's own End is the last action outside every function.
        int end = static_cast<int>(c.actions.size()) - 1;
        c.Insert(end, actions, false);
        changed = true;
        return true;
    }, error);
    if (!found) error = "function " + besideFunction + " not found";
    return done && found;
}

std::vector<std::uint8_t> BuildShape(std::uint16_t id, const std::vector<Polygon>& polygons) {
    double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
    for (const Polygon& p : polygons) {
        for (std::size_t i = 0; i + 1 < p.points.size(); i += 2) {
            minX = (std::min)(minX, p.points[i]);
            maxX = (std::max)(maxX, p.points[i]);
            minY = (std::min)(minY, p.points[i + 1]);
            maxY = (std::max)(maxY, p.points[i + 1]);
        }
    }
    if (polygons.empty() || minX > maxX) minX = minY = maxX = maxY = 0;
    auto twips = [](double v) { return static_cast<std::int32_t>(std::lround(v * 20.0)); };
    auto bits = [](std::int32_t v) {
        std::uint32_t m = v < 0 ? ~static_cast<std::uint32_t>(v) : static_cast<std::uint32_t>(v);
        int n = 1;
        while (m) { ++n; m >>= 1; }
        return n;
    };
    struct Writer {
        std::vector<std::uint8_t> out;
        int bit = 0;
        void U(std::uint32_t v, int n) {
            for (int i = n - 1; i >= 0; --i) {
                if (bit == 0) out.push_back(0);
                if ((v >> i) & 1) out.back() |= static_cast<std::uint8_t>(0x80 >> bit);
                bit = (bit + 1) & 7;
            }
        }
        void Align() { bit = 0; }
        void Byte(std::uint8_t b) { Align(); out.push_back(b); }
    } w;
    w.Byte(static_cast<std::uint8_t>(id));
    w.Byte(static_cast<std::uint8_t>(id >> 8));
    // RECT
    const std::int32_t rect[4] = {twips(minX), twips(maxX), twips(minY), twips(maxY)};
    int rectBits = 1;
    for (auto v : rect) rectBits = (std::max)(rectBits, bits(v));
    w.Align();
    w.U(static_cast<std::uint32_t>(rectBits), 5);
    for (auto v : rect) w.U(static_cast<std::uint32_t>(v), rectBits);
    w.Align();
    // Fill styles (one solid RGBA per polygon), no line styles.
    const std::size_t fills = (std::min)(polygons.size(), std::size_t {254});
    w.Byte(static_cast<std::uint8_t>(fills));
    for (std::size_t i = 0; i < fills; ++i) {
        const std::uint32_t c = polygons[i].rgba;
        w.Byte(0x00);
        w.Byte(static_cast<std::uint8_t>(c >> 24));
        w.Byte(static_cast<std::uint8_t>(c >> 16));
        w.Byte(static_cast<std::uint8_t>(c >> 8));
        w.Byte(static_cast<std::uint8_t>(c));
    }
    w.Byte(0);
    int fillBits = 1;
    while ((1u << fillBits) <= fills) ++fillBits;
    w.Align();
    w.U(static_cast<std::uint32_t>(fillBits), 4);
    w.U(0, 4);
    for (std::size_t i = 0; i < fills; ++i) {
        const auto& pts = polygons[i].points;
        if (pts.size() < 6) continue;
        // StyleChange: move to the first point, fill style 0 = this polygon.
        const std::int32_t x0 = twips(pts[0]), y0 = twips(pts[1]);
        const int moveBits = (std::max)(bits(x0), bits(y0));
        w.U(0, 1);
        w.U(0x01 | 0x02, 5);
        w.U(static_cast<std::uint32_t>(moveBits), 5);
        w.U(static_cast<std::uint32_t>(x0), moveBits);
        w.U(static_cast<std::uint32_t>(y0), moveBits);
        w.U(static_cast<std::uint32_t>(i + 1), fillBits);
        std::int32_t x = x0, y = y0;
        const std::size_t count = pts.size() / 2;
        for (std::size_t k = 1; k <= count; ++k) {
            const std::size_t j = k % count; // close back to the first point
            const std::int32_t nx = twips(pts[2 * j]), ny = twips(pts[2 * j + 1]);
            const std::int32_t dx = nx - x, dy = ny - y;
            x = nx;
            y = ny;
            if (!dx && !dy) continue;
            const int n = (std::max)({bits(dx), bits(dy), 2});
            w.U(1, 1); // edge
            w.U(1, 1); // straight
            w.U(static_cast<std::uint32_t>(n - 2), 4);
            w.U(1, 1); // general line
            w.U(static_cast<std::uint32_t>(dx), n);
            w.U(static_cast<std::uint32_t>(dy), n);
        }
    }
    w.U(0, 1);
    w.U(0, 5); // end of shape
    w.Align();
    return w.out;
}

std::uint16_t AddShape(Movie& movie, const std::vector<Polygon>& polygons, std::uint16_t beforeId) {
    const std::uint16_t id = movie.AllocateId();
    if (!id) return 0;
    Tag tag;
    tag.code = 32; // DefineShape3 (RGBA)
    tag.payload = BuildShape(id, polygons);
    return movie.AddDefinition(std::move(tag), beforeId) ? id : 0;
}

std::vector<std::string> FunctionText(Movie& movie, const std::string& function, std::string& error) {
    std::vector<std::string> lines;
    movie.EditCode([&](As2::Code& c, bool&) {
        const int f = c.FindFunction(function);
        if (f < 0) return false;
        for (int i = f; i < c.actions[f].bodyEnd; ++i) {
            std::string line = std::to_string(i - f) + ": " + c.actions[i].text;
            if (c.actions[i].target >= 0) line += " -> " + std::to_string(c.actions[i].target - f);
            lines.push_back(std::move(line));
        }
        return true;
    }, error);
    if (lines.empty() && error.empty()) error = "function " + function + " not found";
    return lines;
}

} // namespace HookCrashers::SWF::Edit
