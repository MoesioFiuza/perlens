#include "Applications.hpp"
#include "KeyValues.hpp"
#include "sessions/Json.hpp"
#include "sessions/Paths.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <system_error>

namespace perflens::apps {
namespace {

std::string home_dir() {
    if (const char* h = std::getenv("HOME"); h && *h) {
        return h;
    }
    return {};
}

std::string xdg_config() {
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) {
        return x;
    }
    const auto h = home_dir();
    return h.empty() ? std::string{} : h + "/.config";
}

std::string read_file(const std::filesystem::path& path, std::size_t max = 1 << 20) {
    std::error_code ec;
    const auto sz = std::filesystem::file_size(path, ec);
    if (ec || sz == 0 || sz > max) {
        return {};
    }
    std::ifstream in(path, std::ios::binary);
    std::string s(static_cast<std::size_t>(sz), '\0');
    in.read(s.data(), static_cast<std::streamsize>(s.size()));
    return in ? s : std::string{};
}

bool looks_steam_root(const std::filesystem::path& p) {
    return std::filesystem::is_regular_file(p / "steamapps" / "libraryfolders.vdf")
        || std::filesystem::is_directory(p / "steamapps");
}

std::string json_field(const std::string& j, std::string_view key) {
    const std::string pat = "\"" + std::string(key) + "\":\"";
    auto p = j.find(pat);
    if (p == std::string::npos) {
        return {};
    }
    p += pat.size();
    std::string out;
    for (; p < j.size(); ++p) {
        if (j[p] == '\\' && p + 1 < j.size()) {
            out.push_back(j[++p]);
        } else if (j[p] == '"') {
            break;
        } else {
            out.push_back(j[p]);
        }
    }
    return out;
}

bool readable_file(const std::filesystem::path& p) {
    std::error_code ec;
    return std::filesystem::is_regular_file(p, ec) && std::ifstream(p, std::ios::binary).good();
}

// O cache da Steam teve três disposições: plana (<id>_nome.jpg), por AppID
// (<id>/nome.jpg) e por AppID com subdirectório de hash (<id>/<hash>/nome.jpg).
std::string first_asset(const std::filesystem::path& cache, const std::string& id,
                        std::initializer_list<std::string_view> names) {
    const auto dir = cache / id;
    std::vector<std::filesystem::path> subdirs;
    std::error_code ec;
    if (std::filesystem::is_directory(dir, ec)) {
        std::size_t seen = 0;
        for (const auto& ent : std::filesystem::directory_iterator(dir, ec)) {
            if (ec || ++seen > 64) {
                break;
            }
            std::error_code dec;
            if (ent.is_directory(dec)) {
                subdirs.push_back(ent.path());
            }
        }
        std::sort(subdirs.begin(), subdirs.end());
    }
    for (const auto name : names) {
        if (const auto p = dir / name; readable_file(p)) {
            return p.string();
        }
        for (const auto& sub : subdirs) {
            if (const auto p = sub / name; readable_file(p)) {
                return p.string();
            }
        }
        if (const auto p = cache / (id + "_" + std::string(name)); readable_file(p)) {
            return p.string();
        }
    }
    return {};
}

void add_unique(std::vector<std::string>& out, std::string path) {
    if (path.empty()) {
        return;
    }
    std::error_code ec;
    auto p = std::filesystem::weakly_canonical(path, ec);
    if (ec) {
        p = path;
    }
    const auto s = p.string();
    if (std::find(out.begin(), out.end(), s) == out.end() && looks_steam_root(p)) {
        out.push_back(s);
    }
}

std::vector<std::string> tokenize(std::string_view in, bool& ok) {
    std::vector<std::string> t;
    std::string cur;
    bool quote = false;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const char c = in[i];
        if (c == '"') {
            quote = !quote;
            continue;
        }
        if (!quote && std::isspace(static_cast<unsigned char>(c))) {
            if (!cur.empty()) {
                t.push_back(cur);
                cur.clear();
            }
            continue;
        }
        cur.push_back(c);
    }
    if (quote) {
        ok = false;
        return {};
    }
    if (!cur.empty()) {
        t.push_back(cur);
    }
    ok = true;
    return t;
}

} // namespace

std::vector<std::string> steam_roots() {
    std::vector<std::string> roots;
    const auto home = home_dir();
    if (!home.empty()) {
        add_unique(roots, home + "/.steam/steam");
        add_unique(roots, home + "/.steam/root");
        add_unique(roots, home + "/.local/share/Steam");
        add_unique(roots, home + "/.steam/debian-installation");
    }
    std::vector<std::string> extra;
    for (const auto& root : roots) {
        const auto vdf = std::filesystem::path(root) / "steamapps" / "libraryfolders.vdf";
        const auto body = read_file(vdf);
        if (body.empty()) {
            continue;
        }
        KvNode node;
        std::string error;
        if (!parse_keyvalues(body, node, error)) {
            continue;
        }
        for (const auto& child : node.children) {
            auto path = child.get("path");
            if (path.empty() && child.children.empty() && !child.value.empty()
                && child.value.front() == '/') {
                path = child.value;
            }
            if (!path.empty()) {
                extra.push_back(path);
            }
        }
    }
    for (auto& e : extra) {
        add_unique(roots, std::move(e));
    }
    return roots;
}

Artwork find_artwork(const std::string& cache_dir, std::uint32_t appid) {
    Artwork art;
    const std::filesystem::path cache(cache_dir);
    const auto id = std::to_string(appid);
    art.cover = first_asset(cache, id,
                            {"library_capsule.jpg", "library_capsule.png", "library_600x900.jpg",
                             "library_600x900.png"});
    art.header = first_asset(cache, id,
                             {"library_header.jpg", "library_header.png", "header.jpg", "header.png"});
    art.portrait = !art.cover.empty();
    if (art.cover.empty()) {
        art.cover = art.header;
    }
    return art;
}

Kind classify_steam(std::uint32_t appid, const std::string& install_dir) {
    // Sinal declarativo da própria Steam: ferramentas de compatibilidade
    // (Proton, Steam Linux Runtime) trazem toolmanifest.vdf na raiz.
    std::error_code ec;
    if (!install_dir.empty()
        && std::filesystem::is_regular_file(std::filesystem::path(install_dir) / "toolmanifest.vdf", ec)) {
        return Kind::Runtime;
    }
    // AppIDs fixos da Valve para componentes sem manifesto de ferramenta.
    // Identificação por AppID, nunca por nome.
    switch (appid) {
    case 228980:  // Steamworks Common Redistributables
    case 3086180: // Proton Voice Files
        return Kind::Component;
    case 1070560: // Steam Linux Runtime 1.0 (scout)
    case 1391110: // Steam Linux Runtime 2.0 (soldier)
    case 1628350: // Steam Linux Runtime 3.0 (sniper)
    case 4183110: // Steam Linux Runtime 4.0
    case 1493710: // Proton Experimental
        return Kind::Runtime;
    default:
        return Kind::Game;
    }
}

std::vector<Application> discover_steam() {
    std::vector<Application> out;
    const auto roots = steam_roots();
    // O cache de artwork existe só na instalação da Steam; bibliotecas noutros
    // discos não têm appcache próprio.
    std::vector<std::string> caches;
    for (const auto& root : roots) {
        const auto cache = std::filesystem::path(root) / "appcache" / "librarycache";
        std::error_code ec;
        if (std::filesystem::is_directory(cache, ec)) {
            caches.push_back(cache.string());
        }
    }
    for (const auto& root : roots) {
        const auto apps = std::filesystem::path(root) / "steamapps";
        std::error_code ec;
        if (!std::filesystem::is_directory(apps, ec)) {
            continue;
        }
        for (const auto& ent : std::filesystem::directory_iterator(apps, ec)) {
            if (ec) {
                break;
            }
            const auto name = ent.path().filename().string();
            if (!ent.is_regular_file() || name.rfind("appmanifest_", 0) != 0 || !name.ends_with(".acf")) {
                continue;
            }
            const auto body = read_file(ent.path(), 256 * 1024);
            KvNode node;
            std::string error;
            if (body.empty() || !parse_keyvalues(body, node, error)) {
                continue;
            }
            Application a;
            a.origin = Origin::Steam;
            a.steam_appid = static_cast<std::uint32_t>(std::strtoul(node.get("appid").c_str(), nullptr, 10));
            if (!a.steam_appid) {
                continue;
            }
            a.id = "steam:" + std::to_string(a.steam_appid);
            a.name = node.get("name");
            if (a.name.empty()) {
                a.name = a.id;
            }
            a.install_dir = (apps / "common" / node.get("installdir")).string();
            a.library_root = root;
            a.kind = classify_steam(a.steam_appid, a.install_dir);
            for (const auto& cache : caches) {
                auto art = find_artwork(cache, a.steam_appid);
                if (art.cover.empty()) {
                    continue;
                }
                a.artwork = std::move(art.cover);
                a.header = std::move(art.header);
                a.portrait = art.portrait;
                break;
            }
            a.icon = a.artwork;
            out.push_back(std::move(a));
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    out.erase(std::unique(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.id == b.id; }),
              out.end());
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return out;
}

std::optional<Application> native_application(std::string name, std::string path, std::string notes) {
    std::error_code ec;
    auto p = std::filesystem::weakly_canonical(path, ec);
    if (ec || !std::filesystem::is_regular_file(p, ec)) {
        return std::nullopt;
    }
    Application a;
    a.origin = Origin::Native;
    a.native_path = p.string();
    a.name = name.empty() ? p.filename().string() : std::move(name);
    a.notes = std::move(notes);
    std::string uuid;
    if (std::ifstream ur{"/proc/sys/kernel/random/uuid"}) {
        std::getline(ur, uuid);
    }
    while (!uuid.empty() && (uuid.back() == '\n' || uuid.back() == '\r')) {
        uuid.pop_back();
    }
    if (uuid.empty()) {
        uuid = std::to_string(std::hash<std::string>{}(a.native_path));
    }
    a.id = "native:" + uuid;
    return a;
}

std::string applications_path() {
    const auto cfg = xdg_config();
    if (cfg.empty()) {
        return {};
    }
    return cfg + "/perflens/applications.json";
}

std::vector<Application> load_registry() {
    std::vector<Application> out;
    const auto path = applications_path();
    if (path.empty()) {
        return out;
    }
    const auto body = read_file(path);
    if (body.empty()) {
        return out;
    }
    std::size_t pos = 0;
    while ((pos = body.find("\"id\":\"", pos)) != std::string::npos) {
        Application a;
        a.id = json_field(body.substr(pos), "id");
        a.name = json_field(body.substr(pos), "name");
        a.notes = json_field(body.substr(pos), "notes");
        a.launch_options = json_field(body.substr(pos), "launch");
        a.profile = json_field(body.substr(pos), "profile");
        a.native_path = json_field(body.substr(pos), "path");
        a.gamemode = json_field(body.substr(pos), "gamemode") == "1";
        if (a.id.rfind("steam:", 0) == 0) {
            a.origin = Origin::Steam;
            a.steam_appid = static_cast<std::uint32_t>(std::strtoul(a.id.c_str() + 6, nullptr, 10));
        } else {
            a.origin = Origin::Native;
        }
        if (!a.id.empty()) {
            out.push_back(std::move(a));
        }
        ++pos;
    }
    return out;
}

bool save_registry(const std::vector<Application>& apps, std::string& error) {
    const auto path = applications_path();
    if (path.empty()) {
        error = "XDG_CONFIG_HOME indisponível";
        return false;
    }
    std::filesystem::path p(path);
    if (!perflens::sessions::ensure_dir(p.parent_path().string(), error)) {
        return false;
    }
    std::ostringstream o;
    o << "{\"version\":1,\"apps\":[";
    bool first = true;
    for (const auto& a : apps) {
        if (!first) {
            o << ',';
        }
        first = false;
        o << perflens::sessions::json_object({{"id", a.id},
                                              {"name", a.name},
                                              {"origin", a.origin == Origin::Steam ? "steam" : "native"},
                                              {"path", a.native_path},
                                              {"notes", a.notes},
                                              {"launch", a.launch_options},
                                              {"profile", a.profile},
                                              {"gamemode", a.gamemode ? "1" : "0"}});
    }
    o << "]}\n";
    const auto tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "falha ao gravar preferências";
            return false;
        }
        out << o.str();
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        error = ec.message();
        return false;
    }
    return true;
}

LaunchPlan compose_launch(const Application& app, std::string_view launcher, std::string_view user_options,
                          bool gamemode) {
    LaunchPlan plan;
    const std::string run = launcher.empty() ? std::string("perflens-run") : std::string(launcher);
    auto quote = [](std::string_view s) {
        if (s.find_first_of(" \t\"'") == std::string_view::npos) {
            return std::string(s);
        }
        std::string o = "'";
        for (char c : s) {
            if (c == '\'') {
                o += "'\\''";
            } else {
                o += c;
            }
        }
        o += "'";
        return o;
    };
    std::string prefix = "PERFLENS_APP_ID=" + quote(app.id) + " ";
    std::string core;
    if (app.origin == Origin::Native && !app.native_path.empty()) {
        core = quote(run) + (gamemode ? " gamemoderun " : " ") + quote(app.native_path);
    } else {
        core = quote(run) + (gamemode ? " gamemoderun %command%" : " %command%");
    }
    const auto opts = user_options.empty() ? app.launch_options : std::string(user_options);
    if (opts.empty()) {
        plan.command = prefix + core;
        return plan;
    }
    bool ok = true;
    auto tokens = tokenize(opts, ok);
    if (!ok) {
        plan.unparsed = true;
        plan.warning = "opções não interpretadas; original preservado";
        plan.command = opts;
        return plan;
    }
    bool has_run = false;
    for (const auto& t : tokens) {
        if (t == "perflens-run" || t.ends_with("/perflens-run")) {
            has_run = true;
        }
    }
    if (has_run) {
        plan.duplicated = true;
        plan.warning = "launcher já presente; original preservado";
        plan.command = opts;
        return plan;
    }
    std::string env;
    std::string rest;
    std::size_t i = 0;
    for (; i < tokens.size(); ++i) {
        if (tokens[i].find('=') != std::string::npos && tokens[i].find('/') == std::string::npos) {
            env += tokens[i] + " ";
        } else {
            break;
        }
    }
    for (; i < tokens.size(); ++i) {
        if (!rest.empty()) {
            rest += ' ';
        }
        rest += tokens[i];
    }
    if (rest.find("%command%") != std::string::npos) {
        plan.command = env + prefix + quote(run) + " " + rest;
    } else if (rest.empty()) {
        plan.command = env + prefix + core;
    } else {
        plan.command = env + prefix + quote(run) + (gamemode ? " gamemoderun " : " ") + rest;
        if (app.origin == Origin::Steam && rest.find("%command%") == std::string::npos) {
            plan.command += " %command%";
        }
    }
    return plan;
}

std::vector<Application> merge_catalog(std::vector<Application> steam,
                                       const std::vector<Application>& registry) {
    for (const auto& r : registry) {
        auto it = std::find_if(steam.begin(), steam.end(), [&](const auto& s) { return s.id == r.id; });
        if (it == steam.end()) {
            // Preferências de um título Steam já não instalado ficam no
            // registo, mas não geram um cartão sem instalação.
            if (r.origin == Origin::Native) {
                steam.push_back(r);
            }
            continue;
        }
        it->notes = r.notes;
        it->launch_options = r.launch_options;
        it->profile = r.profile.empty() ? it->profile : r.profile;
        it->gamemode = r.gamemode;
        if (!r.name.empty()) {
            it->name = r.name;
        }
    }
    std::sort(steam.begin(), steam.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return steam;
}

} // namespace perflens::apps
