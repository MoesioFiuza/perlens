#pragma once

#include <string>
#include <string_view>

namespace perflens::apps {

// Eixos independentes. Combinações degradadas são válidas; não há enum linear.
struct CaptureEvidence {
    bool discovered{false};
    bool components_installed{false};
    bool integration_configured{false};
    bool components_current{false};
    bool process_observed{false};
    bool receiver_available{false};
    bool layer_evidenced{false};
    bool frames_accepted{false};
    bool identity_confirmed{false};
    bool recording{false};
    bool identity_unknown{false};
    bool update_available{false};
    bool requires_integration{false};
};

inline const char* capture_status_label(const CaptureEvidence& e) noexcept {
    if (!e.receiver_available) return "Indisponível";
    if (e.recording && e.layer_evidenced) return "Gravando";
    if (e.layer_evidenced) return "Capturando";
    if (e.identity_unknown) return "Identidade desconhecida";
    if (e.update_available) return "Atualização disponível";
    if (!e.integration_configured) return e.requires_integration ? "Não configurado" : "Detectado";
    if (e.receiver_available) return "Aguardando";
    return "Detectado";
}

inline const char* origin_kind_label(std::string_view kind) noexcept {
    if (kind == "steam") return "Steam";
    if (kind == "epic") return "Epic / Heroic";
    if (kind == "native") return "Nativa";
    return "—";
}

} // namespace perflens::apps
