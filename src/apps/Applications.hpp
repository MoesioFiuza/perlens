#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace perflens::apps {

enum class Origin { Steam, Native, Epic };
// Game: sem indício de componente. Runtime: ferramenta de compatibilidade
// (declara toolmanifest.vdf). Component: redistribuível ou dados de suporte.
enum class Kind { Game, Runtime, Component };

struct Application {
    std::string id;
    std::string name;
    Origin origin{Origin::Steam};
    Kind kind{Kind::Game};
    bool portrait{false};
    std::string install_dir;
    std::string library_root;
    std::string artwork;
    std::string header;
    std::string icon;
    std::string notes;
    std::string launch_options;
    std::string profile{"default"};
    bool gamemode{false};
    std::uint32_t steam_appid{0};
    std::string native_path;
    std::string store;
    std::string launcher;
    std::string runtime;
    std::string wrapper;
};

struct HeroicIntegration {
    std::string prefix;
    std::string wrapper;
    std::string layer_dir;
    std::string version;
    bool present{false};
    bool current{false};
    std::string detail;
    bool source_available{false};
    bool update_available{false};
};

struct LaunchPlan {
    std::string command;
    std::string warning;
    bool duplicated{false};
    bool unparsed{false};
};

[[nodiscard]] std::vector<std::string> steam_roots();
[[nodiscard]] std::vector<Application> discover_steam();
[[nodiscard]] std::vector<Application> discover_heroic();
[[nodiscard]] std::string heroic_integration_prefix();
[[nodiscard]] HeroicIntegration inspect_heroic_integration(std::string_view expected_version = {},
                                                          std::string_view source_wrapper = {},
                                                          std::string_view source_layer_dir = {});
bool install_heroic_integration(std::string_view source_wrapper, std::string_view source_layer_dir,
                                std::string_view version, std::string& error);
bool remove_heroic_integration(std::string& error);

struct ComponentIntegrity {
    bool present{false};
    bool current{false};
    bool source_available{false};
    bool update_available{false};
    std::string detail;
};
[[nodiscard]] ComponentIntegrity inspect_capture_bundle(std::string_view installed_wrapper,
                                                        std::string_view installed_layer_dir,
                                                        std::string_view source_wrapper,
                                                        std::string_view source_layer_dir);
struct Artwork {
    std::string cover;
    std::string header;
    bool portrait{false};
};
// Procura apenas em disco, no cache local indicado (appcache/librarycache).
[[nodiscard]] Artwork find_artwork(const std::string& cache_dir, std::uint32_t appid);
[[nodiscard]] Kind classify_steam(std::uint32_t appid, const std::string& install_dir);
[[nodiscard]] std::optional<Application> native_application(std::string name, std::string path,
                                                            std::string notes);
[[nodiscard]] std::string applications_path();
[[nodiscard]] std::vector<Application> load_registry();
bool save_registry(const std::vector<Application>& apps, std::string& error);
[[nodiscard]] LaunchPlan compose_launch(const Application& app, std::string_view launcher,
                                        std::string_view user_options, bool gamemode);
[[nodiscard]] std::vector<Application> merge_catalog(std::vector<Application> steam,
                                                     const std::vector<Application>& registry);

} // namespace perflens::apps
