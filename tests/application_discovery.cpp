#include "apps/Applications.hpp"
#include "apps/KeyValues.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>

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

    if (fails) {
        std::cerr << fails << " falhas\n";
        return 1;
    }
    std::cout << "application-discovery: ok\n";
    return 0;
}
