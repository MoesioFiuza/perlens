#include "Applications.hpp"
#include "AppId.hpp"
#include "KeyValues.hpp"
#include "core/Version.hpp"
#include "scripting/JsonMini.hpp"
#include "sessions/Json.hpp"
#include "sessions/Paths.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <system_error>
#include <sys/stat.h>
#include <unistd.h>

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

using perflens::scripting::Json;

bool parse_json_file(const std::filesystem::path& path, std::size_t max, Json& out) {
    const auto body = read_file(path, max);
    return !body.empty() && perflens::scripting::json_document(body, out);
}

const Json* games_config_record(const Json& root, std::string_view app_name) {
    if (root.type != Json::Type::Object) {
        return nullptr;
    }
    if (const auto* rec = root.get(app_name); rec && rec->type == Json::Type::Object) {
        return rec;
    }
    if (root.get("wineVersion") || root.get("wrapperOptions") || root.get("useGameMode")) {
        return &root;
    }
    if (root.o.size() == 1 && root.o.begin()->second.type == Json::Type::Object) {
        return &root.o.begin()->second;
    }
    return nullptr;
}

std::string wrapper_exe(const Json& game) {
    const auto* wrap = game.get("wrapperOptions");
    if (!wrap) {
        return {};
    }
    if (wrap->type == Json::Type::Array) {
        for (const auto& item : wrap->a) {
            if (item.type != Json::Type::Object) {
                continue;
            }
            auto exe = item.str("exe");
            if (!exe.empty()) {
                return exe;
            }
        }
        return {};
    }
    return wrap->type == Json::Type::Object ? wrap->str("exe") : std::string{};
}

constexpr const char* kWrapperName = "perflens-run";
constexpr const char* kLayerJson = "VK_LAYER_PERFLENS_frame_capture.json";
constexpr const char* kLayerSo = "libperflens_frame_layer.so";

struct Artifact {
    int fd;
    struct stat info{};
    explicit Artifact(const std::filesystem::path& path, off_t limit = 1 << 20)
        : fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)) {
        if (fd >= 0 && (::fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 || info.st_size > limit)) {
            ::close(fd);
            fd = -1;
        }
    }
    Artifact(const Artifact&) = delete;
    Artifact& operator=(const Artifact&) = delete;
    ~Artifact() { if (fd >= 0) ::close(fd); }

    bool elf64() const {
        unsigned char b[20]{};
        return fd >= 0 && ::pread(fd, b, sizeof b, 0) == sizeof b && b[0] == 0x7f
            && b[1] == 'E' && b[2] == 'L' && b[3] == 'F' && b[4] == 2 && b[5] == 1
            && b[18] == 0x3e && b[19] == 0;
    }
    bool unchanged() const {
        struct stat now{};
        return ::fstat(fd, &now) == 0 && now.st_size == info.st_size
            && now.st_ctim.tv_sec == info.st_ctim.tv_sec && now.st_ctim.tv_nsec == info.st_ctim.tv_nsec;
    }
    // A short read or a concurrent replacement is not evidence of a different build.
    std::optional<bool> same(const Artifact& other) const {
        if (fd < 0 || other.fd < 0) return {};
        bool equal = info.st_size == other.info.st_size;
        std::array<char, 65536> a, b;
        for (off_t pos = 0; equal && pos < info.st_size; ) {
            const auto n = std::min<off_t>(a.size(), info.st_size - pos);
            if (::pread(fd, a.data(), n, pos) != n || ::pread(other.fd, b.data(), n, pos) != n) return {};
            equal = std::equal(a.begin(), a.begin() + n, b.begin());
            pos += n;
        }
        if (!unchanged() || !other.unchanged()) return {};
        return equal;
    }
};

struct Bundle {
    Artifact wrapper, layer, manifest;
    Bundle(const std::filesystem::path& run, const std::filesystem::path& dir)
        : wrapper(run), layer(dir / kLayerSo, 256 << 20), manifest(dir / kLayerJson) {}
    bool complete() const { return wrapper.fd >= 0 && layer.fd >= 0 && manifest.fd >= 0; }
    bool valid() const { return complete() && layer.elf64(); }
};

bool safe_integration_dirs(const std::filesystem::path& prefix) {
    std::error_code ec;
    for (const auto& dir : {prefix, prefix / "native-capture"}) {
        const auto state = std::filesystem::symlink_status(dir, ec);
        if (state.type() == std::filesystem::file_type::not_found) return true;
        if (ec || !std::filesystem::is_directory(state)) return false;
    }
    return true;
}

// Replace the directory entry, never truncate a mapped layer or follow a destination link.
bool replace_artifact(const std::filesystem::path& path, mode_t mode, const Artifact* source,
                      std::string_view text = {}) {
    auto tmp = path.string() + ".XXXXXX";
    const int fd = ::mkostemp(tmp.data(), O_CLOEXEC);
    if (fd < 0) return false;
    auto write_all = [fd](std::string_view data) {
        while (!data.empty()) {
            const auto n = ::write(fd, data.data(), data.size());
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            data.remove_prefix(n);
        }
        return true;
    };
    bool ok = true;
    if (source) {
        std::array<char, 65536> buffer;
        for (off_t pos = 0; ok && pos < source->info.st_size; ) {
            const auto n = std::min<off_t>(buffer.size(), source->info.st_size - pos);
            ok = ::pread(source->fd, buffer.data(), n, pos) == n
                && write_all({buffer.data(), static_cast<std::size_t>(n)});
            pos += n;
        }
        ok = ok && source->unchanged();
    } else ok = write_all(text);
    ok = ok && ::fchmod(fd, mode) == 0;
    if (::close(fd) == 0 && ok && ::rename(tmp.c_str(), path.c_str()) == 0) return true;
    ::unlink(tmp.c_str());
    return false;
}

std::vector<std::string> heroic_config_roots() {
    std::vector<std::string> out;
    auto add = [&](std::string p) {
        if (p.empty()) {
            return;
        }
        std::error_code ec;
        if (!std::filesystem::is_directory(p, ec)) {
            return;
        }
        const auto c = std::filesystem::weakly_canonical(p, ec);
        const auto s = ec ? p : c.string();
        if (std::find(out.begin(), out.end(), s) == out.end()) {
            out.push_back(s);
        }
    };
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) {
        add(std::string(x) + "/heroic");
    }
    const auto h = home_dir();
    if (!h.empty()) {
        add(h + "/.var/app/com.heroicgameslauncher.hgl/config/heroic");
        add(h + "/.config/heroic");
    }
    return out;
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

std::vector<Application> discover_heroic() {
    std::vector<Application> out;
    std::error_code ec;
    for (const auto& root : heroic_config_roots()) {
        Json installed;
        if (!parse_json_file(std::filesystem::path(root) / "legendaryConfig" / "legendary" / "installed.json",
                             8 << 20, installed)
            || installed.type != Json::Type::Object) {
            continue;
        }
        const bool flatpak = root.find("com.heroicgameslauncher.hgl") != std::string::npos;
        for (const auto& [key, rec] : installed.o) {
            if (rec.type != Json::Type::Object) {
                continue;
            }
            auto app_name = rec.str("app_name");
            if (app_name.empty()) {
                app_name = key;
            }
            if (app_name.empty()) {
                continue;
            }
            Application a;
            a.origin = Origin::Epic;
            a.store = "Epic Games";
            a.launcher = flatpak ? "Heroic Flatpak" : "Heroic";
            a.id = "epic:" + app_name;
            if (!valid_app_id(a.id)) {
                continue;
            }
            a.name = rec.str("title");
            if (a.name.empty()) {
                a.name = app_name;
            }
            a.install_dir = rec.str("install_path");
            if (a.install_dir.empty() || !std::filesystem::is_directory(a.install_dir, ec)) {
                continue;
            }
            a.library_root = root;
            a.kind = Kind::Game;
            Json cfg;
            if (parse_json_file(std::filesystem::path(root) / "GamesConfig" / (app_name + ".json"), 1 << 20, cfg)) {
                if (const auto* game = games_config_record(cfg, app_name)) {
                    if (const auto* wine = game->get("wineVersion"); wine && wine->type == Json::Type::Object) {
                        a.runtime = wine->str("name");
                    }
                    a.wrapper = wrapper_exe(*game);
                    a.gamemode = game->boolean("useGameMode");
                }
            }
            const auto icon = std::filesystem::path(root) / "icons" / (app_name + ".jpg");
            const auto icon_png = std::filesystem::path(root) / "icons" / (app_name + ".png");
            if (readable_file(icon)) {
                a.artwork = icon.string();
            } else if (readable_file(icon_png)) {
                a.artwork = icon_png.string();
            }
            a.header = a.artwork;
            a.icon = a.artwork;
            if (std::any_of(out.begin(), out.end(), [&](const auto& x) { return x.id == a.id; })) {
                continue;
            }
            out.push_back(std::move(a));
        }
    }
    return out;
}

std::string heroic_integration_prefix() {
    const auto h = home_dir();
    return h.empty() ? std::string{} : h + "/Games/Heroic/perflens";
}

HeroicIntegration inspect_heroic_integration(std::string_view /*expected_version*/,
                                             std::string_view source_wrapper, std::string_view source_layer_dir) {
    HeroicIntegration r;
    r.prefix = heroic_integration_prefix();
    if (r.prefix.empty()) {
        r.detail = "HOME ausente";
        return r;
    }
    r.wrapper = r.prefix + "/" + kWrapperName;
    r.layer_dir = r.prefix + "/native-capture";
    if (!safe_integration_dirs(r.prefix)) {
        r.detail = "Diretório de integração inválido";
        return r;
    }
    const Artifact version(std::filesystem::path(r.prefix) / "VERSION", 4096);
    if (version.fd >= 0) {
        char line[128];
        const auto n = ::pread(version.fd, line, sizeof line, 0);
        if (n > 0) r.version.assign(line, std::find(line, line + n, '\n'));
    }
    const Bundle installed(r.wrapper, r.layer_dir);
    r.present = installed.complete();
    if (source_wrapper.empty() || source_layer_dir.empty()) {
        r.detail = "Componentes locais indisponíveis";
        return r;
    }
    const Bundle build(source_wrapper, source_layer_dir);
    r.source_available = build.valid();
    if (!r.source_available || !r.present) {
        r.detail = !r.source_available ? "Componentes locais indisponíveis" : "Instalação ausente ou incompleta";
        return r;
    }
    const auto wrapper = installed.wrapper.same(build.wrapper);
    const auto layer = installed.layer.same(build.layer);
    const auto manifest = installed.manifest.same(build.manifest);
    if (!wrapper || !layer || !manifest) {
        r.detail = "Não foi possível comparar os componentes";
        return r;
    }
    const bool executable = installed.wrapper.info.st_mode & S_IXUSR;
    r.current = *wrapper && executable && *layer && *manifest;
    r.update_available = !r.current;
    if (!*wrapper || !executable) r.detail = "Wrapper";
    if (!*layer) r.detail += r.detail.empty() ? "Layer Vulkan" : ", layer Vulkan";
    if (!*manifest) r.detail += r.detail.empty() ? "Manifesto" : ", manifesto";
    if (r.current) r.detail = "Pronta";
    return r;
}

ComponentIntegrity inspect_capture_bundle(std::string_view installed_wrapper,
                                          std::string_view installed_layer_dir,
                                          std::string_view source_wrapper,
                                          std::string_view source_layer_dir) {
    ComponentIntegrity r;
    if (installed_wrapper.empty() || installed_layer_dir.empty()) {
        r.detail = "Instalação ausente";
        return r;
    }
    const Bundle installed(installed_wrapper, installed_layer_dir);
    r.present = installed.complete();
    if (source_wrapper.empty() || source_layer_dir.empty()) {
        r.detail = r.present ? "Origem indisponível" : "Componentes locais indisponíveis";
        return r;
    }
    const Bundle build(source_wrapper, source_layer_dir);
    r.source_available = build.valid();
    if (!r.source_available) {
        r.detail = "Componentes locais indisponíveis";
        return r;
    }
    if (!r.present) {
        r.detail = "Instalação ausente ou incompleta";
        return r;
    }
    const auto wrapper = installed.wrapper.same(build.wrapper);
    const auto layer = installed.layer.same(build.layer);
    const auto manifest = installed.manifest.same(build.manifest);
    if (!wrapper || !layer || !manifest) {
        r.detail = "Não foi possível comparar os componentes";
        return r;
    }
    r.current = *wrapper && *layer && *manifest && (installed.wrapper.info.st_mode & S_IXUSR);
    r.update_available = !r.current;
    if (r.current) r.detail = "Coerente";
    else {
        if (!*wrapper) r.detail = "perflens-run";
        if (!*layer) r.detail += r.detail.empty() ? "Layer" : ", layer";
        if (!*manifest) r.detail += r.detail.empty() ? "Manifesto" : ", manifesto";
    }
    return r;
}

bool install_heroic_integration(std::string_view source_wrapper, std::string_view source_layer_dir,
                                std::string_view version, std::string& error) {
    if (::geteuid() == 0) {
        error = "não instalar como root";
        return false;
    }
    const auto dest = heroic_integration_prefix();
    const auto home = home_dir();
    if (dest.empty() || home.empty()) {
        error = "HOME ausente";
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(std::filesystem::path(home) / "Games" / "Heroic", ec)) {
        error = "diretório Heroic ausente";
        return false;
    }
    const auto src_wrap = std::filesystem::path(source_wrapper);
    const auto src_layer = std::filesystem::path(source_layer_dir);
    if (src_wrap.empty() || src_layer.empty()) {
        error = "componentes de origem ausentes";
        return false;
    }
    const Bundle build(src_wrap, src_layer);
    if (!build.valid()) {
        error = "componentes de origem incompletos";
        return false;
    }
    const auto wrap_out = std::filesystem::path(dest) / kWrapperName;
    const auto layer_out = std::filesystem::path(dest) / "native-capture";
    for (const auto& dir : {std::filesystem::path(dest), layer_out}) {
        std::filesystem::create_directory(dir, ec);
        if (ec || !std::filesystem::is_directory(std::filesystem::symlink_status(dir, ec))) {
            error = "diretório de integração inválido";
            return false;
        }
    }
    const auto ver = version.empty() ? std::string(perflens::core::kAppVersion) : std::string(version);
    std::ostringstream metadata;
    metadata << ver << '\n' << "wrapper " << build.wrapper.info.st_size << '\n'
             << "layer " << build.layer.info.st_size << '\n' << "manifest " << build.manifest.info.st_size << '\n';
    if (!replace_artifact(layer_out / kLayerSo, 0444, &build.layer)
        || !replace_artifact(layer_out / kLayerJson, 0444, &build.manifest)
        || !replace_artifact(wrap_out, 0755, &build.wrapper)
        || !replace_artifact(std::filesystem::path(dest) / "VERSION", 0644, nullptr, metadata.str())) {
        error = "falha ao substituir componentes da integração";
        return false;
    }
    const auto st = inspect_heroic_integration(ver, source_wrapper, source_layer_dir);
    if (!st.current) {
        error = st.detail;
        return false;
    }
    return true;
}

bool remove_heroic_integration(std::string& error) {
    if (::geteuid() == 0) {
        error = "não remover como root";
        return false;
    }
    const auto dest = heroic_integration_prefix();
    if (dest.empty()) {
        error = "HOME ausente";
        return false;
    }
    std::error_code ec;
    const std::filesystem::path prefix(dest);
    const auto layer = prefix / "native-capture";
    if (!safe_integration_dirs(prefix)) {
        error = "diretório de integração inválido";
        return false;
    }
    std::filesystem::remove(prefix / kWrapperName, ec);
    std::filesystem::remove(prefix / "VERSION", ec);
    std::filesystem::remove(layer / kLayerJson, ec);
    std::filesystem::remove(layer / kLayerSo, ec);
    std::filesystem::remove(layer, ec);
    std::filesystem::remove(prefix, ec);
    if (inspect_heroic_integration().present) {
        error = "ficheiros residuais";
        return false;
    }
    return true;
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
        if (!valid_app_id(a.id)) {
            ++pos;
            continue;
        }
        if (a.id.rfind("steam:", 0) == 0) {
            a.origin = Origin::Steam;
            a.steam_appid = static_cast<std::uint32_t>(std::strtoul(a.id.c_str() + 6, nullptr, 10));
        } else if (a.id.rfind("epic:", 0) == 0) {
            a.origin = Origin::Epic;
        } else {
            a.origin = Origin::Native;
        }
        out.push_back(std::move(a));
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
        const char* origin = a.origin == Origin::Steam ? "steam" : a.origin == Origin::Epic ? "epic" : "native";
        o << perflens::sessions::json_object({{"id", a.id},
                                              {"name", a.name},
                                              {"origin", origin},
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
    if (app.origin == Origin::Epic) {
        const auto wrap = heroic_integration_prefix();
        const auto bin = wrap.empty() ? std::string(run) : wrap + "/perflens-run";
        plan.command = "PERFLENS_APP_ID=" + quote(app.id) + " " + quote(bin);
        if (!app.wrapper.empty()) {
            plan.command += " " + quote(app.wrapper);
        }
        return plan;
    }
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
    auto is_env = [](const std::string& t) {
        const auto eq = t.find('=');
        if (eq == std::string::npos || eq == 0) return false;
        const auto name = t.substr(0, eq);
        if (!std::isalpha(static_cast<unsigned char>(name[0])) && name[0] != '_') return false;
        return std::ranges::all_of(name, [](unsigned char c) { return std::isalnum(c) || c == '_'; });
    };
    auto base_name = [](std::string_view t) {
        const auto pos = t.rfind('/');
        return pos == std::string_view::npos ? t : t.substr(pos + 1);
    };
    auto is_run = [&](std::string_view t) { return base_name(t) == "perflens-run"; };
    auto is_gamemode = [&](std::string_view t) { return base_name(t) == "gamemoderun"; };
    auto is_wrapper = [&](std::string_view t) {
        const auto b = base_name(t);
        return b == "gamemoderun" || b == "mangohud" || b == "mangohud.x86_64" || b == "obs-gamecapture";
    };
    std::size_t command_marks{};
    bool has_run = false;
    bool has_gamemode = false;
    for (const auto& t : tokens) {
        if (t == "%command%") ++command_marks;
        if (is_run(t)) has_run = true;
        if (is_gamemode(t)) has_gamemode = true;
    }
    if (command_marks > 1) {
        plan.unparsed = true;
        plan.warning = "mais de um %command%; original preservado";
        plan.command = opts;
        return plan;
    }
    if (has_run) {
        plan.duplicated = true;
        if (opts.find("PERFLENS_APP_ID=") == std::string::npos) {
            plan.command = prefix + opts;
            plan.warning = "launcher já presente; identidade acrescentada";
        } else {
            plan.warning = "launcher já presente; original preservado";
            plan.command = opts;
        }
        return plan;
    }
    std::string env;
    std::size_t i = 0;
    for (; i < tokens.size(); ++i) {
        if (is_env(tokens[i])) env += tokens[i] + " ";
        else break;
    }
    const auto body = std::vector<std::string>(tokens.begin() + static_cast<std::ptrdiff_t>(i), tokens.end());
    if (command_marks == 1) {
        std::string rest;
        for (const auto& t : body) {
            if (!rest.empty()) rest += ' ';
            rest += t;
        }
        const auto gm = gamemode && !has_gamemode ? " gamemoderun " : " ";
        plan.command = env + prefix + quote(run) + gm + rest;
        return plan;
    }
    std::string wraps, args;
    bool wrappers_done = false;
    for (const auto& t : body) {
        if (!wrappers_done && is_wrapper(t)) {
            if (!wraps.empty()) wraps += ' ';
            wraps += t;
            if (is_gamemode(t)) has_gamemode = true;
            continue;
        }
        wrappers_done = true;
        if (is_wrapper(t)) {
            plan.unparsed = true;
            plan.warning = "wrappers misturados com argumentos; original preservado";
            plan.command = opts;
            return plan;
        }
        if (!args.empty()) args += ' ';
        args += t;
    }
    const auto gm = gamemode && !has_gamemode ? "gamemoderun " : "";
    std::string mid = quote(run) + " " + gm;
    if (!wraps.empty()) mid += wraps + " ";
    if (app.origin == Origin::Native && !app.native_path.empty()) {
        plan.command = env + prefix + mid + quote(app.native_path);
        if (!args.empty()) plan.command += " " + args;
    } else {
        plan.command = env + prefix + mid + "%command%";
        if (!args.empty()) plan.command += " " + args;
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
