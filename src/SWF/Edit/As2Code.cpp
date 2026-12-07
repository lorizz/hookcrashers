#include "As2Code.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace HookCrashers::SWF::As2 {
namespace {

std::uint16_t U16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }

const char* OpName(std::uint8_t code) {
    switch (code) {
    case 0x00: return "End";
    case 0x04: return "NextFrame";
    case 0x05: return "PrevFrame";
    case 0x06: return "Play";
    case 0x07: return "Stop";
    case 0x08: return "ToggleQuality";
    case 0x09: return "StopSounds";
    case 0x0A: return "Add";
    case 0x0B: return "Subtract";
    case 0x0C: return "Multiply";
    case 0x0D: return "Divide";
    case 0x0E: return "Equals";
    case 0x0F: return "Less";
    case 0x10: return "And";
    case 0x11: return "Or";
    case 0x12: return "Not";
    case 0x13: return "StringEquals";
    case 0x14: return "StringLength";
    case 0x15: return "StringExtract";
    case 0x17: return "Pop";
    case 0x18: return "ToInteger";
    case 0x1C: return "GetVariable";
    case 0x1D: return "SetVariable";
    case 0x20: return "SetTarget2";
    case 0x21: return "StringAdd";
    case 0x22: return "GetProperty";
    case 0x23: return "SetProperty";
    case 0x24: return "CloneSprite";
    case 0x25: return "RemoveSprite";
    case 0x26: return "Trace";
    case 0x27: return "StartDrag";
    case 0x28: return "EndDrag";
    case 0x29: return "StringLess";
    case 0x2A: return "Throw";
    case 0x2B: return "CastOp";
    case 0x2C: return "ImplementsOp";
    case 0x30: return "RandomNumber";
    case 0x31: return "MBStringLength";
    case 0x32: return "CharToAscii";
    case 0x33: return "AsciiToChar";
    case 0x34: return "GetTime";
    case 0x35: return "MBStringExtract";
    case 0x36: return "MBCharToAscii";
    case 0x37: return "MBAsciiToChar";
    case 0x3A: return "Delete";
    case 0x3B: return "Delete2";
    case 0x3C: return "DefineLocal";
    case 0x3D: return "CallFunction";
    case 0x3E: return "Return";
    case 0x3F: return "Modulo";
    case 0x40: return "NewObject";
    case 0x41: return "DefineLocal2";
    case 0x42: return "InitArray";
    case 0x43: return "InitObject";
    case 0x44: return "TypeOf";
    case 0x45: return "TargetPath";
    case 0x46: return "Enumerate";
    case 0x47: return "Add2";
    case 0x48: return "Less2";
    case 0x49: return "Equals2";
    case 0x4A: return "ToNumber";
    case 0x4B: return "ToString";
    case 0x4C: return "PushDuplicate";
    case 0x4D: return "StackSwap";
    case 0x4E: return "GetMember";
    case 0x4F: return "SetMember";
    case 0x50: return "Increment";
    case 0x51: return "Decrement";
    case 0x52: return "CallMethod";
    case 0x53: return "NewMethod";
    case 0x54: return "InstanceOf";
    case 0x55: return "Enumerate2";
    case 0x60: return "BitAnd";
    case 0x61: return "BitOr";
    case 0x62: return "BitXor";
    case 0x63: return "BitLShift";
    case 0x64: return "BitRShift";
    case 0x65: return "BitURShift";
    case 0x66: return "StrictEquals";
    case 0x67: return "Greater";
    case 0x68: return "StringGreater";
    case 0x69: return "Extends";
    case 0x81: return "GotoFrame";
    case 0x83: return "GetURL";
    case 0x87: return "StoreRegister";
    case 0x88: return "ConstantPool";
    case 0x8A: return "WaitForFrame";
    case 0x8B: return "SetTarget";
    case 0x8C: return "GoToLabel";
    case 0x8D: return "WaitForFrame2";
    case 0x8E: return "DefineFunction2";
    case 0x8F: return "Try";
    case 0x94: return "With";
    case 0x96: return "Push";
    case 0x99: return "Jump";
    case 0x9A: return "GetURL2";
    case 0x9B: return "DefineFunction";
    case 0x9D: return "If";
    case 0x9E: return "Call";
    case 0x9F: return "GotoFrame2";
    case 0xA0: case 0xA1: case 0xA2: case 0xA3: return "Push";
    default: return nullptr;
    }
}

std::string Number(double value) {
    char buffer[64];
    if (std::isfinite(value) && std::floor(value) == value && std::fabs(value) < 1e15) {
        std::snprintf(buffer, sizeof(buffer), "%lld", static_cast<long long>(value));
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.17g", value);
    }
    return buffer;
}

std::string Quote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\\' || c == '\'') out += '\\';
        if (c == '\n') { out += "\\n"; continue; }
        out += c;
    }
    return out + "'";
}

bool ReadCString(const std::vector<std::uint8_t>& data, std::size_t& at, std::string& out) {
    const auto* begin = data.data() + at;
    const void* zero = std::memchr(begin, 0, data.size() - at);
    if (!zero) return false;
    const std::size_t length = static_cast<const std::uint8_t*>(zero) - begin;
    out.assign(reinterpret_cast<const char*>(begin), length);
    at += length + 1;
    return true;
}

std::string DescribePush(const std::vector<std::uint8_t>& d, const std::vector<std::string>& pool) {
    std::string out = "Push";
    std::size_t p = 0;
    bool first = true;
    while (p < d.size()) {
        out += first ? " " : ", ";
        first = false;
        const std::uint8_t type = d[p++];
        auto need = [&](std::size_t n) { return p + n <= d.size(); };
        switch (type) {
        case 0: {
            std::string s;
            if (!ReadCString(d, p, s)) return out + "<bad>";
            out += Quote(s);
            break;
        }
        case 1: {
            if (!need(4)) return out + "<bad>";
            float f;
            std::memcpy(&f, &d[p], 4);
            p += 4;
            out += Number(f);
            break;
        }
        case 2: out += "null"; break;
        case 3: out += "undefined"; break;
        case 4:
            if (!need(1)) return out + "<bad>";
            out += "r" + std::to_string(d[p++]);
            break;
        case 5:
            if (!need(1)) return out + "<bad>";
            out += d[p++] ? "true" : "false";
            break;
        case 6: {
            if (!need(8)) return out + "<bad>";
            std::uint8_t swapped[8];
            std::memcpy(swapped, &d[p + 4], 4);
            std::memcpy(swapped + 4, &d[p], 4);
            double v;
            std::memcpy(&v, swapped, 8);
            p += 8;
            out += Number(v);
            break;
        }
        case 7: {
            if (!need(4)) return out + "<bad>";
            std::int32_t v;
            std::memcpy(&v, &d[p], 4);
            p += 4;
            out += Number(v);
            break;
        }
        case 8:
        case 9: {
            std::size_t index;
            if (type == 8) {
                if (!need(1)) return out + "<bad>";
                index = d[p++];
            } else {
                if (!need(2)) return out + "<bad>";
                index = U16(&d[p]);
                p += 2;
            }
            out += index < pool.size() ? Quote(pool[index]) : "c" + std::to_string(index);
            break;
        }
        default: return out + "<bad>";
        }
    }
    return out;
}

std::string DescribeFunction(const Action& a) {
    const auto& d = a.data;
    std::size_t p = 0;
    std::string name;
    if (!ReadCString(d, p, name) || p + 2 > d.size()) return OpName(a.code);
    const std::uint16_t count = U16(&d[p]);
    p += 2;
    if (a.code == DefineFunction2) p += 3; // register count, flags
    std::string out = std::string(OpName(a.code)) + " " + name + "(";
    for (std::uint16_t i = 0; i < count; ++i) {
        if (a.code == DefineFunction2) ++p; // register
        std::string param;
        if (p > d.size() || !ReadCString(d, p, param)) break;
        out += (i ? ", " : "") + param;
    }
    return out + ")";
}

} // namespace

int OpcodeByName(const std::string& name) {
    if (name == "Push") return Push;
    for (int code = 0; code < 0xA0; ++code) {
        const char* known = OpName(static_cast<std::uint8_t>(code));
        if (known && name == known) return code;
    }
    return -1;
}

bool IsPush(std::uint8_t code) { return code == Push || (code >= 0xA0 && code <= 0xA3); }
bool IsFunction(std::uint8_t code) { return code == DefineFunction || code == DefineFunction2; }

std::string Describe(const Action& a, const std::vector<std::string>& pool) {
    if (IsPush(a.code)) return DescribePush(a.data, pool);
    if (IsFunction(a.code)) return DescribeFunction(a);
    const char* name = OpName(a.code);
    std::string out = name ? name : "Op" + [&] { char b[4]; std::snprintf(b, 4, "%02X", a.code); return std::string(b); }();
    if (a.code == If || a.code == Jump || a.code == ConstantPool) return out;
    if (a.code == 0x87 && a.data.size() == 1) return out + " r" + std::to_string(a.data[0]);
    if (a.code == 0x8C || a.code == 0x83) {
        std::size_t p = 0;
        std::string s;
        if (ReadCString(a.data, p, s)) return out + " " + Quote(s);
    }
    if (a.code == 0x81 && a.data.size() == 2) return out + " " + std::to_string(U16(a.data.data()));
    if (!a.data.empty()) {
        out += " ";
        char b[4];
        for (auto byte : a.data) { std::snprintf(b, 4, "%02x", byte); out += b; }
    }
    return out;
}

Action MakeAction(std::uint8_t code, std::vector<std::uint8_t> data) {
    Action a;
    a.code = code;
    a.data = std::move(data);
    if (code == If || code == Jump) a.data.assign(2, 0);
    a.text = Describe(a, {});
    return a;
}

bool Code::Decode(const std::uint8_t* bytes, std::size_t size, std::string& error) {
    actions.clear();
    trailer.clear();
    std::vector<std::size_t> starts;
    std::vector<long> branchBytes;   // per action: destination byte or -1
    std::vector<long> bodyEndBytes;  // per action: body end byte or -1
    std::vector<std::string> pool;
    std::size_t p = 0;
    long openBodyEnd = -1;
    bool ended = false;
    while (p < size) {
        Action a;
        const std::size_t start = p;
        a.code = bytes[p++];
        if (a.code >= 0x80) {
            if (p + 2 > size) { error = "truncated action header"; return false; }
            const std::uint16_t length = U16(bytes + p);
            p += 2;
            if (p + length > size) { error = "truncated action data"; return false; }
            a.data.assign(bytes + p, bytes + p + length);
            p += length;
        }
        long branch = -1, bodyEnd = -1;
        if (a.code == If || a.code == Jump) {
            if (a.data.size() != 2) { error = "bad branch"; return false; }
            const auto offset = static_cast<std::int16_t>(U16(a.data.data()));
            branch = static_cast<long>(p) + offset;
        } else if (IsFunction(a.code)) {
            if (a.data.size() < 2) { error = "bad function"; return false; }
            bodyEnd = static_cast<long>(p) + U16(&a.data[a.data.size() - 2]);
            if (bodyEnd > static_cast<long>(size)) { error = "function body past the end"; return false; }
        } else if (a.code == Try || a.code == With) {
            error = "Try/With blocks are not supported";
            return false;
        } else if (a.code == ConstantPool) {
            pool.clear();
            if (a.data.size() < 2) { error = "bad constant pool"; return false; }
            std::size_t q = 2;
            for (std::uint16_t i = 0, n = U16(a.data.data()); i < n; ++i) {
                std::string s;
                if (!ReadCString(a.data, q, s)) { error = "bad constant pool string"; return false; }
                pool.push_back(std::move(s));
            }
        }
        a.text = Describe(a, pool);
        starts.push_back(start);
        branchBytes.push_back(branch);
        bodyEndBytes.push_back(bodyEnd);
        actions.push_back(std::move(a));
        if (bodyEnd >= 0) openBodyEnd = (std::max)(openBodyEnd, bodyEnd);
        // An End inside a function body (the game has some) does not end the block.
        if (actions.back().code == End && static_cast<long>(p) > openBodyEnd) {
            ended = true;
            break;
        }
    }
    if (!ended) {
        error = "missing End";
        return false;
    }
    trailer.assign(bytes + p, bytes + size);
    std::map<long, int> indexOf;
    for (std::size_t i = 0; i < starts.size(); ++i) indexOf[static_cast<long>(starts[i])] = static_cast<int>(i);
    indexOf[static_cast<long>(size)] = static_cast<int>(actions.size());
    for (std::size_t i = 0; i < actions.size(); ++i) {
        for (auto [bytesValue, field] : {std::pair<long, int*> {branchBytes[i], &actions[i].target},
                                         std::pair<long, int*> {bodyEndBytes[i], &actions[i].bodyEnd}}) {
            if (bytesValue < 0) continue;
            const auto found = indexOf.find(bytesValue);
            if (found == indexOf.end()) {
                error = "branch or body end inside an action";
                return false;
            }
            *field = found->second;
        }
    }
    return true;
}

std::vector<std::uint8_t> Code::Encode() const {
    const std::size_t n = actions.size();
    std::vector<std::size_t> position(n + 1, 0);
    for (std::size_t i = 0; i < n; ++i) {
        const Action& a = actions[i];
        position[i + 1] = position[i] + (a.code >= 0x80 ? 3 + a.data.size() : 1);
    }
    std::vector<std::uint8_t> out;
    out.reserve(position[n]);
    for (std::size_t i = 0; i < n; ++i) {
        const Action& a = actions[i];
        std::vector<std::uint8_t> data = a.data;
        if ((a.code == If || a.code == Jump) && a.target >= 0) {
            const long offset = static_cast<long>(position[a.target]) - static_cast<long>(position[i + 1]);
            data.assign({static_cast<std::uint8_t>(offset & 0xFF), static_cast<std::uint8_t>((offset >> 8) & 0xFF)});
        } else if (IsFunction(a.code) && a.bodyEnd >= 0 && data.size() >= 2) {
            const std::size_t bodySize = position[a.bodyEnd] - position[i + 1];
            data[data.size() - 2] = static_cast<std::uint8_t>(bodySize & 0xFF);
            data[data.size() - 1] = static_cast<std::uint8_t>((bodySize >> 8) & 0xFF);
        }
        out.push_back(a.code);
        if (a.code >= 0x80) {
            out.push_back(static_cast<std::uint8_t>(data.size() & 0xFF));
            out.push_back(static_cast<std::uint8_t>((data.size() >> 8) & 0xFF));
            out.insert(out.end(), data.begin(), data.end());
        }
    }
    out.insert(out.end(), trailer.begin(), trailer.end());
    return out;
}

std::string Code::FunctionName(const Action& action) {
    if (!IsFunction(action.code)) return {};
    std::size_t p = 0;
    std::string name;
    ReadCString(action.data, p, name);
    return name;
}

int Code::FindFunction(const std::string& name) const {
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (IsFunction(actions[i].code) && FunctionName(actions[i]) == name) return static_cast<int>(i);
    }
    return -1;
}

int Code::Find(const std::vector<std::string>& pattern, int from, int to) const {
    const int limit = to < 0 ? static_cast<int>(actions.size()) : to;
    const int length = static_cast<int>(pattern.size());
    if (length == 0) return -1;
    for (int i = (std::max)(0, from); i + length <= limit; ++i) {
        bool match = true;
        for (int k = 0; k < length && match; ++k) {
            match = pattern[k] == "*" || actions[i + k].text == pattern[k];
        }
        if (match) return i;
    }
    return -1;
}

void Code::Insert(int at, std::vector<Action> inserted, bool branchesToInserted) {
    const int count = static_cast<int>(inserted.size());
    if (count == 0) return;
    for (Action& a : actions) {
        if (a.target >= 0 && (a.target > at || (a.target == at && !branchesToInserted))) a.target += count;
    }
    for (std::size_t i = 0; i < actions.size(); ++i) {
        Action& a = actions[i];
        if (a.bodyEnd < 0) continue;
        if (static_cast<int>(i) >= at || a.bodyEnd > at) a.bodyEnd += count;
    }
    for (Action& a : inserted) {
        if (a.target >= 0) a.target += at;
        if (a.bodyEnd >= 0) a.bodyEnd += at;
    }
    actions.insert(actions.begin() + at, inserted.begin(), inserted.end());
}

void Code::InsertAtFunctionEnd(int function, std::vector<Action> inserted) {
    const int at = actions[function].bodyEnd;
    const int count = static_cast<int>(inserted.size());
    Insert(at, std::move(inserted), false);
    for (int i = 0; i <= function; ++i) {
        if (actions[i].bodyEnd == at) actions[i].bodyEnd += count; // this function and enclosing ones ending here
    }
}

void Code::Replace(int from, int to, std::vector<Action> replacement) {
    const int count = static_cast<int>(replacement.size());
    const int delta = count - (to - from);
    auto map = [&](int index) {
        if (index < from) return index;
        if (index >= to) return index + delta;
        return from;
    };
    std::vector<Action> kept;
    kept.reserve(actions.size() + count);
    for (int i = 0; i < static_cast<int>(actions.size()); ++i) {
        if (i == from) {
            for (Action& a : replacement) {
                if (a.target >= 0) a.target += from;
                if (a.bodyEnd >= 0) a.bodyEnd += from;
                kept.push_back(std::move(a));
            }
        }
        if (i >= from && i < to) continue;
        Action a = std::move(actions[i]);
        if (a.target >= 0) a.target = map(a.target);
        if (a.bodyEnd >= 0) a.bodyEnd = (a.bodyEnd > from && a.bodyEnd < to) ? from + count : map(a.bodyEnd);
        kept.push_back(std::move(a));
    }
    if (from >= static_cast<int>(actions.size())) {
        for (Action& a : replacement) {
            if (a.target >= 0) a.target += from;
            if (a.bodyEnd >= 0) a.bodyEnd += from;
            kept.push_back(std::move(a));
        }
    }
    actions.swap(kept);
}

std::vector<std::string> Code::Lines() const {
    std::vector<std::string> lines;
    lines.reserve(actions.size());
    for (const Action& a : actions) lines.push_back(a.text);
    return lines;
}

} // namespace HookCrashers::SWF::As2
