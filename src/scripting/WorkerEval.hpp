#pragma once

#include "Protocol.hpp"

namespace perflens::scripting {

[[nodiscard]] IpcResponse evaluate_isolated(const IpcRequest& req);

} // namespace perflens::scripting
