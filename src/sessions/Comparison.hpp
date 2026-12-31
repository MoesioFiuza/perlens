#pragma once

#include "Database.hpp"
#include "FrameCompare.hpp"
#include "Types.hpp"

#include <string>

namespace perflens::sessions {

enum class AlignMode { Relative, Normalized, Marker };

[[nodiscard]] CompareResult compare_sessions(const SessionStore& store, const std::string& id_a,
                                             const std::string& id_b, AlignMode align,
                                             std::int64_t marker_a_ns, std::int64_t marker_b_ns,
                                             std::int64_t window_ns);

} // namespace perflens::sessions
