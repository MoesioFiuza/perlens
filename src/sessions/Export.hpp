#pragma once

#include "Database.hpp"

#include <string>
#include <vector>

namespace perflens::sessions {

[[nodiscard]] bool export_csv(const SessionStore& store, const std::string& session_id,
                              const std::vector<std::string>& metrics, const std::string& path,
                              bool overwrite, std::string& error);

[[nodiscard]] bool export_json(const SessionStore& store, const std::string& session_id,
                               const std::string& path, bool overwrite, std::string& error);

} // namespace perflens::sessions
