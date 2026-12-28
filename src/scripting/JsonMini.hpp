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
