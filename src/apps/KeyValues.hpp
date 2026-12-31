#pragma once

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace perflens::apps {

struct KvNode {
    std::string key;
    std::string value;
    std::vector<KvNode> children;
    [[nodiscard]] const KvNode* child(std::string_view k) const {
        for (const auto& c : children) {
            if (c.key == k) {
                return &c;
            }
        }
        return nullptr;
    }
    [[nodiscard]] std::string get(std::string_view k) const {
        if (const auto* c = child(k)) {
            return c->value;
        }
        return {};
    }
};

inline bool parse_keyvalues(std::string_view in, KvNode& root, std::string& error) {
    std::size_t i = 0;
    const auto skip = [&] {
        while (i < in.size()) {
            if (in[i] == '/' && i + 1 < in.size() && in[i + 1] == '/') {
                while (i < in.size() && in[i] != '\n') {
                    ++i;
                }
                continue;
            }
            if (in[i] == '/' && i + 1 < in.size() && in[i + 1] == '*') {
                i += 2;
                while (i + 1 < in.size() && !(in[i] == '*' && in[i + 1] == '/')) {
                    ++i;
                }
                i = std::min(in.size(), i + 2);
                continue;
            }
            if (std::isspace(static_cast<unsigned char>(in[i]))) {
                ++i;
                continue;
            }
            break;
        }
    };
    const auto token = [&](std::string& out) -> bool {
        skip();
        if (i >= in.size()) {
            return false;
        }
        if (in[i] == '"') {
            ++i;
            out.clear();
            while (i < in.size() && in[i] != '"') {
                if (in[i] == '\\' && i + 1 < in.size()) {
                    ++i;
                }
                out.push_back(in[i++]);
            }
            if (i >= in.size() || in[i] != '"') {
                error = "aspas não fechadas";
                return false;
            }
            ++i;
            return true;
        }
        if (in[i] == '{' || in[i] == '}') {
            return false;
        }
        out.clear();
        while (i < in.size() && !std::isspace(static_cast<unsigned char>(in[i])) && in[i] != '{' && in[i] != '}') {
            out.push_back(in[i++]);
        }
        return !out.empty();
    };
    auto parse_object = [&](auto& self, KvNode& node, int depth) -> bool {
        if (depth > 32) {
            error = "aninhamento excessivo";
            return false;
        }
        skip();
        if (i >= in.size() || in[i] != '{') {
            error = "objecto esperado";
            return false;
        }
        ++i;
        for (;;) {
            skip();
            if (i < in.size() && in[i] == '}') {
                ++i;
                return true;
            }
            std::string key;
            if (!token(key)) {
                error = error.empty() ? "chave inválida" : error;
                return false;
            }
            skip();
            KvNode child;
            child.key = std::move(key);
            if (i < in.size() && in[i] == '{') {
                if (!self(self, child, depth + 1)) {
                    return false;
                }
            } else {
                if (!token(child.value)) {
                    error = error.empty() ? "valor inválido" : error;
                    return false;
                }
            }
            node.children.push_back(std::move(child));
        }
    };
    skip();
    std::string name;
    if (!token(name)) {
        error = "raiz inválida";
        return false;
    }
    root.key = std::move(name);
    skip();
    if (i < in.size() && in[i] == '{') {
        return parse_object(parse_object, root, 0);
    }
    return token(root.value);
}

} // namespace perflens::apps
