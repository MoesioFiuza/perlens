#pragma once

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace perflens::scripting {

struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type{Type::Null};
    bool b{false};
    double n{0};
    std::string s;
    std::vector<Json> a;
    std::map<std::string, Json> o;

    [[nodiscard]] const Json* get(std::string_view key) const {
        if (type != Type::Object) {
            return nullptr;
        }
        const auto it = o.find(std::string(key));
        return it == o.end() ? nullptr : &it->second;
    }
    [[nodiscard]] std::string str(std::string_view key, std::string_view fallback = {}) const {
        const auto* v = get(key);
        return (v && v->type == Type::String) ? v->s : std::string(fallback);
    }
    [[nodiscard]] double num(std::string_view key, double fallback = 0) const {
        const auto* v = get(key);
        return (v && v->type == Type::Number) ? v->n : fallback;
    }
    [[nodiscard]] bool boolean(std::string_view key, bool fallback = false) const {
        const auto* v = get(key);
        if (v && v->type == Type::Bool) {
            return v->b;
        }
        return fallback;
    }
    [[nodiscard]] std::int64_t i64(std::string_view key, std::int64_t fallback = 0) const {
        return static_cast<std::int64_t>(num(key, static_cast<double>(fallback)));
    }
};

inline void json_skip(std::string_view& in) {
    while (!in.empty() && std::isspace(static_cast<unsigned char>(in.front()))) {
        in.remove_prefix(1);
    }
}

inline bool json_parse(std::string_view& in, Json& out);

inline void json_utf8(std::string& out, unsigned cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

inline bool json_hex4(std::string_view& in, unsigned& code) {
    if (in.size() < 4) {
        return false;
    }
    code = 0;
    for (int i = 0; i < 4; ++i) {
        const auto h = static_cast<unsigned char>(in[static_cast<std::size_t>(i)]);
        code <<= 4;
        if (h >= '0' && h <= '9') {
            code += static_cast<unsigned>(h - '0');
        } else if (h >= 'a' && h <= 'f') {
            code += static_cast<unsigned>(h - 'a' + 10);
        } else if (h >= 'A' && h <= 'F') {
            code += static_cast<unsigned>(h - 'A' + 10);
        } else {
            return false;
        }
    }
    in.remove_prefix(4);
    return true;
}

inline bool json_parse_string(std::string_view& in, std::string& out) {
    if (in.empty() || in.front() != '"') {
        return false;
    }
    in.remove_prefix(1);
    out.clear();
    while (!in.empty()) {
        const char c = in.front();
        in.remove_prefix(1);
        if (c == '"') {
            return true;
        }
        if (c == '\\' && !in.empty()) {
            const char e = in.front();
            in.remove_prefix(1);
            if (e == 'n') {
                out += '\n';
            } else if (e == 't') {
                out += '\t';
            } else if (e == 'r') {
                out += '\r';
            } else if (e == 'u') {
                unsigned code = 0;
                if (!json_hex4(in, code)) {
                    return false;
                }
                if (code >= 0xD800 && code <= 0xDBFF) {
                    if (in.size() < 6 || in[0] != '\\' || in[1] != 'u') {
                        return false;
                    }
                    in.remove_prefix(2);
                    unsigned low = 0;
                    if (!json_hex4(in, low) || low < 0xDC00 || low > 0xDFFF) {
                        return false;
                    }
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                } else if (code >= 0xDC00 && code <= 0xDFFF) {
                    return false;
                }
                json_utf8(out, code);
            } else {
                out += e;
            }
        } else {
            out += c;
        }
    }
    return false;
}

inline bool json_parse(std::string_view& in, Json& out) {
    json_skip(in);
    if (in.empty()) {
        return false;
    }
    if (in.front() == 'n') {
        if (in.size() < 4 || in.substr(0, 4) != "null") {
            return false;
        }
        in.remove_prefix(4);
        out = {};
        return true;
    }
    if (in.front() == 't') {
        if (in.size() < 4 || in.substr(0, 4) != "true") {
            return false;
        }
        in.remove_prefix(4);
        out.type = Json::Type::Bool;
        out.b = true;
        return true;
    }
    if (in.front() == 'f') {
        if (in.size() < 5 || in.substr(0, 5) != "false") {
            return false;
        }
        in.remove_prefix(5);
        out.type = Json::Type::Bool;
        out.b = false;
        return true;
    }
    if (in.front() == '"') {
        out.type = Json::Type::String;
        return json_parse_string(in, out.s);
    }
    if (in.front() == '[') {
        in.remove_prefix(1);
        out.type = Json::Type::Array;
        json_skip(in);
        if (!in.empty() && in.front() == ']') {
            in.remove_prefix(1);
            return true;
        }
        while (true) {
            Json item;
            if (!json_parse(in, item)) {
                return false;
            }
            out.a.push_back(std::move(item));
            json_skip(in);
            if (in.empty()) {
                return false;
            }
            if (in.front() == ',') {
                in.remove_prefix(1);
                continue;
            }
            if (in.front() == ']') {
                in.remove_prefix(1);
                return true;
            }
            return false;
        }
    }
    if (in.front() == '{') {
        in.remove_prefix(1);
        out.type = Json::Type::Object;
        json_skip(in);
        if (!in.empty() && in.front() == '}') {
            in.remove_prefix(1);
            return true;
        }
        while (true) {
            json_skip(in);
            std::string key;
            if (!json_parse_string(in, key)) {
                return false;
            }
            json_skip(in);
            if (in.empty() || in.front() != ':') {
                return false;
            }
            in.remove_prefix(1);
            Json val;
            if (!json_parse(in, val)) {
                return false;
            }
            out.o.emplace(std::move(key), std::move(val));
            json_skip(in);
            if (in.empty()) {
                return false;
            }
            if (in.front() == ',') {
                in.remove_prefix(1);
                continue;
            }
            if (in.front() == '}') {
                in.remove_prefix(1);
                return true;
            }
            return false;
        }
    }
    // from_chars é independente de LC_NUMERIC. strtod em pt_BR consome a vírgula
    // de "1,\"id\"" e invalida o JSON (handshake no Qt).
    double v = 0;
    const auto* first = in.data();
    const auto* last = first + in.size();
    const auto parsed = std::from_chars(first, last, v);
    if (parsed.ec != std::errc{} || parsed.ptr == first || !std::isfinite(v)) {
        return false;
    }
    in.remove_prefix(static_cast<std::size_t>(parsed.ptr - first));
    out.type = Json::Type::Number;
    out.n = v;
    return true;
}

inline bool json_document(std::string_view in, Json& out) {
    if (!json_parse(in, out)) {
        return false;
    }
    json_skip(in);
    return in.empty();
}

inline std::string json_escape(std::string_view in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (char c : in) {
        switch (c) {
        case '\\':
            out += "\\\\";
            break;
        case '"':
            out += "\\\"";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

} // namespace perflens::scripting
