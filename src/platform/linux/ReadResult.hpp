#pragma once

#include "core/telemetry/MetricStatus.hpp"

#include <string>
#include <string_view>

namespace perflens::platform::linuxos {

enum class ReadError {
    NotFound,
    Permission,
    Io,
    Empty,
    TooLarge,
    Parse
};

[[nodiscard]] constexpr core::MetricStatus to_status(ReadError error) noexcept {
    switch (error) {
    case ReadError::NotFound:
        return core::MetricStatus::Unavailable;
    case ReadError::Permission:
        return core::MetricStatus::PermissionDenied;
    case ReadError::Parse:
        return core::MetricStatus::Error;
    case ReadError::Io:
        return core::MetricStatus::Error;
    case ReadError::Empty:
        return core::MetricStatus::Unavailable;
    case ReadError::TooLarge:
        return core::MetricStatus::Error;
    }
    return core::MetricStatus::Error;
}

[[nodiscard]] constexpr std::string_view to_reason(ReadError error) noexcept {
    switch (error) {
    case ReadError::NotFound:
        return "Arquivo ausente";
    case ReadError::Permission:
        return "Sem permissão de leitura";
    case ReadError::Io:
        return "Erro de leitura";
    case ReadError::Empty:
        return "Conteúdo vazio";
    case ReadError::TooLarge:
        return "Arquivo excede o limite de leitura";
    case ReadError::Parse:
        return "Formato inesperado";
    }
    return "Erro de leitura";
}

} // namespace perflens::platform::linuxos
