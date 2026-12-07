#include "As2Assembler.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>

namespace HookCrashers::SWF::As2 {
namespace {

std::string Trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

// Removes a // or # comment that is not inside quotes.
std::string StripComment(const std::string& line) {
    char quote = 0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quote) {
            if (c == '\\') ++i;
            else if (c == quote) quote = 0;
            continue;
        }
        if (c == '\'' || c == '"') quote = c;
        else if (c == '#' || (c == '/' && i + 1 < line.size() && line[i + 1] == '/')) return line.substr(0, i);
    }
    return line;
}

void PutU16(std::vector<std::uint8_t>& out, unsigned v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
}
void PutString(std::vector<std::uint8_t>& out, const std::string& s) {
    out.insert(out.end(), s.begin(), s.end());
    out.push_back(0);
}

bool ParseRegister(const std::string& s, int& reg) {
    if (s.size() < 2 || s[0] != 'r') return false;
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    reg = std::atoi(s.c_str() + 1);
    return reg >= 0 && reg <= 255;
}

// Splits "a, 'b,c', d" at top-level commas.
std::vector<std::string> SplitValues(const std::string& text, std::string& error) {
    std::vector<std::string> values;
    std::string current;
    char quote = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            current += c;
            if (c == '\\' && i + 1 < text.size()) current += text[++i];
            else if (c == quote) quote = 0;
            continue;
        }
        if (c == '\'' || c == '"') { quote = c; current += c; continue; }
        if (c == ',') { values.push_back(Trim(current)); current.clear(); continue; }
        current += c;
    }
    if (quote) error = "unterminated string";
    if (!Trim(current).empty() || !values.empty()) values.push_back(Trim(current));
    return values;
}

bool Unquote(const std::string& token, std::string& out) {
    if (token.size() < 2 || (token[0] != '\'' && token[0] != '"') || token.back() != token[0]) return false;
    out.clear();
    for (std::size_t i = 1; i + 1 < token.size(); ++i) {
        char c = token[i];
        if (c == '\\' && i + 2 < token.size()) {
            c = token[++i];
            if (c == 'n') c = '\n';
        }
        out += c;
    }
    return true;
}

bool EncodePushValue(const std::string& token, std::vector<std::uint8_t>& data, std::string& error) {
    std::string text;
    int reg = 0;
    if (Unquote(token, text)) {
        data.push_back(0);
        PutString(data, text);
    } else if (token == "null") {
        data.push_back(2);
    } else if (token == "undefined") {
        data.push_back(3);
    } else if (token == "true" || token == "false") {
        data.push_back(5);
        data.push_back(token == "true" ? 1 : 0);
    } else if (ParseRegister(token, reg)) {
        data.push_back(4);
        data.push_back(static_cast<std::uint8_t>(reg));
    } else {
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (token.empty() || !end || *end) {
            error = "bad push value '" + token + "'";
            return false;
        }
        const bool integral = token.find_first_of(".eE") == std::string::npos && value >= -2147483648.0 && value <= 2147483647.0;
        if (integral) {
            data.push_back(7);
            const auto v = static_cast<std::int32_t>(value);
            std::uint8_t b[4];
            std::memcpy(b, &v, 4);
            data.insert(data.end(), b, b + 4);
        } else {
            data.push_back(6);
            std::uint8_t b[8];
            std::memcpy(b, &value, 8);
            data.insert(data.end(), b + 4, b + 8); // SWF doubles: high word first
            data.insert(data.end(), b, b + 4);
        }
    }
    return true;
}

// "name(a@r1, b) regs=3 flags=0x2A"
bool EncodeFunction(bool v2, const std::string& rest, std::vector<std::uint8_t>& data, std::string& error) {
    const std::size_t open = rest.find('('), close = rest.find(')');
    if (open == std::string::npos || close == std::string::npos || close < open) {
        error = "function needs name(params)";
        return false;
    }
    const std::string name = Trim(rest.substr(0, open));
    std::vector<std::string> params;
    std::stringstream list(rest.substr(open + 1, close - open - 1));
    for (std::string p; std::getline(list, p, ',');) {
        if (!Trim(p).empty()) params.push_back(Trim(p));
    }
    unsigned regs = 0, flags = 0;
    std::stringstream options(rest.substr(close + 1));
    for (std::string option; options >> option;) {
        if (!v2) { error = "DefineFunction takes no options"; return false; }
        if (option.rfind("regs=", 0) == 0) regs = static_cast<unsigned>(std::strtoul(option.c_str() + 5, nullptr, 0));
        else if (option.rfind("flags=", 0) == 0) flags = static_cast<unsigned>(std::strtoul(option.c_str() + 6, nullptr, 0));
        else { error = "unknown function option '" + option + "'"; return false; }
    }
    PutString(data, name);
    PutU16(data, static_cast<unsigned>(params.size()));
    if (v2) {
        data.push_back(static_cast<std::uint8_t>(regs));
        PutU16(data, flags);
    }
    for (const std::string& param : params) {
        std::string paramName = param;
        int reg = 0;
        const std::size_t at = param.find('@');
        if (at != std::string::npos) {
            if (!v2 || !ParseRegister(Trim(param.substr(at + 1)), reg)) {
                error = "bad parameter '" + param + "'";
                return false;
            }
            paramName = Trim(param.substr(0, at));
            if (reg >= static_cast<int>(regs)) {
                error = "parameter register r" + std::to_string(reg) + " not below regs";
                return false;
            }
        }
        if (v2) data.push_back(static_cast<std::uint8_t>(reg));
        PutString(data, paramName);
    }
    PutU16(data, 0); // body size, set by Encode
    return true;
}

} // namespace

bool Assemble(const std::string& text, std::vector<Action>& out, std::string& error) {
    std::vector<Action> actions;
    std::map<std::string, int> labels;
    std::vector<std::pair<int, std::string>> branches; // action index, label
    std::vector<int> openFunctions;
    std::stringstream lines(text);
    int number = 0;
    for (std::string raw; std::getline(lines, raw);) {
        ++number;
        const std::string line = Trim(StripComment(raw));
        if (line.empty()) continue;
        auto fail = [&](const std::string& message) {
            error = "line " + std::to_string(number) + ": " + message;
            return false;
        };
        if (line.back() == ':' && line.find(' ') == std::string::npos) {
            const std::string label = line.substr(0, line.size() - 1);
            if (labels.count(label)) return fail("duplicate label " + label);
            labels[label] = static_cast<int>(actions.size());
            continue;
        }
        const std::size_t space = line.find_first_of(" \t");
        const std::string op = line.substr(0, space);
        const std::string rest = space == std::string::npos ? "" : Trim(line.substr(space + 1));
        if (op == "EndFunction") {
            if (openFunctions.empty()) return fail("EndFunction without a function");
            actions[openFunctions.back()].bodyEnd = static_cast<int>(actions.size());
            openFunctions.pop_back();
            continue;
        }
        const int code = OpcodeByName(op);
        if (code < 0 || code == End || code == ConstantPool || code == Try || code == With) return fail("unknown or unsupported action " + op);
        std::vector<std::uint8_t> data;
        if (code == Push) {
            if (rest.empty()) return fail("Push needs values");
            std::string splitError;
            for (const std::string& value : SplitValues(rest, splitError)) {
                if (!splitError.empty()) return fail(splitError);
                if (!EncodePushValue(value, data, error)) return fail(error);
            }
        } else if (code == If || code == Jump) {
            if (rest.empty()) return fail(op + " needs a label");
            branches.push_back({static_cast<int>(actions.size()), rest});
        } else if (code == DefineFunction || code == DefineFunction2) {
            if (!EncodeFunction(code == DefineFunction2, rest, data, error)) return fail(error);
            openFunctions.push_back(static_cast<int>(actions.size()));
        } else if (code == 0x87) {
            int reg = 0;
            if (!ParseRegister(rest, reg)) return fail("StoreRegister needs r<N>");
            data.push_back(static_cast<std::uint8_t>(reg));
        } else if (code == 0x8C) {
            std::string label;
            if (!Unquote(rest, label)) return fail("GoToLabel needs a quoted label");
            PutString(data, label);
        } else if (code == 0x81) {
            PutU16(data, static_cast<unsigned>(std::strtoul(rest.c_str(), nullptr, 0)));
        } else if (!rest.empty()) {
            return fail(op + " takes no operands");
        } else if (code >= 0x80) {
            return fail(op + " needs operands this assembler does not support");
        }
        Action action = MakeAction(static_cast<std::uint8_t>(code), std::move(data));
        actions.push_back(std::move(action));
    }
    if (!openFunctions.empty()) {
        error = "missing EndFunction";
        return false;
    }
    for (const auto& [index, label] : branches) {
        const auto found = labels.find(label);
        if (found == labels.end()) {
            error = "unknown label " + label;
            return false;
        }
        actions[index].target = found->second;
    }
    for (Action& a : actions) {
        if (a.target >= 0) a.target += static_cast<int>(out.size());
        if (a.bodyEnd >= 0) a.bodyEnd += static_cast<int>(out.size());
    }
    out.insert(out.end(), actions.begin(), actions.end());
    return true;
}

} // namespace HookCrashers::SWF::As2
