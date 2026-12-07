#pragma once

// Text-level edits of a movie's ActionScript, as exposed to mods
// (HookCrashers_Movie* in the SDK). Platform independent and unit tested.
//
// `pattern`: normalized actions, one per line (as As2::Describe prints them
// and MovieFunctionText lists them), "*" matches any action. Matching is done
// inside the body of `function`. `occurrence`: 1 = first match, 2 = second...;
// 0 = the pattern must match exactly once.
#include "SwfMovie.h"

#include <string>
#include <vector>

namespace HookCrashers::SWF::Edit {

std::vector<std::string> SplitPattern(const std::string& pattern);

// Inserts assembled `code` at match + `offset` (0 = before the match,
// pattern length = after it). Empty pattern: offset 0 = start of the body,
// -1 = end of the body.
bool InsertCode(Movie& movie, const std::string& function, const std::string& pattern, int occurrence,
                int offset, const std::string& code, std::string& error);
// Replaces `count` actions starting at match + `offset` (count < 0: the
// pattern length).
bool ReplaceCode(Movie& movie, const std::string& function, const std::string& pattern, int occurrence,
                 int offset, int count, const std::string& code, std::string& error);
// Replaces everything from the match of `startPattern` up to (not including)
// the first following match of `endPattern`.
bool ReplaceBetween(Movie& movie, const std::string& function, const std::string& startPattern, int occurrence,
                    const std::string& endPattern, const std::string& code, std::string& error);
// Appends `code` (usually new functions) at the end of the action block that
// defines `besideFunction`, before its End.
bool AppendCode(Movie& movie, const std::string& besideFunction, const std::string& code, std::string& error);
// Solid polygons (points in pixels, colors 0xRRGGBBAA) as a DefineShape3.
struct Polygon {
    std::vector<double> points; // x0, y0, x1, y1, ...
    std::uint32_t rgba = 0xFFFFFFFF;
};
std::vector<std::uint8_t> BuildShape(std::uint16_t id, const std::vector<Polygon>& polygons);
// Adds the shape before the definition of `beforeId` (0: first root frame); returns its id or 0.
std::uint16_t AddShape(Movie& movie, const std::vector<Polygon>& polygons, std::uint16_t beforeId);

// "index: text" lines of the function (index 0 = the DefineFunction itself).
std::vector<std::string> FunctionText(Movie& movie, const std::string& function, std::string& error);

} // namespace HookCrashers::SWF::Edit
