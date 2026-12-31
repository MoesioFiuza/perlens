#pragma once

// Session Library: agrupamento, identidade efectiva, ambiente histórico e
// resumos de desempenho. Sem Qt. As estatísticas vêm do motor de frames usado
// pela comparação A/B; aqui só se decide o que calcular e como guardar.
#include "Database.hpp"
#include "FrameCompare.hpp"

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace perflens::sessions {

// Versão analítica. Mudar o cálculo obriga a mudar esta cadeia: o cache antigo
// deixa de ser encontrado.
inline constexpr const char* kSummaryMethod = "present-intervals/2";

enum class GroupKind { Application, Multiple, System, Unassociated };

struct LibraryGroup {
    GroupKind kind{GroupKind::Unassociated};
    std::string app_id; // só em Application
    std::string name;   // nome histórico registado na sessão
};

// Nome de uma aplicação a partir do identificador persistente. Vazio: desconhecida.
using AppNameResolver = std::function<std::string(const std::string& app_id)>;

// Associações que valem para a sessão: as registadas ou, se a sessão ainda
// não foi avaliada, as declaradas pelo launcher. `derived` indica o segundo caso.
struct EffectiveApplications {
    std::vector<SessionApplication> apps;
    std::string state; // kAssoc* ou vazio (não avaliada)
    bool derived{false};
};

[[nodiscard]] EffectiveApplications effective_applications(const LibraryEntry& entry,
                                                           const AppNameResolver& resolve);
[[nodiscard]] LibraryGroup group_of(const LibraryEntry& entry, const EffectiveApplications& apps);
[[nodiscard]] std::string fallback_app_name(const std::string& app_id);

// Regista a associação declarada pelo launcher numa sessão terminada e ainda
// não avaliada. Nunca toca em decisões manuais. Devolve true se gravou.
bool materialize_association(SessionStore& store, const LibraryEntry& entry, const AppNameResolver& resolve,
                             std::string& error);

struct EnvironmentField {
    std::string key;
    std::string value; // vazio: desconhecido
};
// Ambiente registado na gravação. Nunca consulta a máquina actual.
[[nodiscard]] std::vector<EnvironmentField> library_environment(const LibraryEntry& entry);

// Abaixo desta fração da duração gravada o resumo é "limited", não "exact".

struct PerformanceSummary {
    // exact | limited | partial | unavailable | needs_stream | cancelled
    std::string status{"unavailable"};
    std::string reason;
    std::string method{kSummaryMethod};
    std::int64_t queue_id{0};
    std::string stream; // pid/início/instância/dispositivo/fila
    int streams{0};
    std::int64_t t0_ns{0};
    std::int64_t t1_ns{0};
    std::int64_t frames{0};
    std::int64_t gaps{0};
    std::int64_t losses{0};
    std::int64_t observed_ns{0};
    std::optional<double> fps, low1, low01, p95_ms, p99_ms, p999_ms, events_per_min, coverage;
    // pares "<métrica>.mean" / "<métrica>.max"
    std::vector<std::pair<std::string, double>> hardware;
    bool cached{false};

    [[nodiscard]] std::optional<double> hw(std::string_view key) const {
        for (const auto& [k, v] : hardware) {
            if (k == key) {
                return v;
            }
        }
        return std::nullopt;
    }
};

[[nodiscard]] std::string encode_summary(const PerformanceSummary& s);
[[nodiscard]] std::optional<PerformanceSummary> decode_summary(const std::string& payload);

// Fila escolhida para o resumo: a única existente ou a indicada pelo utilizador
// em `summary.stream`. Com várias filas e sem escolha devolve nullopt.
[[nodiscard]] std::optional<FrameQueueRef> summary_queue(const LibraryEntry& entry);
[[nodiscard]] std::string queue_identity(const FrameQueueRef& q);

// Resumo da sessão inteira. `db` é uma conexão só de leitura do chamador
// (fora da thread principal). Grava no cache apenas sessões concluídas.
[[nodiscard]] PerformanceSummary summarize_session(SessionStore& store, sqlite3* db, const LibraryEntry& entry,
                                                   const std::atomic<bool>* cancel);

} // namespace perflens::sessions
