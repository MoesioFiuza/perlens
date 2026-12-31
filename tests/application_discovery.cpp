#include "apps/Applications.hpp"
#include "apps/AppId.hpp"
#include "apps/KeyValues.hpp"
#include "core/Version.hpp"
#include "scripting/JsonMini.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <unistd.h>

static int fails = 0;
static void expect(bool ok, std::string_view msg) {
    if (!ok) {
        std::cerr << "FAIL " << msg << "\n";
        ++fails;
    } else {
        std::cout << "  ok " << msg << "\n";
    }
}

int main() {
    perflens::apps::KvNode root;
    std::string error;
    const char* vdf = R"("libraryfolders"
{
	"0"
	{
		"path"		"/mnt/games/SteamLibrary"
		"apps"
		{
			"3669870"		"1"
		}
	}
}
)";
    expect(parse_keyvalues(vdf, root, error), "parse libraryfolders");
    expect(root.child("0") && root.child("0")->get("path") == "/mnt/games/SteamLibrary", "path extra");

    const char* acf = R"("AppState"
{
	"appid"		"3669870"
	"name"		"Control Resonant"
	"installdir"		"Control Resonant"
}
)";
    perflens::apps::KvNode app;
    expect(parse_keyvalues(acf, app, error) && app.get("name") == "Control Resonant", "acf name");
    expect(app.get("appid") == "3669870", "acf appid");

    perflens::apps::Application a;
    a.id = "steam:3669870";
    a.name = "Control Resonant";
    a.origin = perflens::apps::Origin::Steam;
    auto plan = compose_launch(a, "/home/user/.local/bin/perflens-run", "", false);
    expect(plan.command.find("PERFLENS_APP_ID=") != std::string::npos, "app id");
    expect(plan.command.find("perflens-run") != std::string::npos, "launcher");
    expect(plan.command.find("%command%") != std::string::npos, "%command%");
    expect(plan.command.find("capture.sock") == std::string::npos, "sem socket no comando");

    auto gm = compose_launch(a, "perflens-run", "", true);
    expect(gm.command.find("gamemoderun") != std::string::npos, "gamemode");

    auto dup = compose_launch(a, "perflens-run", "perflens-run %command%", false);
    expect(dup.duplicated && dup.command.find("perflens-run %command%") != std::string::npos, "não duplicar");

    auto bad = compose_launch(a, "perflens-run", "\"unterminated", false);
    expect(bad.unparsed, "aspas");

    auto env = compose_launch(a, "perflens-run", "MANGOHUD=1 %command%", false);
    expect(env.command.find("MANGOHUD=1") != std::string::npos, "preservar env");
    expect(env.command.find("perflens-run") != std::string::npos, "envolver");

    // Cache de artwork: três disposições, sem rede.
    namespace fs = std::filesystem;
    const auto base = fs::current_path() / "perflens-artwork-check";
    fs::remove_all(base);
    const auto cache = base / "appcache" / "librarycache";
    auto touch = [](const fs::path& p) {
        fs::create_directories(p.parent_path());
        std::ofstream(p) << "x";
    };
    touch(cache / "10" / "abcdef" / "library_capsule.jpg");
    touch(cache / "10" / "012345" / "library_header.jpg");
    touch(cache / "10" / "ffffff" / "library_hero.jpg");
    touch(cache / "20" / "library_600x900.jpg");
    touch(cache / "30_library_600x900.jpg");
    touch(cache / "40" / "header.jpg");
    touch(cache / "40" / "c9036837d770245e72fc968c04a77966594930b5.jpg");
    using perflens::apps::find_artwork;
    const auto hashed = find_artwork(cache.string(), 10);
    expect(hashed.portrait && hashed.cover.ends_with("abcdef/library_capsule.jpg"), "capa em subdirectório de hash");
    expect(hashed.header.ends_with("012345/library_header.jpg"), "header em subdirectório de hash");
    expect(find_artwork(cache.string(), 20).portrait, "capa por AppID");
    expect(find_artwork(cache.string(), 30).portrait, "capa em disposição plana");
    const auto wide = find_artwork(cache.string(), 40);
    expect(!wide.portrait && wide.cover.ends_with("40/header.jpg"), "só header: não é retrato");
    expect(find_artwork(cache.string(), 50).cover.empty(), "sem artwork: fallback");

    // Classificação: manifesto de ferramenta e AppID, nunca o nome.
    using perflens::apps::Kind;
    using perflens::apps::classify_steam;
    touch(base / "common" / "AnyTool" / "toolmanifest.vdf");
    fs::create_directories(base / "common" / "Proton Racing Game");
    expect(classify_steam(999001, (base / "common" / "AnyTool").string()) == Kind::Runtime, "toolmanifest: runtime");
    expect(classify_steam(999002, (base / "common" / "Proton Racing Game").string()) == Kind::Game,
           "nome parecido não exclui");
    expect(classify_steam(228980, "") == Kind::Component, "redistribuíveis por AppID");
    expect(classify_steam(3669870, "/inexistente") == Kind::Game, "desconhecido permanece jogo");

    perflens::apps::Application gone;
    gone.id = "steam:123";
    gone.origin = perflens::apps::Origin::Steam;
    perflens::apps::Application manual;
    manual.id = "native:abc";
    manual.origin = perflens::apps::Origin::Native;
    const auto merged = perflens::apps::merge_catalog({a}, {gone, manual});
    expect(merged.size() == 2, "Steam desinstalado não gera cartão");
    fs::remove_all(base);

    expect(perflens::apps::valid_app_id("epic:dc9d2e595d0e4650b35d659f90d41059"), "epic alan wake 2");
    expect(!perflens::apps::valid_app_id("epic:dc9d2e595d0e4650b35d659f90d41059/../x"), "epic path recusado");

    const auto isolated = fs::temp_directory_path() / ("perflens-heroic-" + std::to_string(::getpid()));
    fs::remove_all(isolated);
    const auto cfg = isolated / "config";
    const auto game = isolated / "game";
    const auto hid = std::string("dc9d2e595d0e4650b35d659f90d41059");
    fs::create_directories(cfg / "heroic" / "legendaryConfig" / "legendary");
    fs::create_directories(cfg / "heroic" / "GamesConfig");
    fs::create_directories(cfg / "heroic" / "icons");
    fs::create_directories(game);
    {
        std::ofstream(cfg / "heroic" / "legendaryConfig" / "legendary" / "installed.json")
            << "{\n  \"" << hid << "\": {\n    \"title\": \"Alan Wake 2\",\n    \"app_name\": \""
            << hid << "\",\n    \"install_path\": \"" << game.string()
            << "\",\n    \"platform\": \"Windows\"\n  }\n}\n";
        std::ofstream(cfg / "heroic" / "GamesConfig" / (hid + ".json"))
            << "{\n  \"" << hid << "\": {\n    \"useGameMode\": true,\n    \"wrapperOptions\": [\n      { \"exe\": \""
            << (isolated / "bgmod").string()
            << "\", \"args\": \"\" }\n    ],\n    \"wineVersion\": { \"name\": \"GE-Proton11-3\" }\n  }\n}\n";
        std::ofstream(cfg / "heroic" / "icons" / (hid + ".jpg")) << "x";
        std::ofstream(isolated / "bgmod") << "x";
    }
    const auto old_home = std::getenv("HOME");
    const auto old_xdg = std::getenv("XDG_CONFIG_HOME");
    ::setenv("HOME", isolated.string().c_str(), 1);
    ::setenv("XDG_CONFIG_HOME", cfg.string().c_str(), 1);
    const auto heroic = perflens::apps::discover_heroic();
    expect(heroic.size() == 1 && heroic[0].id == "epic:" + hid, "descoberta epic");
    expect(heroic[0].name == "Alan Wake 2" && heroic[0].runtime == "GE-Proton11-3", "metadados heroic");
    expect(heroic[0].wrapper.find("bgmod") != std::string::npos && heroic[0].gamemode, "wrapper e GameMode");
    expect(heroic[0].origin == perflens::apps::Origin::Epic && heroic[0].store == "Epic Games", "loja epic");
    expect(heroic[0].id.find("steam:") == std::string::npos, "sem identidade steam");
    auto epic_plan = compose_launch(heroic[0], "/tmp/perflens-run", "", false);
    expect(epic_plan.command.find("epic:" + hid) != std::string::npos, "claim epic no comando");
    expect(epic_plan.command.find("%command%") == std::string::npos, "epic sem %command%");

    perflens::apps::Application ghost;
    ghost.id = "epic:missing";
    ghost.origin = perflens::apps::Origin::Epic;
    const auto merged_epic = perflens::apps::merge_catalog(heroic, {ghost});
    expect(merged_epic.size() == 1, "epic desinstalado não gera cartão");

    fs::create_directories(isolated / "Games" / "Heroic");
    const auto src = isolated / "src";
    fs::create_directories(src / "native-capture");
    {
        std::ofstream(src / "perflens-run") << "#!/bin/sh\nexec \"$@\"\n";
        std::ofstream(src / "native-capture" / "VK_LAYER_PERFLENS_frame_capture.json") << "{}";
        unsigned char elf[64]{};
        elf[0] = 0x7f;
        elf[1] = 'E';
        elf[2] = 'L';
        elf[3] = 'F';
        elf[4] = 2;
        elf[5] = 1;
        elf[18] = 0x3e;
        std::ofstream(src / "native-capture" / "libperflens_frame_layer.so", std::ios::binary)
            .write(reinterpret_cast<char*>(elf), sizeof elf);
    }
    std::string err;
    expect(perflens::apps::install_heroic_integration((src / "perflens-run").string(),
                                                      (src / "native-capture").string(),
                                                      perflens::core::kAppVersion, err),
           "instalar integração");
    const auto inspect = [&] {
        return perflens::apps::inspect_heroic_integration(perflens::core::kAppVersion,
                                                          (src / "perflens-run").string(),
                                                          (src / "native-capture").string());
    };
    const auto st = inspect();
    expect(st.current && st.present, "integração atual");
    expect(st.prefix.find(isolated.string()) == 0, "prefixo derivado de HOME");
    std::ofstream(src / "native-capture" / "VK_LAYER_PERFLENS_frame_capture.json") << "[]";
    const auto changed = inspect();
    expect(!changed.current && changed.update_available, "manifesto diferente com mesmo tamanho e versão");
    const auto unknown = perflens::apps::inspect_heroic_integration(perflens::core::kAppVersion);
    expect(!unknown.current && !unknown.update_available, "sem referência não se infere atualização");
    expect(perflens::apps::remove_heroic_integration(err) && !perflens::apps::inspect_heroic_integration().present,
           "remover integração");

    if (old_home) ::setenv("HOME", old_home, 1);
    else ::unsetenv("HOME");
    if (old_xdg) ::setenv("XDG_CONFIG_HOME", old_xdg, 1);
    else ::unsetenv("XDG_CONFIG_HOME");
    fs::remove_all(isolated);

    {
        using perflens::scripting::Json;
        Json spaced;
        const char* body = "{\n  \"app_name\": \"dc9d2e595d0e4650b35d659f90d41059\",\n"
                           "  \"title\": \"Alan Wake \\u0032\"\n}\n";
        expect(perflens::scripting::json_document(body, spaced) && spaced.str("app_name").size() == 32
                   && spaced.str("title") == "Alan Wake 2",
               "JSON indentado e Unicode");
    }

    const auto live_manifest =
        fs::path(old_home ? old_home : "") / ".var/app/com.heroicgameslauncher.hgl/config/heroic/"
        / "legendaryConfig" / "legendary" / "installed.json";
    if (old_home && fs::is_regular_file(live_manifest)) {
        auto steam = perflens::apps::discover_steam();
        auto heroic_live = perflens::apps::discover_heroic();
        steam.insert(steam.end(), heroic_live.begin(), heroic_live.end());
        const auto catalog = perflens::apps::merge_catalog(std::move(steam), perflens::apps::load_registry());
        const auto it = std::find_if(catalog.begin(), catalog.end(), [](const auto& g) {
            return g.id == "epic:dc9d2e595d0e4650b35d659f90d41059";
        });
        expect(it != catalog.end(), "manifesto real: Alan Wake 2 no catálogo");
        if (it != catalog.end()) {
            expect(it->name == "Alan Wake 2" && it->origin == perflens::apps::Origin::Epic, "nome e origem Epic");
            expect(it->store == "Epic Games" && it->launcher == "Heroic Flatpak", "loja e launcher");
            expect(it->runtime == "GE-Proton11-3" && it->gamemode, "Proton e GameMode");
            expect(it->id.find("steam:") == std::string::npos, "sem steam:2638890");
            expect(it->wrapper.find("bgmod") != std::string::npos, "wrapper BGMod");
            expect(!it->artwork.empty(), "capa local");
        }
    }

    if (fails) {
        std::cerr << fails << " falhas\n";
        return 1;
    }
    std::cout << "application-discovery: ok\n";
    return 0;
}
