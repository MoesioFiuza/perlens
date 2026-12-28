#include "Export.hpp"

#include "Json.hpp"

#include <filesystem>
#include <fstream>
#include <sys/stat.h>

namespace perflens::sessions {
namespace {

std::string csv_cell(std::string_view in) {
    std::string s(in);
    if (!s.empty() && (s[0] == '=' || s[0] == '+' || s[0] == '-' || s[0] == '@')) {
        s.insert(s.begin(), '\'');
    }
    bool quote = s.find_first_of(",\"\n") != std::string::npos;
    if (quote) {
        std::string out = "\"";
        for (char c : s) {
            if (c == '"') {
                out += "\"\"";
            } else {
                out += c;
            }
        }
        out += '"';
        return out;
    }
    return s;
}

bool write_atomic(const std::string& path, const std::string& body, bool overwrite, std::string& error) {
    if (std::filesystem::exists(path) && !overwrite) {
        error = "arquivo existe; confirmação necessária";
        return false;
    }
    const auto tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "falha ao criar temporário";
            return false;
        }
        out << body;
        out.flush();
        if (!out) {
            error = "falha ao escrever temporário";
            std::filesystem::remove(tmp);
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        error = ec.message();
        std::filesystem::remove(tmp);
        return false;
    }
    chmod(path.c_str(), 0600);
    return true;
}

} // namespace

bool export_csv(const SessionStore& store, const std::string& session_id,
                const std::vector<std::string>& metrics, const std::string& path, bool overwrite,
                std::string& error) {
    auto meta = store.get(session_id);
    if (!meta) {
        error = "sessão inexistente";
        return false;
    }
    std::string body = "metric,rel_ns,value,unit,gap\n";
    const auto ids = metrics.empty() ? store.metric_ids(session_id) : metrics;
    for (const auto& m : ids) {
        auto win = store.query_series(session_id, m, 0, meta->last_sample_ns, 100000, false);
        for (const auto& p : win.points) {
            body += csv_cell(m);
            body += ',';
            body += std::to_string(p.rel_ns);
            body += ',';
            if (p.value) {
                body += std::to_string(*p.value);
            }
            body += ',';
            body += csv_cell(win.unit);
            body += ',';
            body += p.gap ? "1" : "0";
            body += '\n';
        }
    }
    return write_atomic(path, body, overwrite, error);
}

bool export_json(const SessionStore& store, const std::string& session_id, const std::string& path,
                 bool overwrite, std::string& error) {
    auto meta = store.get(session_id);
    if (!meta) {
        error = "sessão inexistente";
        return false;
    }
    std::string body = "{\"format\":\"perflens.session.export\",\"version\":1,";
    body += "\"session\":";
    body += json_object({{"id", meta->id},
                         {"name", meta->name},
                         {"origin", meta->origin},
                         {"state", meta->state},
                         {"perflens", meta->perflens_version},
                         {"lua_rules", meta->lua_rules_version}});
    body += ",\"fingerprint\":";
    body += store.fingerprint_json(session_id);
    body += ",\"markers\":[";
    bool first = true;
    for (const auto& m : store.query_markers(session_id)) {
        if (!first) {
            body += ',';
        }
        first = false;
        body += json_object({{"kind", m.kind}, {"title", m.title}, {"rel_ns", std::to_string(m.rel_ns)}});
    }
    body += "],\"diagnostics\":[";
    first = true;
    for (const auto& d : store.query_diagnostics(session_id)) {
        if (!first) {
            body += ',';
        }
        first = false;
        body += json_object({{"rule", d.rule_id},
                             {"entity", d.entity},
                             {"life", d.life},
                             {"title", d.title},
                             {"observation", d.observation},
                             {"hypothesis", d.hypothesis}});
    }
    body += "],\"events\":[";
    first = true;
    for (const auto& e : store.query_events(session_id)) {
        if (!first) {
            body += ',';
        }
        first = false;
        body += json_object({{"id", e.event_id}, {"type", e.type}, {"metric", e.metric}});
    }
    body += "]}\n";
    return write_atomic(path, body, overwrite, error);
}

} // namespace perflens::sessions
