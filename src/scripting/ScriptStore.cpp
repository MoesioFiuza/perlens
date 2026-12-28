#include "ScriptStore.hpp"

#include "Templates.hpp"
#include "sessions/Paths.hpp"

#include <algorithm>
#include <cctype>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

namespace perflens::scripting {
namespace fs = std::filesystem;

namespace {

std::string xdg_data() {
    if (const char* x = std::getenv("XDG_DATA_HOME"); x && *x) {
        return x;
    }
    const char* home = std::getenv("HOME");
    if (home && *home) {
        return std::string(home) + "/.local/share";
    }
    return "/tmp/perflens-data";
}

std::string read_all(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        return {};
    }
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

bool ScriptStore::valid_id(std::string_view id) {
    if (id.empty() || id.size() > 64 || id.find("..") != std::string_view::npos || id.find('/') != std::string_view::npos) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-';
    });
}

ScriptStore::ScriptStore() {
    root_ = xdg_data() + "/perflens/scripts";
    std::string err;
    (void)sessions::ensure_dir(root_ + "/custom", err);
    import_authorized_ = fs::exists(root_ + "/import.authorized");
    load_enabled();
}

std::string ScriptStore::custom_path(const std::string& id) const {
    return root_ + "/custom/" + id + ".lua";
}

void ScriptStore::load_enabled() {
    enabled_.clear();
    std::ifstream in(root_ + "/enabled");
    std::string line;
    while (std::getline(in, line)) {
        if (valid_id(line)) {
            enabled_.push_back(line);
        }
    }
}

void ScriptStore::persist_enabled() {
    std::string body;
    for (const auto& id : enabled_) {
        body += id;
        body += '\n';
    }
    std::string err;
    (void)atomic_write(root_ + "/enabled", body, err);
}

void ScriptStore::authorize_import(bool on) {
    import_authorized_ = on;
    const auto path = root_ + "/import.authorized";
    if (on) {
        std::string err;
        atomic_write(path, "1\n", err);
    } else {
        std::error_code ec;
        fs::remove(path, ec);
    }
}

bool ScriptStore::atomic_write(const std::string& path, std::string_view data, std::string& error) {
    const auto tmp = path + ".tmp";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        error = "escrita recusada";
        return false;
    }
    const ssize_t n = ::write(fd, data.data(), data.size());
    ::fsync(fd);
    ::close(fd);
    if (n != static_cast<ssize_t>(data.size())) {
        error = "escrita incompleta";
        ::unlink(tmp.c_str());
        return false;
    }
    ::chmod(tmp.c_str(), 0600);
    if (::rename(tmp.c_str(), path.c_str()) != 0) {
        error = "renomeação atômica falhou";
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

std::vector<ScriptRecord> ScriptStore::list() const {
    std::vector<ScriptRecord> out;
    for (const auto& [id, src] : diagnostics::builtin_rule_sources(false)) {
        ScriptRecord r;
        r.id = std::string(id);
        r.name = r.id;
        r.source = std::string(src);
        r.kind = ScriptKind::Internal;
        r.read_only = true;
        out.push_back(std::move(r));
    }
    for (const auto& t : templates()) {
        ScriptRecord r;
        r.id = t.id;
        r.name = t.name;
        r.source = std::string(t.source);
        r.kind = ScriptKind::Template;
        r.read_only = true;
        out.push_back(std::move(r));
    }
    std::error_code ec;
    for (const auto& ent : fs::directory_iterator(root_ + "/custom", ec)) {
        if (!ent.is_regular_file(ec) || ent.is_symlink(ec)) {
            continue;
        }
        auto name = ent.path().filename().string();
        if (name.size() < 5 || name.substr(name.size() - 4) != ".lua") {
            continue;
        }
        name.resize(name.size() - 4);
        if (!valid_id(name)) {
            continue;
        }
        ScriptRecord r;
        r.id = name;
        r.name = name;
        r.source = read_all(ent.path().string());
        r.kind = ScriptKind::Custom;
        r.read_only = false;
        r.enabled = std::find(enabled_.begin(), enabled_.end(), name) != enabled_.end();
        out.push_back(std::move(r));
    }
    return out;
}

ScriptRecord ScriptStore::get(const std::string& id) const {
    for (const auto& r : list()) {
        if (r.id == id) {
            return r;
        }
    }
    return {};
}

bool ScriptStore::create(const std::string& id, const std::string& name, const std::string& source,
                         std::string& error) {
    (void)name;
    if (!valid_id(id)) {
        error = "identificador inválido";
        return false;
    }
    if (fs::exists(custom_path(id))) {
        error = "já existe";
        return false;
    }
    const auto body = source.empty() ? std::string(
                                           "return {\n  id = \"")
            + id + "\", version = 1, name = \"" + id
            + "\",\n  evaluate = function(ctx)\n    return nil\n  end\n}\n"
                                         : source;
    return atomic_write(custom_path(id), body, error);
}

bool ScriptStore::save(const std::string& id, const std::string& source, std::string& error) {
    if (!valid_id(id)) {
        error = "identificador inválido";
        return false;
    }
    for (const auto& r : list()) {
        if (r.id == id && r.read_only) {
            error = "somente leitura";
            return false;
        }
    }
    return atomic_write(custom_path(id), source, error);
}

bool ScriptStore::rename(const std::string& id, const std::string& next, std::string& error) {
    if (!valid_id(id) || !valid_id(next)) {
        error = "identificador inválido";
        return false;
    }
    const auto from = custom_path(id);
    const auto to = custom_path(next);
    if (!fs::exists(from) || fs::exists(to) || fs::is_symlink(from)) {
        error = "renomeação recusada";
        return false;
    }
    std::error_code ec;
    fs::rename(from, to, ec);
    if (ec) {
        error = ec.message();
        return false;
    }
    for (auto& e : enabled_) {
        if (e == id) {
            e = next;
        }
    }
    persist_enabled();
    return true;
}

bool ScriptStore::duplicate(const std::string& id, const std::string& next, std::string& error) {
    const auto src = get(id);
    if (src.source.empty()) {
        error = "origem ausente";
        return false;
    }
    return create(next, next, src.source, error);
}

bool ScriptStore::remove(const std::string& id, bool confirmed, std::string& error) {
    if (!confirmed) {
        error = "confirmação obrigatória";
        return false;
    }
    if (!valid_id(id) || !fs::exists(custom_path(id))) {
        error = "inexistente ou interno";
        return false;
    }
    std::error_code ec;
    fs::remove(custom_path(id), ec);
    enabled_.erase(std::remove(enabled_.begin(), enabled_.end(), id), enabled_.end());
    persist_enabled();
    return true;
}

bool ScriptStore::import_file(const std::string& path, std::string& error) {
    if (!import_authorized_) {
        error = "importação desativada";
        return false;
    }
    std::error_code ec;
    if (fs::is_symlink(path, ec)) {
        error = "symlink recusado";
        return false;
    }
    auto name = fs::path(path).stem().string();
    if (!valid_id(name)) {
        name = "imported";
    }
    auto body = read_all(path);
    if (body.size() >= 4 && static_cast<unsigned char>(body[0]) == 0x1b) {
        error = "bytecode recusado";
        return false;
    }
    if (body.size() > 128 * 1024) {
        error = "arquivo grande demais";
        return false;
    }
    if (!create(name, name, body, error)) {
        return false;
    }
    return true;
}

bool ScriptStore::export_file(const std::string& id, const std::string& path, std::string& error) {
    const auto rec = get(id);
    if (rec.source.empty()) {
        error = "script ausente";
        return false;
    }
    if (path.find("..") != std::string::npos) {
        error = "caminho recusado";
        return false;
    }
    return atomic_write(path, rec.source, error);
}

bool ScriptStore::set_enabled(const std::string& id, bool enabled, std::string& error) {
    const auto rec = get(id);
    if (rec.kind != ScriptKind::Custom) {
        error = "somente scripts personalizados";
        return false;
    }
    auto it = std::find(enabled_.begin(), enabled_.end(), id);
    if (enabled) {
        if (it == enabled_.end()) {
            if (enabled_.size() >= 8) {
                error = "máximo de 8 scripts periódicos";
                return false;
            }
            enabled_.push_back(id);
        }
    } else if (it != enabled_.end()) {
        enabled_.erase(it);
    }
    persist_enabled();
    return true;
}

std::vector<std::string> ScriptStore::enabled_custom() const { return enabled_; }

} // namespace perflens::scripting
