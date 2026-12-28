#pragma once

#include "diagnostics/BuiltinRules.hpp"

#include <string>
#include <vector>

namespace perflens::scripting {

enum class ScriptKind { Internal, Template, Custom };

struct ScriptRecord {
    std::string id;
    std::string name;
    std::string source;
    ScriptKind kind{ScriptKind::Custom};
    bool enabled{false};
    bool read_only{true};
    bool dirty{false};
};

class ScriptStore {
public:
    ScriptStore();

    [[nodiscard]] std::vector<ScriptRecord> list() const;
    [[nodiscard]] ScriptRecord get(const std::string& id) const;
    [[nodiscard]] bool import_authorized() const noexcept { return import_authorized_; }
    void authorize_import(bool on);

    [[nodiscard]] bool create(const std::string& id, const std::string& name, const std::string& source,
                              std::string& error);
    [[nodiscard]] bool save(const std::string& id, const std::string& source, std::string& error);
    [[nodiscard]] bool rename(const std::string& id, const std::string& next, std::string& error);
    [[nodiscard]] bool duplicate(const std::string& id, const std::string& next, std::string& error);
    [[nodiscard]] bool remove(const std::string& id, bool confirmed, std::string& error);
    [[nodiscard]] bool import_file(const std::string& path, std::string& error);
    [[nodiscard]] bool export_file(const std::string& id, const std::string& path, std::string& error);
    [[nodiscard]] bool set_enabled(const std::string& id, bool enabled, std::string& error);

    [[nodiscard]] std::vector<std::string> enabled_custom() const;
    [[nodiscard]] const std::string& root() const { return root_; }

private:
    [[nodiscard]] static bool valid_id(std::string_view id);
    [[nodiscard]] std::string custom_path(const std::string& id) const;
    [[nodiscard]] bool atomic_write(const std::string& path, std::string_view data, std::string& error);
    void load_enabled();
    void persist_enabled();

    std::string root_;
    bool import_authorized_{false};
    std::vector<std::string> enabled_;
};

} // namespace perflens::scripting
