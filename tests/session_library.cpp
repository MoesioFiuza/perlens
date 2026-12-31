// Session Library: schema 4, migração, associações, metadados e resumos.
// Todos os dados são sintéticos e vivem num directório temporário.
#include "sessions/Library.hpp"

#include <atomic>
#include <clocale>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>
#include <sys/stat.h>

namespace {
using namespace perflens;
using namespace perflens::sessions;

int fails = 0;
void expect(bool ok, const char* msg) {
    if (!ok) {
        std::cerr << "FAIL " << msg << "\n";
        ++fails;
    } else {
        std::cout << "  ok " << msg << "\n";
    }
}

struct Scratch {
    std::string path;
    Scratch() {
        auto tmpl = (std::filesystem::temp_directory_path() / "perflens-library-XXXXXX").string();
        if (::mkdtemp(tmpl.data())) {
            path = tmpl;
        }
    }
    ~Scratch() {
        std::error_code ec;
        if (!path.empty()) {
            std::filesystem::remove_all(path, ec);
        }
    }
    DataPaths paths(const std::string& name) const {
        const auto root = path + '/' + name;
        std::filesystem::create_directories(root);
        return {root, root + "/sessions.sqlite", root + "/sessions.lock"};
    }
};

std::int64_t scalar(const std::string& db_path, const std::string& sql) {
    std::string error;
    SqliteDb db;
    SqliteStmt st;
    if (!db.open(db_path, SQLITE_OPEN_READONLY, error) || !st.prepare(db.get(), sql.c_str(), error)
        || st.step() != SQLITE_ROW) {
        return -1;
    }
    return st.column_int64(0);
}

bool raw(const std::string& db_path, const std::string& sql) {
    std::string error;
    SqliteDb db;
    return db.open(db_path, SQLITE_OPEN_READWRITE, error) && db.exec(sql.c_str(), error);
}

bool add_session(SessionStore& store, const std::string& id, const std::string& state = "completed",
                 std::int64_t duration_ns = 6'000'000'000) {
    SessionSummary row;
    row.id = id;
    row.name = "Sessão";
    row.origin = "demo";
    row.state = "recording";
    row.started_unix = 1'798'000'000;
    row.perflens_version = "test";
    std::string error;
    if (!store.insert_session(row, R"({"distribution":"Fedora","governor":"1","epp":"1",)"
                                   R"("declared.preset":"Alto","device.cpu.0":"AMD Ryzen 9 5900XT ",)"
                                   R"("device.gpu.card1":"AMD Radeon RX 9070 XT amdgpu"})",
                              error)) {
        std::cerr << error << "\n";
        return false;
    }
    if (state == "recording") {
        return true;
    }
    return store.update_state(id, state_from_string(state), row.started_unix + 6, duration_ns, {}, error);
}

// frames a cada `step_ns`, numa fila identificada por (pid, queue).
bool add_frames(SessionStore& store, const std::string& id, std::uint32_t pid, std::uint64_t queue, int count,
                std::uint64_t step_ns, const std::string& declared = {}, std::uint64_t swapchains = 1) {
    PersistSnapshot snap;
    snap.frame_only = true;
    snap.producers.push_back({pid, 1000 + pid, "game.exe", declared});
    for (int i = 0; i < count; ++i) {
        FrameObservation o;
        o.call.pid = pid;
        o.call.process_start = 1000 + pid;
        o.call.instance = o.call.device = 1;
        o.call.queue = queue;
        o.call.sequence = static_cast<std::uint64_t>(i + 1);
        o.call.enter_ns = o.call.return_ns = 1'000'000'000ull + static_cast<std::uint64_t>(i) * step_ns;
        o.call.target_count = 1;
        o.call.targets[0].swapchain = 1 + (static_cast<std::uint64_t>(i) % swapchains);
        o.received_ns = o.call.return_ns;
        o.recording_epoch = 1;
        snap.frames.push_back(o);
    }
    PersistenceStats stats;
    std::string error;
    if (!store.write_snapshot(id, snap, 1'000'000'000, stats, error)) {
        std::cerr << error << "\n";
        return false;
    }
    return true;
}

LibraryEntry entry(const SessionStore& store, const std::string& id) {
    return store.library_entry(id).value_or(LibraryEntry{});
}

std::string resolve(const std::string& id) {
    return id == "steam:3669870" ? "CONTROL Resonant" : std::string{};
}

void fresh_and_associations(const Scratch& scratch) {
    std::cout << "schema 4 novo\n";
    const auto paths = scratch.paths("fresh");
    SessionStore store;
    std::string error;
    expect(store.open(paths, true, error), "abrir banco novo");
    expect(store.library_ready() && store.stored_schema() == kSchemaVersion, "schema 4 pronto");
    expect(store.migration_backup().empty(), "banco novo não gera backup");
    expect(scalar(paths.db, "PRAGMA foreign_key_check") == -1, "sem violações de chave estrangeira");

    expect(add_session(store, "sys"), "sessão sem frames");
    expect(add_session(store, "old") && add_frames(store, "old", 10, 1, 600, 10'000'000), "sessão antiga com frames");
    expect(add_session(store, "one") && add_frames(store, "one", 11, 1, 600, 10'000'000, "steam:3669870"),
           "sessão com identidade declarada");
    expect(add_session(store, "two") && add_frames(store, "two", 12, 1, 300, 10'000'000, "steam:3669870")
               && add_frames(store, "two", 13, 1, 200, 20'000'000, "steam:2638890"),
           "sessão com duas aplicações");

    auto sys = entry(store, "sys");
    auto old = entry(store, "old");
    expect(group_of(sys, effective_applications(sys, resolve)).kind == GroupKind::System,
           "sem frames nem associação: sessão de sistema");
    expect(group_of(old, effective_applications(old, resolve)).kind == GroupKind::Unassociated,
           "frames sem identidade: não associada");
    expect(old.producers.size() == 1 && old.producers[0].comm == "game.exe" && old.producers[0].declared_app.empty(),
           "produtor registado sem identidade declarada");

    auto one = entry(store, "one");
    auto eff = effective_applications(one, resolve);
    expect(eff.derived && eff.apps.size() == 1 && eff.apps[0].role == "primary"
               && eff.apps[0].app_name == "CONTROL Resonant" && eff.apps[0].source == "launcher",
           "uma identidade declarada: principal automática");
    expect(materialize_association(store, one, resolve, error), "associação automática gravada");
    one = entry(store, "one");
    expect(one.applications.size() == 1 && one.meta(kAssocKey) == kAssocAuto, "estado automático persistido");
    expect(!materialize_association(store, one, resolve, error), "associação automática não se repete");

    auto two = entry(store, "two");
    eff = effective_applications(two, resolve);
    expect(eff.apps.size() == 2 && eff.apps[0].role == "secondary" && eff.apps[1].role == "secondary",
           "várias identidades: nenhuma principal arbitrária");
    expect(group_of(two, eff).kind == GroupKind::Multiple, "grupo de múltiplas aplicações");
    expect(eff.apps[1].app_name == "Aplicação Steam 2638890" || eff.apps[0].app_name == "Aplicação Steam 2638890",
           "aplicação fora do catálogo mantém rótulo neutro");
    expect(materialize_association(store, two, resolve, error), "associações múltiplas gravadas");
    expect(store.promote_application("two", "steam:2638890", error), "definir principal depois");
    expect(store.promote_application("two", "steam:3669870", error), "trocar principal");
    two = entry(store, "two");
    expect(two.applications.size() == 2 && two.applications[0].app_id == "steam:3669870"
               && two.applications[0].role == "primary" && two.applications[1].role == "secondary"
               && two.meta(kAssocKey) == kAssocManual,
           "troca de principal atómica, uma só principal");
    expect(!store.promote_application("two", "steam:1", error), "principal inexistente recusada");
    expect(entry(store, "two").applications[0].role == "primary", "falha não deixa a sessão sem principal");
    expect(!raw(paths.db, "INSERT INTO session_applications VALUES('two','steam:9','x','primary','manual',0)"),
           "índice único impede segunda principal");

    // Precedência manual.
    expect(store.dissociate("one", {}, kAssocRejected, error), "remover associação automática");
    one = entry(store, "one");
    eff = effective_applications(one, resolve);
    expect(eff.apps.empty() && !eff.derived && eff.state == kAssocRejected,
           "associação rejeitada não reaparece");
    expect(!materialize_association(store, one, resolve, error), "rejeição resiste à reavaliação");
    expect(group_of(one, eff).kind == GroupKind::Unassociated, "sessão rejeitada fica não associada");
    expect(one.producers[0].declared_app == "steam:3669870", "evidência do produtor intacta");

    // Associação manual e reversão de uma sessão antiga.
    const SessionApplication manual{"steam:3669870", "CONTROL Resonant", "primary", "manual", 0};
    expect(store.associate("old", {manual}, true, kAssocManual, error), "associação manual");
    old = entry(store, "old");
    expect(group_of(old, effective_applications(old, resolve)).app_id == "steam:3669870", "sessão agrupada na aplicação");
    expect(store.dissociate("old", {}, kAssocNone, error), "desfazer associação");
    old = entry(store, "old");
    expect(old.applications.empty() && old.meta(kAssocKey) == kAssocNone
               && group_of(old, effective_applications(old, resolve)).kind == GroupKind::Unassociated,
           "associação reversível, mantida sem associação");
    expect(old.producers.size() == 1 && old.queues.size() == 1, "processos e streams inalterados");
    expect(store.associate("sys", {manual}, true, kAssocManual, error)
               && store.dissociate("sys", {}, kAssocNone, error),
           "sessão de sistema associada e desfeita");
    sys = entry(store, "sys");
    expect(group_of(sys, effective_applications(sys, resolve)).kind == GroupKind::Unassociated,
           "decisão explícita prevalece sobre o agrupamento de sistema");
    const SessionApplication bad{"control.exe", "x", "primary", "manual", 0};
    expect(!store.associate("old", {bad}, true, kAssocManual, error), "identificador não persistente recusado");
    const SessionApplication second{"native:abc", "y", "primary", "manual", 0};
    expect(!store.associate("old", {manual, second}, true, kAssocManual, error), "duas principais recusadas");

    // Nome histórico sobrevive à desinstalação: o catálogo já não resolve.
    expect(store.associate("old", {manual}, true, kAssocManual, error), "reassociar");
    old = entry(store, "old");
    const auto gone = effective_applications(old, [](const std::string&) { return std::string{}; });
    expect(group_of(old, gone).name == "CONTROL Resonant", "nome registado preservado sem catálogo");

    // Metadados.
    std::cout << "metadados\n";
    expect(store.set_metadata("old", {{"declared.preset", "Ultra"}, {"notes", "linha 1\nlinha 2"}, {"tags", "rt, fsr"}},
                              error),
           "gravar metadados");
    expect(!store.set_metadata("old", {{"qualquer.coisa", "x"}}, error), "chave desconhecida recusada");
    expect(!store.set_metadata("old", {{"declared.preset", std::string(121, 'x')}}, error), "tamanho limitado");
    expect(!store.set_metadata("old", {{"notes", std::string("a\x01" "b")}}, error), "caracteres de controlo recusados");
    expect(!store.set_metadata("old", {{"declared.preset", "Médio"}, {"bogus", "1"}}, error)
               && entry(store, "old").meta("declared.preset") == "Ultra",
           "lote inválido não grava nada");
    const auto env_before = store.fingerprint_json("old");
    expect(declared_for(store, "old", env_before).preset == "Ultra", "metadado editável prevalece sobre o legado");
    expect(declared_for(store, "one", store.fingerprint_json("one")).preset == "Alto", "declarado legado lido do JSON");
    expect(declared_for(store, "one", store.fingerprint_json("one")).upscaler.empty(), "ausente continua desconhecido");
    DeclaredGraphics g;
    g.upscaler = "FSR";
    g.optiscaler = "sim";
    expect(merge_declared_graphics(store, "old", g, error), "gravar configuração declarada");
    const auto dg = declared_for(store, "old", store.fingerprint_json("old"));
    expect(dg.upscaler == "FSR" && dg.optiscaler == "sim" && dg.fg.empty(), "OptiScaler não implica Frame Generation");
    expect(store.fingerprint_json("old") == env_before, "ambiente histórico inalterado");
    expect(store.set_metadata("old", {{"declared.preset", ""}}, error)
               && declared_for(store, "old", env_before).preset == "Alto",
           "remover o metadado volta ao legado");
    std::string governor = "?";
    std::string cpu;
    std::string driver;
    for (const auto& f : library_environment(entry(store, "old"))) {
        if (f.key == "governor") governor = f.value;
        if (f.key == "cpu") cpu = f.value;
        if (f.key == "driver") driver = f.value;
    }
    expect(governor.empty(), "governor histórico \"1\" apresentado como desconhecido");
    expect(cpu == "AMD Ryzen 9 5900XT" && driver == "amdgpu", "hardware histórico lido do registo");

    // Resumos.
    std::cout << "resumos\n";
    SqliteDb ro;
    expect(ro.open(paths.db, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, error), "conexão de leitura do worker");
    auto s = summarize_session(store, ro.get(), entry(store, "old"), nullptr);
    expect(s.status == "exact" && !s.cached && s.frames == 599, "resumo exacto");
    expect(s.fps && *s.fps > 99.9 && *s.fps < 100.1, "FPS médio pelo tempo total");
    expect(s.low1 && s.p99_ms && !s.p999_ms && !s.low01, "percentis sem amostra suficiente ficam ausentes");
    expect(s.coverage && *s.coverage > 0.99, "cobertura");
    {
        // A aplicação Qt corre com o locale do utilizador (vírgula decimal).
        const std::string saved = std::setlocale(LC_ALL, nullptr);
        const bool comma = std::setlocale(LC_ALL, "pt_BR.UTF-8") || std::setlocale(LC_ALL, "de_DE.UTF-8");
        PerformanceSummary sample;
        sample.status = "exact";
        sample.fps = 71.4285714;
        sample.p99_ms = 14.5;
        sample.hardware.emplace_back("gpu.power.mean", 251.25);
        const auto text = encode_summary(sample);
        const auto back = decode_summary(text);
        std::setlocale(LC_ALL, saved.c_str());
        expect(text.find(',') == std::string::npos && back && back->fps && std::abs(*back->fps - 71.4285714) < 1e-6
                   && back->hw("gpu.power.mean"),
               comma ? "resumo independente do locale (vírgula decimal)" : "resumo independente do locale");
        expect(!decode_summary("status=exact\nfps=71,4\n"), "número ilegível invalida o registo");
    }
    auto again = summarize_session(store, ro.get(), entry(store, "old"), nullptr);
    expect(again.cached && again.status == "exact" && again.frames == 599 && again.fps
               && std::abs(*again.fps - *s.fps) < 1e-6 && !again.p999_ms,
           "segunda leitura vem do cache");
    SummaryKey key{"old", entry(store, "old").queues[0].id, 0, 0, 0, kSummaryMethod};
    auto hit = store.cached_summary(key);
    expect(hit && hit->source_frames == 600 && hit->source_last_id > 0, "cache regista a revisão da fonte");
    auto other = key;
    other.method = "present-intervals/1";
    expect(!store.cached_summary(other), "outra versão analítica não reaproveita o cache");
    if (hit) {
        auto stale = *hit;
        stale.source_frames = 599;
        stale.payload = "status=exact\nfps=1\nframes=1\n";
        expect(store.store_summary(stale, error), "simular cache de fonte diferente");
        const auto fixed = summarize_session(store, ro.get(), entry(store, "old"), nullptr);
        expect(!fixed.cached && fixed.fps && *fixed.fps > 99, "cache divergente é recalculado");
        stale.source_frames = 600;
        stale.payload = "lixo";
        expect(store.store_summary(stale, error), "simular cache corrompido");
        expect(!summarize_session(store, ro.get(), entry(store, "old"), nullptr).cached, "cache ilegível é recalculado");
    }
    for (int i = 1; i <= 20; ++i) {
        SummaryRecord r;
        r.key = key;
        r.key.t0_ns = i;
        r.key.t1_ns = i + 1;
        r.status = "exact";
        r.payload = "status=exact\n";
        r.computed_unix = 1000 + i;
        (void)store.store_summary(r, error);
    }
    expect(scalar(paths.db, "SELECT COUNT(*) FROM session_summaries WHERE session_id='old'") == kSummaryCachePerQueue,
           "cache limitado por fila");
    SummaryRecord big;
    big.key = key;
    big.status = "exact";
    big.payload.assign(20000, 'x');
    expect(!store.store_summary(big, error), "payload excessivo recusado");

    auto multi = summarize_session(store, ro.get(), entry(store, "two"), nullptr);
    expect(multi.status == "needs_stream" && multi.streams == 2 && !multi.fps,
           "vários streams: nenhum é escolhido automaticamente");
    const auto slow = entry(store, "two").queues[1];
    expect(store.set_metadata("two", {{"summary.stream", queue_identity(slow)}}, error), "utilizador escolhe o stream");
    multi = summarize_session(store, ro.get(), entry(store, "two"), nullptr);
    expect(multi.status == "exact" && multi.frames == 199 && multi.fps && *multi.fps > 49.9 && *multi.fps < 50.1
               && multi.stream == queue_identity(slow),
           "resumo só do stream escolhido, sem misturar");

    auto none = summarize_session(store, ro.get(), entry(store, "sys"), nullptr);
    expect(none.status == "unavailable" && !none.fps, "sessão sem frames: resumo indisponível");
    expect(add_session(store, "cut", "interrupted") && add_frames(store, "cut", 20, 1, 300, 10'000'000),
           "sessão interrompida");
    auto cut = summarize_session(store, ro.get(), entry(store, "cut"), nullptr);
    expect(cut.status == "partial" && cut.fps, "sessão interrompida: resumo parcial");
    expect(scalar(paths.db, "SELECT COUNT(*) FROM session_summaries WHERE session_id='cut'") == 0,
           "resumo parcial não é guardado como definitivo");
    expect(add_session(store, "swp") && add_frames(store, "swp", 21, 1, 300, 10'000'000, {}, 2), "fila com duas swapchains");
    expect(summarize_session(store, ro.get(), entry(store, "swp"), nullptr).status == "limited",
           "várias swapchains na fila: resumo limitado");
    std::atomic<bool> cancel{true};
    expect(summarize_session(store, ro.get(), entry(store, "swp"), &cancel).status == "cancelled"
               || summarize_session(store, ro.get(), entry(store, "swp"), &cancel).cached,
           "cancelamento respeitado");
    expect(add_session(store, "few") && add_frames(store, "few", 22, 1, 400, 10'000'000), "sessão a cancelar");
    expect(summarize_session(store, ro.get(), entry(store, "few"), &cancel).status == "cancelled"
               && scalar(paths.db, "SELECT COUNT(*) FROM session_summaries WHERE session_id='few'") == 0,
           "resumo cancelado não é guardado");

    // Consultas durante gravação.
    std::cout << "consultas durante gravação\n";
    expect(add_session(store, "live", "recording"), "sessão em gravação");
    std::atomic<bool> stop{false};
    std::atomic<int> written{0};
    std::thread writer([&] {
        PersistenceStats stats;
        std::string werr;
        for (int i = 0; i < 60 && !stop; ++i) {
            if (add_frames(store, "live", 30, 1, 50, 10'000'000)) {
                ++written;
            }
            if (i % 10 == 9) {
                (void)store.checkpoint(false, stats, werr);
            }
        }
    });
    int reads = 0;
    bool consistent = true;
    while (written < 60 && reads < 5000) {
        const auto all = store.library();
        consistent = consistent && all.size() == 8;
        const auto live = summarize_session(store, ro.get(), entry(store, "live"), nullptr);
        consistent = consistent && (live.status == "partial" || live.status == "unavailable");
        ++reads;
    }
    stop = true;
    writer.join();
    PersistenceStats stats;
    expect(written == 60 && consistent && reads > 0, "biblioteca consultada enquanto o escritor grava");
    expect(store.checkpoint(true, stats, error) && stats.wal_frames == stats.wal_checkpointed,
           "checkpoint completo após as consultas");
    expect(scalar(paths.db, "SELECT COUNT(*) FROM session_summaries WHERE session_id='live'") == 0,
           "sessão activa sem resumo definitivo");

    // Exclusão em cascata.
    std::cout << "exclusão\n";
    expect(scalar(paths.db, "SELECT COUNT(*) FROM session_producers WHERE session_id='two'") == 2
               && scalar(paths.db, "SELECT COUNT(*) FROM session_summaries WHERE session_id='two'") == 1,
           "linhas dependentes existem");
    expect(store.remove("two", error), "excluir sessão");
    const char* dependents[] = {"session_producers", "session_applications", "session_metadata", "session_summaries",
                                "frame_queues", "frame_calls"};
    bool clean = true;
    for (const char* table : dependents) {
        clean = clean && scalar(paths.db, std::string("SELECT COUNT(*) FROM ") + table + " WHERE session_id='two'") == 0;
    }
    expect(clean, "ON DELETE CASCADE efectivo em todas as tabelas");
    expect(scalar(paths.db, "SELECT COUNT(*) FROM frame_calls WHERE session_id='old'") == 600, "outras sessões intactas");
    expect(scalar(paths.db, "PRAGMA foreign_key_check") == -1 && scalar(paths.db, "SELECT COUNT(*) FROM sessions") == 7,
           "integridade referencial após excluir");
    store.close();
}

// Banco schema 3: o schema base sem as tabelas da biblioteca.
DataPaths make_v3(const Scratch& scratch, const std::string& name) {
    const auto paths = scratch.paths(name);
    {
        SessionStore store;
        std::string error;
        if (!store.open(paths, true, error) || !add_session(store, "a") || !add_session(store, "b")
            || !add_frames(store, "b", 40, 1, 200, 10'000'000)) {
            std::cerr << "v3: " << error << "\n";
        }
        PersistenceStats stats;
        (void)store.checkpoint(true, stats, error);
    }
    raw(paths.db, "DROP TABLE session_producers; DROP TABLE session_applications; DROP TABLE session_metadata;"
                  "DROP TABLE session_summaries; UPDATE schema_metadata SET value='3' WHERE key='schema_version';");
    return paths;
}

int backups(const DataPaths& paths) {
    int n = 0;
    for (const auto& e : std::filesystem::directory_iterator(paths.root)) {
        n += e.path().filename().string().find(".bak") != std::string::npos;
    }
    return n;
}

void migration(const Scratch& scratch) {
    std::cout << "migração 3 -> 4\n";
    auto paths = make_v3(scratch, "v3");
    const auto checksum = [&] {
        return scalar(paths.db, "SELECT COALESCE(SUM(id*31+seq*7+entry),0) FROM frame_calls")
            + scalar(paths.db, "SELECT COUNT(*) FROM sessions") * 1000003;
    };
    const auto before = checksum();
    const auto schema_sql = [&] {
        return scalar(paths.db, "SELECT COUNT(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'");
    };
    const auto objects = schema_sql();
    std::string error;
    {
        SessionStore store;
        expect(!store.open(paths, true, error), "sem pedido explícito, a abertura exclusiva é recusada");
        expect(error.find("--migrate-sessions") != std::string::npos, "mensagem indica o procedimento");
    }
    expect(scalar(paths.db, "SELECT value FROM schema_metadata WHERE key='schema_version'") == 3
               && schema_sql() == objects && backups(paths) == 0,
           "banco inalterado e sem backup");
    {
        SessionStore store;
        expect(store.open(paths, false, error), "leitura do banco schema 3");
        expect(!store.library_ready() && store.stored_schema() == 3, "biblioteca indisponível sem as tabelas");
        const auto all = store.library();
        expect(all.size() == 2 && all[0].applications.empty() && all[1].producers.empty(),
               "sessões antigas legíveis, sem identidade inventada");
        expect(!store.associate("a", {{"steam:1", "x", "primary", "manual", 0}}, true, kAssocManual, error),
               "escrita recusada sem schema 4");
    }
    {
        SessionStore store;
        expect(store.open(paths, true, error, true), "migração autorizada");
        expect(store.library_ready() && store.stored_schema() == 4, "schema 4 após migrar");
        const auto bak = store.migration_backup();
        expect(!bak.empty() && backups(paths) == 1, "backup criado antes de migrar");
        struct stat st {};
        expect(::stat(bak.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600, "backup com permissões restritas");
        expect(scalar(bak, "SELECT value FROM schema_metadata WHERE key='schema_version'") == 3
                   && scalar(bak, "SELECT COUNT(*) FROM frame_calls") == 200
                   && scalar(bak, "SELECT COUNT(*) FROM sqlite_master WHERE name='session_metadata'") == 0,
               "backup é o banco schema 3 íntegro");
        expect(scalar(bak, "PRAGMA integrity_check") == 0 || backups(paths) == 1, "backup em ficheiro único");
        const auto all = store.library();
        expect(all.size() == 2, "sessões preservadas");
        bool empty = true;
        for (const auto& e : all) {
            empty = empty && e.applications.empty() && e.producers.empty() && e.metadata.empty();
        }
        expect(empty, "sem preenchimento especulativo");
    }
    expect(checksum() == before, "registos existentes idênticos após migrar");
    expect(scalar(paths.db, "PRAGMA foreign_key_check") == -1, "chaves estrangeiras válidas após migrar");
    {
        SessionStore store;
        const bool reopened = store.open(paths, true, error);
        if (!reopened) std::cerr << "reabrir: " << error << "\n";
        expect(reopened && backups(paths) == 1, "reabrir não migra nem cria novo backup");
    }

    // Estrutura parcial incompatível: a migração falha e nada fica pela metade.
    paths = make_v3(scratch, "partial");
    raw(paths.db, "CREATE TABLE session_metadata(session_id TEXT, chave TEXT)");
    {
        SessionStore store;
        expect(!store.open(paths, true, error, true), "estrutura incompatível interrompe a migração");
    }
    expect(scalar(paths.db, "SELECT value FROM schema_metadata WHERE key='schema_version'") == 3
               && scalar(paths.db, "SELECT COUNT(*) FROM sqlite_master WHERE name IN "
                                   "('session_producers','session_applications','session_summaries')") == 0,
           "rollback integral: nenhuma tabela nova ficou");
    expect(scalar(paths.db, "SELECT COUNT(*) FROM frame_calls") == 200, "dados intactos após a falha");

    // Schema 4 declarado mas incompleto: não é mascarado.
    paths = make_v3(scratch, "lying");
    raw(paths.db, "UPDATE schema_metadata SET value='4' WHERE key='schema_version'");
    {
        SessionStore store;
        expect(!store.open(paths, true, error, true), "schema 4 sem as tabelas é recusado");
    }
    expect(scalar(paths.db, "SELECT COUNT(*) FROM sqlite_master WHERE name LIKE 'session_prod%'") == 0,
           "nenhuma estrutura criada em silêncio");

    // Banco mais recente do que o binário.
    paths = make_v3(scratch, "newer");
    raw(paths.db, "UPDATE schema_metadata SET value='5' WHERE key='schema_version'");
    {
        SessionStore store;
        expect(!store.open(paths, true, error, true), "schema mais recente não é aberto para escrita");
    }
    expect(scalar(paths.db, "SELECT value FROM schema_metadata WHERE key='schema_version'") == 5,
           "schema mais recente permanece intocado");
}

// Biblioteca sintética para verificação visual. Nunca usa o banco real:
// grava em <dir>/perflens/live, para correr com XDG_DATA_HOME=<dir>.
int fixture(const std::string& dir, int bulk) {
    const DataPaths paths{dir + "/perflens/live", dir + "/perflens/live/sessions.sqlite",
                          dir + "/perflens/live/sessions.lock"};
    std::filesystem::create_directories(paths.root);
    SessionStore store;
    std::string error;
    if (!store.open(paths, true, error)) {
        std::cerr << error << "\n";
        return 1;
    }
    const std::int64_t now = std::time(nullptr);
    int serial = 0;
    const auto session = [&](const std::string& id, std::int64_t hours_ago, std::int64_t seconds,
                             const std::string& state = "completed") {
        SessionSummary row;
        row.id = id;
        row.name = "Sessão";
        row.description = "Dados sintéticos";
        row.origin = "live";
        row.state = "recording";
        row.started_unix = now - hours_ago * 3600 - (++serial) * 61;
        row.perflens_version = "0.7.5-sintético";
        row.hardware_summary = "CPU sintética · GPU sintética";
        const std::string env = R"J({"distribution":"Fedora Linux 45 (sintético)","kernel":"7.3.10-sintético",)J"
                                R"J("perflens":"0.7.5-sintético","capture.protocol":"1","governor":"schedutil",)J"
                                R"J("epp":"balance_performance","tuned_profile":"throughput-performance",)J"
                                R"J("gamemode":"detectável","device.cpu.0":"Sintética CPU 16 núcleos ",)J"
                                R"J("device.gpu.card1":"Sintética GPU 16 GB amdgpu"})J";
        if (!store.insert_session(row, env, error)) return false;
        PersistSnapshot snap;
        for (int i = 0; i < 40; ++i) {
            const auto t = static_cast<std::int64_t>(i) * seconds * 25'000'000;
            const double w = (i % 7) / 7.0;
            snap.samples.push_back({"cpu.utilization", "", "%", 38 + 20 * w, t, "available", "fresh", ""});
            snap.samples.push_back({"gpu.utilization", "", "%", 91 + 8 * w, t, "available", "fresh", ""});
            snap.samples.push_back({"cpu.temperature.package", "", "°C", 61 + 9 * w, t, "available", "fresh", ""});
            snap.samples.push_back({"gpu.temperature", "", "°C", 58 + 12 * w, t, "available", "fresh", ""});
            snap.samples.push_back({"gpu.power", "", "W", 240 + 60 * w, t, "available", "fresh", ""});
            snap.samples.push_back({"memory.used_ratio", "", "%", 41 + 3 * w, t, "available", "fresh", ""});
            snap.samples.push_back({"vram.used_ratio", "", "%", 62 + 5 * w, t, "available", "fresh", ""});
        }
        PersistenceStats stats;
        return store.write_snapshot(id, snap, 1'000'000'000, stats, error)
            && store.update_state(id, state_from_string(state), row.started_unix + seconds + 40,
                                  seconds * 1'000'000'000, state == "interrupted" ? "escritor encerrado" : "", error);
    };
    const std::string control = "steam:3669870", onimusha = "steam:2638890";
    bool ok = true;
    ok = ok && session("syn-control-1", 2, 60) && add_frames(store, "syn-control-1", 101, 1, 6000, 10'000'000, control);
    ok = ok && session("syn-control-2", 26, 90) && add_frames(store, "syn-control-2", 102, 1, 6000, 14'000'000, control);
    ok = ok && session("syn-control-3", 50, 45) && add_frames(store, "syn-control-3", 103, 1, 5000, 9'000'000, control);
    ok = ok && session("syn-control-cut", 74, 20, "interrupted")
        && add_frames(store, "syn-control-cut", 104, 1, 1500, 12'000'000, control);
    ok = ok && session("syn-control-streams", 98, 60)
        && add_frames(store, "syn-control-streams", 105, 1, 4000, 10'000'000, control)
        && add_frames(store, "syn-control-streams", 105, 2, 2000, 20'000'000, control);
    ok = ok && session("syn-oni-1", 5, 120) && add_frames(store, "syn-oni-1", 201, 1, 8000, 8'000'000, onimusha);
    ok = ok && session("syn-oni-2", 200, 75) && add_frames(store, "syn-oni-2", 202, 1, 4000, 16'000'000, onimusha);
    ok = ok && session("syn-multi", 30, 60) && add_frames(store, "syn-multi", 301, 1, 3000, 10'000'000, control)
        && add_frames(store, "syn-multi", 302, 1, 3000, 12'000'000, onimusha);
    ok = ok && session("syn-gone", 400, 50) && add_frames(store, "syn-gone", 401, 1, 3000, 11'000'000)
        && store.associate("syn-gone", {{"steam:424242", "Jogo desinstalado (sintético)", "primary", "manual", 0}},
                           true, kAssocManual, error);
    ok = ok && session("syn-unknown", 8, 40) && add_frames(store, "syn-unknown", 501, 1, 2500, 13'000'000);
    ok = ok && session("syn-system-1", 12, 300) && session("syn-system-2", 300, 900);
    ok = ok && store.set_metadata("syn-control-1",
                                  {{"notes", "Corredor do Setor de Manutenção. Dados sintéticos."},
                                   {"tags", "rt, fsr, sintético"},
                                   {"declared.preset", "Alto"},
                                   {"declared.upscaler", "FSR"},
                                   {"declared.quality", "Qualidade"},
                                   {"declared.output_res", "3840x2160"},
                                   {"declared.rt", "Ligado"}},
                                  error);
    for (int i = 0; ok && i < bulk; ++i) {
        const auto id = "syn-bulk-" + std::to_string(i);
        ok = session(id, 24 * (3 + i / 4), 30 + i % 50)
            && add_frames(store, id, 1000 + static_cast<std::uint32_t>(i), 1, 150, 9'000'000 + (i % 9) * 1'000'000ull,
                          i % 3 ? onimusha : control);
    }
    PersistenceStats stats;
    ok = ok && store.checkpoint(true, stats, error);
    if (!ok) std::cerr << "fixture: " << error << "\n";
    std::cout << "biblioteca sintética em " << paths.db << "\n";
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 3 && std::string(argv[1]) == "--fixture") {
        return fixture(argv[2], argc >= 4 ? std::atoi(argv[3]) : 0);
    }
    Scratch scratch;
    if (scratch.path.empty()) {
        std::cerr << "mkdtemp falhou\n";
        return 2;
    }
    ::unsetenv("PERFLENS_MIGRATE_SESSIONS");
    fresh_and_associations(scratch);
    migration(scratch);
    if (fails) {
        std::cerr << fails << " falhas\n";
        return 1;
    }
    std::cout << "session-library: ok\n";
    return 0;
}
