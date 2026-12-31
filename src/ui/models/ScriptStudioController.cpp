#include "ScriptStudioController.hpp"

#include "SessionController.hpp"
#include "TelemetryController.hpp"

#include <QClipboard>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QLocale>
#include <QMetaObject>
#include <QUrl>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <limits>
#include <memory>
#include <tuple>
#include <unistd.h>

namespace {

namespace core = perflens::core;
namespace temporal = perflens::temporal;
namespace scripting = perflens::scripting;
namespace sessions = perflens::sessions;

QVariant proc_rss(pid_t pid) {
    if (pid <= 0) {
        return {};
    }
    std::ifstream in("/proc/" + std::to_string(pid) + "/statm");
    std::uint64_t pages = 0;
    const auto page_size = sysconf(_SC_PAGESIZE);
    if (page_size > 0 && (in >> pages >> pages)) {
        return static_cast<double>(pages) * static_cast<double>(page_size);
    }
    return {};
}

std::int64_t mono_ns(std::chrono::steady_clock::time_point time) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count();
}

std::optional<double> measure(double value) {
    if (std::isfinite(value) && value >= 0) return value;
    return std::nullopt;
}

scripting::PackedStat pack_stat(const temporal::SeriesStats& s) {
    return {s.metric_id, static_cast<int>(s.n), s.sufficient, s.mean, s.median, s.ewma,
            s.min, s.max, s.p95_valid, s.p95};
}

void pack_live(scripting::IpcRequest& req, const core::TelemetrySnapshot& snapshot,
               const temporal::EvidencePack& evidence) {
    req.as_of_ns = mono_ns(snapshot.monotonic_ts);
    std::vector<std::string> ids;
    for (const auto& [id, sample] : snapshot.samples) {
        if (id.size() <= 128) ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    if (ids.size() > scripting::kMaxEvidenceMetrics) {
        std::stable_partition(ids.begin(), ids.end(), [](const auto& id) {
            return !id.starts_with("cpu.logical.") && !id.starts_with("cpu.core.");
        });
        std::stable_partition(ids.begin(), ids.end(), [&](const auto& id) {
            return std::ranges::find(evidence.metrics, id) != evidence.metrics.end();
        });
    }
    for (const auto& id : ids) {
        if (req.metrics.size() >= scripting::kMaxEvidenceMetrics) break;
        const auto& sample = snapshot.samples.at(id);
        scripting::PackedMetric m;
        m.id = id;
        m.entity = sample.entity;
        m.source = sample.source;
        m.timestamp_ns = mono_ns(sample.monotonic_ts);
        m.unit = sample.unit;
        m.status = core::to_string(sample.status);
        m.freshness = core::to_string(sample.freshness);
        m.reason = sample.unavailable_reason;
        m.available = sample.ingestible() && m.timestamp_ns <= req.as_of_ns;
        if (m.available) m.value = sample.value;
        req.metrics.push_back(std::move(m));
    }
    for (const auto& stat : evidence.stats) {
        if (req.stats.size() >= scripting::kMaxEvidenceMetrics) break;
        req.stats.push_back(pack_stat(stat));
    }
    for (const auto& e : evidence.events) {
        if (req.events.size() >= 24) break;
        if (e.insufficient || e.start_ns > req.as_of_ns || e.end_ns > req.as_of_ns || !std::isfinite(e.observed)) continue;
        req.events.push_back({temporal::to_string(e.type), e.metric, e.active, e.observed});
    }
    for (const auto& c : evidence.correlations) {
        if (req.correlations.size() >= scripting::kMaxCorrelations) break;
        req.correlations.push_back({c.metric_a, c.metric_b, c.pearson, c.spearman, c.lag_steps,
                                    static_cast<int>(c.pairs), evidence.window_seconds, c.valid,
                                    c.reason, c.limitation});
    }
    for (const auto& d : snapshot.storage) {
        if (req.storage.size() >= 8) break;
        if (d.kind != "disk" || d.status != core::MetricStatus::Available) continue;
        scripting::PackedStorage disk;
        disk.id = d.id;
        disk.queue_depth = measure(d.queue_depth);
        disk.busy_percent = measure(d.busy_ratio);
        disk.busy_percent_raw = measure(d.busy_ratio_raw);
        disk.read_latency_ms = measure(d.read_latency_ms);
        // No primeiro tick, IOPS ainda é inicializado em zero pelo coletor, sem delta.
        if (disk.queue_depth || disk.busy_percent_raw || disk.busy_percent) {
            disk.read_iops = measure(d.read_iops);
            disk.write_iops = measure(d.write_iops);
        }
        req.storage.push_back(std::move(disk));
    }
    // Topo independente de pesquisa, ordenação e seleção no modelo da interface.
    for (const auto& p : snapshot.processes) {
        if (p.reused || p.status != core::MetricStatus::Available) continue;
        scripting::PackedProcess row{p.pid, p.name, p.cpu_available ? measure(p.cpu_percent) : std::nullopt,
                                     measure(p.memory_bytes)};
        const auto pos = std::lower_bound(req.processes.begin(), req.processes.end(), row,
            [](const auto& a, const auto& b) { return a.cpu != b.cpu ? a.cpu > b.cpu : a.pid < b.pid; });
        if (pos == req.processes.end() && req.processes.size() == 8) continue;
        req.processes.insert(pos, std::move(row));
        if (req.processes.size() > 8) req.processes.pop_back();
    }
}

// Uma conexão de leitura por execução: a tarefa não retém Recorder, SessionStore ou QObjects da UI.
QString pack_history(scripting::IpcRequest& req, const std::string& path, std::int64_t start,
                     std::int64_t end, std::stop_token stop) {
    const auto failed = ScriptStudioController::tr("Falha ao ler a sessão. Tente novamente.");
    std::string error;
    sessions::SqliteDb db;
    if (path.empty() || !db.open(path, SQLITE_OPEN_READONLY, error)) return failed;
    sqlite3_busy_timeout(db.get(), 100);
    sqlite3_progress_handler(db.get(), 1000, [](void* data) -> int {
        return static_cast<std::stop_token*>(data)->stop_requested();
    }, &stop);
    sessions::SqliteTxn txn(db.get(), error, false);
    if (!txn.ok()) return failed;
    sessions::SqliteStmt meta, ids, rows;
    if (!meta.prepare(db.get(), "SELECT origin FROM sessions WHERE id=?", error)) return failed;
    meta.bind_text(1, req.session);
    const int found = meta.step();
    if (found == SQLITE_DONE) return ScriptStudioController::tr("Sessão não encontrada.");
    if (found != SQLITE_ROW) return failed;
    if (meta.column_text(0) != req.origin)
        return ScriptStudioController::tr("A origem da sessão difere da coleta atual.");
    meta.finalize();
    if (!ids.prepare(db.get(), "SELECT id,metric_id,unit FROM session_metrics WHERE session_id=? "
                               "ORDER BY metric_id", error)
        || !rows.prepare(db.get(), "SELECT rel_ns,value,status,freshness,reason FROM metric_samples "
                                   "WHERE session_id=? AND metric_row=? AND rel_ns BETWEEN ? AND ? "
                                   "ORDER BY rel_ns", error)) return failed;
    ids.bind_text(1, req.session);
    std::vector<temporal::SamplePoint> points;
    int rc;
    while ((rc = ids.step()) == SQLITE_ROW) {
        if (stop.stop_requested()) return {};
        scripting::PackedMetric metric;
        metric.id = ids.column_text(1);
        metric.unit = ids.column_text(2);
        metric.source = req.source;
        rows.reset();
        rows.bind_text(1, req.session);
        rows.bind_int64(2, ids.column_int64(0));
        rows.bind_int64(3, start);
        rows.bind_int64(4, end);
        points.clear();
        bool sampled = false;
        bool gap = false;
        int step;
        while ((step = rows.step()) == SQLITE_ROW) {
            if (stop.stop_requested()) return {};
            sampled = true;
            metric.timestamp_ns = rows.column_int64(0);
            metric.status = rows.column_text(2);
            metric.freshness = rows.column_text(3);
            metric.reason = rows.column_text(4);
            const int type = sqlite3_column_type(rows.get(), 1);
            metric.available = metric.status == "available" && metric.freshness == "fresh"
                && (type == SQLITE_FLOAT || type == SQLITE_INTEGER) && std::isfinite(rows.column_double(1));
            if (metric.available) {
                metric.value = rows.column_double(1);
                points.push_back({metric.timestamp_ns, metric.value, gap});
                gap = false;
                if (points.size() > 100'000)
                    return ScriptStudioController::tr("Amostras demais. Selecione um intervalo menor.");
            } else if (metric.freshness != "reused") {
                gap = true;
            }
        }
        if (step != SQLITE_DONE) return failed;
        if (!sampled) continue;
        if (req.metrics.size() >= scripting::kMaxEvidenceMetrics || metric.id.size() > 128)
            return ScriptStudioController::tr("A sessão excede o limite de métricas do Lua Studio.");
        // A última linha pode ser indisponível. Não substituí-la por uma leitura anterior.
        req.as_of_ns = std::max(req.as_of_ns, metric.timestamp_ns);
        req.stats.push_back(pack_stat(temporal::compute_stats(metric.id, points)));
        req.metrics.push_back(std::move(metric));
    }
    if (rc != SQLITE_DONE) return failed;
    if (req.metrics.empty()) return ScriptStudioController::tr("Sem amostras no intervalo selecionado.");
    sessions::SqliteStmt events;
    if (!events.prepare(db.get(), "SELECT type,metric,active,observed FROM session_events WHERE session_id=? "
                                  "AND start_ns>=? AND end_ns<=? AND end_ns>=start_ns AND observed IS NOT NULL "
                                  "AND instr(coalesce(evidence,''),'insufficient=true')=0 "
                                  "ORDER BY end_ns DESC LIMIT 24", error)) return failed;
    events.bind_text(1, req.session);
    events.bind_int64(2, start);
    events.bind_int64(3, req.as_of_ns);
    while ((rc = events.step()) == SQLITE_ROW) {
        if (!std::isfinite(events.column_double(3))) continue;
        req.events.push_back({events.column_text(0), events.column_text(1),
                              events.column_int64(2) != 0, events.column_double(3)});
    }
    if (rc != SQLITE_DONE || !txn.commit()) return failed;
    return {};
}

} // namespace

struct ScriptStudioController::Job {
    scripting::IpcRequest req;
    scripting::IpcResponse res;
    QString operation;
    QString error;
    QString binary;
    std::string database;
    std::int64_t start{};
    std::int64_t end{};
    std::shared_ptr<const core::TelemetrySnapshot> snapshot;
    std::shared_ptr<const temporal::EvidencePack> evidence;
    std::optional<sessions::Recorder::RecordingPoint> recording;
    QVariantMap runtime;
};

struct ScriptStudioController::Worker final : QObject {
    scripting::WorkerHost host;

    void perform(Job& job, std::stop_token stop) {
        auto& req = job.req;
        if (host.binary() != job.binary.toStdString()) host.set_binary(job.binary.toStdString());
        if (job.operation == QLatin1String("probe")) {
            host.probe(stop);
        } else {
            if (req.op == "eval" && !stop.stop_requested()) {
                if (job.snapshot) {
                    pack_live(req, *job.snapshot, *job.evidence);
                } else {
                    job.error = pack_history(req, job.database, job.start, job.end, stop);
                }
            }
            if (!stop.stop_requested() && job.error.isEmpty())
                job.res = host.call(req, scripting::WorkerHost::kEvalTimeoutMs, stop);
        }
        // O host já descarta canais interrompidos. Cancelar só a consulta não invalida o isolamento.
        auto& m = job.runtime;
        const auto& cost = host.cost();
        m.insert(QStringLiteral("isolationOk"), host.isolation_ok());
        m.insert(QStringLiteral("isolation"), QString::fromStdString(host.isolation_detail()));
        m.insert(QStringLiteral("spawnMs"), cost.spawn_ms);
        if (cost.ipc_ms > 0) m.insert(QStringLiteral("ipcMs"), cost.ipc_ms);
        if (cost.evals) m.insert(QStringLiteral("evalMs"), cost.last_eval_ms);
        m.insert(QStringLiteral("timeouts"), QVariant::fromValue(qulonglong(cost.timeouts)));
        m.insert(QStringLiteral("failures"), QVariant::fromValue(qulonglong(cost.failures)));
        m.insert(QStringLiteral("evals"), QVariant::fromValue(qulonglong(cost.evals)));
        m.insert(QStringLiteral("workerPid"), QVariant::fromValue(qlonglong(host.worker_pid())));
        m.insert(QStringLiteral("workerRss"), proc_rss(host.worker_pid()));
        m.insert(QStringLiteral("mainRss"), proc_rss(::getpid()));
    }
};

ScriptStudioController::ScriptStudioController(QObject* parent)
    : QObject(parent), worker_(new Worker) {
    worker_->moveToThread(&worker_thread_);
    connect(&worker_thread_, &QThread::finished, worker_, &QObject::deleteLater);
    worker_thread_.start();
    periodic_.setInterval(5000);
    QObject::connect(&periodic_, &QTimer::timeout, this, [this] { tickPeriodic(); });
    periodic_.start();
    rebuildLibrary();
    updateRuntime();
}

ScriptStudioController::~ScriptStudioController() {
    periodic_.stop();
    cancellation_.request_stop();
    worker_thread_.quit();
    worker_thread_.wait();
}

void ScriptStudioController::setTelemetry(TelemetryController* telemetry) {
    if (telemetry_ == telemetry) return;
    if (eval_busy_) cancel();
    telemetry_ = telemetry;
    setDataSource(telemetry && telemetry->demonstration() ? QStringLiteral("demo") : QStringLiteral("live"));
    invalidateResults();
}

void ScriptStudioController::setSessions(SessionController* sessions) {
    if (sessions_ == sessions) return;
    if (eval_busy_) cancel();
    sessions_ = sessions;
    invalidateResults();
}

void ScriptStudioController::setWorkerBinary(const QString& path) {
    if (worker_path_ == path) return;
    worker_path_ = path;
    if (eval_busy_) {
        cancel();
        return;
    }
    probeWorker();
}

void ScriptStudioController::setOpen(bool on) {
    if (open_ == on) {
        return;
    }
    open_ = on;
    if (on) {
        refresh();
        if (!isolationOk()) probeWorker();
        if (current_id_.isEmpty() && !library_.isEmpty()) {
            select(library_.first().toMap().value(QStringLiteral("id")).toString(), true);
        }
    } else if (manual_busy_) cancel();
    emit openChanged();
}

void ScriptStudioController::setSource(const QString& text) {
    if (read_only_ || source_ == text) {
        return;
    }
    source_ = text;
    dirty_ = true;
    invalidateResults();
    emit currentChanged();
}

bool ScriptStudioController::historical() const {
    return data_source_ == QLatin1String("session") || data_source_ == QLatin1String("window");
}

void ScriptStudioController::invalidateResults() {
    if (manual_busy_) cancel();
    derived_.clear();
    custom_diags_.clear();
    emit resultsChanged();
}

void ScriptStudioController::setDataSource(const QString& src) {
    if (src != QLatin1String("live") && src != QLatin1String("demo") && src != QLatin1String("session")
        && src != QLatin1String("window")) {
        return;
    }
    if (src == data_source_) return;
    if (telemetry_ && (src == QLatin1String("live") || src == QLatin1String("demo"))
        && telemetry_->demonstration() != (src == QLatin1String("demo"))) {
        log(QStringLiteral("warn"), tr("Fonte indisponível nesta coleta."));
        return;
    }
    data_source_ = src;
    invalidateResults();
    rebuildLibrary();
    emit dataSourceChanged();
}

void ScriptStudioController::setSessionId(const QString& id) {
    if (id == session_id_) return;
    session_id_ = id;
    if (historical()) invalidateResults();
    emit dataSourceChanged();
}

void ScriptStudioController::setWindowStartNs(qint64 ns) {
    if (ns == window_start_) return;
    window_start_ = ns;
    if (data_source_ == QLatin1String("window")) invalidateResults();
    emit dataSourceChanged();
}

void ScriptStudioController::setWindowEndNs(qint64 ns) {
    if (ns == window_end_) return;
    window_end_ = ns;
    if (data_source_ == QLatin1String("window")) invalidateResults();
    emit dataSourceChanged();
}

void ScriptStudioController::setIntegrateDiagnostics(bool on) {
    integrate_diags_ = on;
    emit resultsChanged();
}

void ScriptStudioController::setPersistDerived(bool on) {
    persist_derived_ = on;
    emit resultsChanged();
}

void ScriptStudioController::setEditorFollowTheme(bool on) {
    editor_follow_theme_ = on;
    emit openChanged();
}

QVariantList ScriptStudioController::apiDocs() const {
    QVariantList list;
    for (const auto& s : perflens::scripting::public_api_v1()) {
        QVariantMap m;
        m.insert(QStringLiteral("name"), QString::fromStdString(s.name));
        m.insert(QStringLiteral("signature"), QString::fromStdString(s.signature));
        m.insert(QStringLiteral("returns"), QString::fromStdString(s.returns));
        m.insert(QStringLiteral("notes"), QString::fromStdString(s.notes));
        list.push_back(m);
    }
    return list;
}

void ScriptStudioController::rebuildLibrary() {
    library_.clear();
    completions_.clear();
    for (const auto& rec : store_.list()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), QString::fromStdString(rec.id));
        m.insert(QStringLiteral("name"), QString::fromStdString(rec.name));
        const char* kind = "custom";
        if (rec.kind == perflens::scripting::ScriptKind::Internal) {
            kind = "internal";
        } else if (rec.kind == perflens::scripting::ScriptKind::Template) {
            kind = "template";
        }
        m.insert(QStringLiteral("kind"), QString::fromUtf8(kind));
        m.insert(QStringLiteral("enabled"), rec.enabled);
        m.insert(QStringLiteral("readOnly"), rec.read_only);
        m.insert(QStringLiteral("breaker"), failures_.value(QString::fromStdString(rec.id)) >= 3);
        library_.push_back(m);
    }
    for (const auto& s : perflens::scripting::public_api_v1()) {
        QVariantMap c;
        c.insert(QStringLiteral("label"), QString::fromStdString(s.signature));
        c.insert(QStringLiteral("insert"), QString::fromStdString(s.signature));
        c.insert(QStringLiteral("detail"), QString::fromStdString(s.notes));
        completions_.push_back(c);
    }
    if (telemetry_ && !historical()) {
        const auto snapshot = telemetry_->liveContext().first;
        QStringList ids;
        if (snapshot) {
            for (const auto& [id, sample] : snapshot->samples) ids.append(QString::fromStdString(id));
        }
        ids.sort();
        for (const auto& id : ids) {
            QVariantMap c;
            c.insert(QStringLiteral("label"), id);
            c.insert(QStringLiteral("insert"), QStringLiteral("ctx:metric(\"%1\")").arg(id));
            c.insert(QStringLiteral("detail"), tr("métrica"));
            completions_.push_back(c);
        }
    }
    for (const auto& h : perflens::scripting::documented_metrics()) {
        QVariantMap c;
        c.insert(QStringLiteral("label"), QString::fromStdString(h.id));
        c.insert(QStringLiteral("insert"),
                 QStringLiteral("ctx:metric(\"%1\")").arg(QString::fromStdString(h.id)));
        c.insert(QStringLiteral("detail"), QString::fromStdString(h.notes));
        completions_.push_back(c);
    }
    emit libraryChanged();
}

void ScriptStudioController::refresh() {
    rebuildLibrary();
    updateRuntime();
}

bool ScriptStudioController::select(const QString& id, bool discard) {
    if (id.isEmpty()) {
        return false;
    }
    if (dirty_ && !discard && id != current_id_) {
        pending_select_ = id;
        emit currentChanged();
        return false;
    }
    const auto rec = store_.get(id.toStdString());
    current_id_ = id;
    source_ = QString::fromStdString(rec.source);
    read_only_ = rec.read_only;
    dirty_ = false;
    pending_select_.clear();
    invalidateResults();
    emit libraryChanged();
    emit currentChanged();
    return true;
}

bool ScriptStudioController::save() {
    std::string err;
    if (!store_.save(current_id_.toStdString(), source_.toStdString(), err)) {
        log(QStringLiteral("error"), QString::fromStdString(err));
        return false;
    }
    dirty_ = false;
    rebuildLibrary();
    emit currentChanged();
    log(QStringLiteral("ok"), tr("salvo"));
    return true;
}

bool ScriptStudioController::createScript(const QString& id) {
    std::string err;
    if (!store_.create(id.toStdString(), id.toStdString(), "", err)) {
        log(QStringLiteral("error"), QString::fromStdString(err));
        return false;
    }
    rebuildLibrary();
    select(id);
    return true;
}

bool ScriptStudioController::duplicateScript(const QString& nextId) {
    std::string err;
    if (!store_.duplicate(current_id_.toStdString(), nextId.toStdString(), err)) {
        log(QStringLiteral("error"), QString::fromStdString(err));
        return false;
    }
    rebuildLibrary();
    select(nextId);
    log(QStringLiteral("ok"), tr("duplicado"));
    return true;
}

bool ScriptStudioController::renameScript(const QString& nextId) {
    std::string err;
    if (!store_.rename(current_id_.toStdString(), nextId.toStdString(), err)) {
        log(QStringLiteral("error"), QString::fromStdString(err));
        return false;
    }
    rebuildLibrary();
    select(nextId);
    return true;
}

bool ScriptStudioController::deleteScript(bool confirmed) {
    std::string err;
    if (!store_.remove(current_id_.toStdString(), confirmed, err)) {
        log(QStringLiteral("error"), QString::fromStdString(err));
        return false;
    }
    current_id_.clear();
    source_.clear();
    invalidateResults();
    rebuildLibrary();
    emit currentChanged();
    return true;
}

bool ScriptStudioController::importScript(const QString& path) {
    std::string err;
    if (!store_.import_file(path.toStdString(), err)) {
        log(QStringLiteral("error"), QString::fromStdString(err));
        return false;
    }
    rebuildLibrary();
    log(QStringLiteral("ok"), tr("importado"));
    return true;
}

bool ScriptStudioController::exportScript(const QString& path) {
    std::string err;
    if (!store_.export_file(current_id_.toStdString(), path.toStdString(), err)) {
        log(QStringLiteral("error"), QString::fromStdString(err));
        return false;
    }
    return true;
}

void ScriptStudioController::authorizeImport(bool on) {
    store_.authorize_import(on);
    rebuildLibrary();
}

bool ScriptStudioController::setEnabled(bool on) {
    std::string err;
    if (!store_.set_enabled(current_id_.toStdString(), on, err)) {
        log(QStringLiteral("error"), QString::fromStdString(err));
        return false;
    }
    if (on) failures_.remove(current_id_);
    rebuildLibrary();
    return true;
}

void ScriptStudioController::log(const QString& kind, const QString& text) {
    QVariantMap row;
    row.insert(QStringLiteral("kind"), kind);
    row.insert(QStringLiteral("text"), text.left(800));
    console_.push_back(row);
    while (console_.size() > 80) {
        console_.removeFirst();
    }
    emit consoleChanged();
}

void ScriptStudioController::clearConsole() {
    console_.clear();
    emit consoleChanged();
}

void ScriptStudioController::copyConsole() {
    if (auto* clip = QGuiApplication::clipboard()) {
        clip->setText(consoleText());
    }
}

QString ScriptStudioController::consoleText() const {
    QString out;
    for (const auto& row : console_) {
        const auto m = row.toMap();
        out += m.value(QStringLiteral("kind")).toString();
        out += QLatin1Char(' ');
        out += m.value(QStringLiteral("text")).toString();
        out += QLatin1Char('\n');
    }
    return out;
}

void ScriptStudioController::dispatch(const QString& op, const QString& script, const QString& code) {
    if (eval_busy_) {
        log(QStringLiteral("warn"), tr("Execução em andamento."));
        return;
    }
    const bool probe = op == QLatin1String("probe");
    const bool periodic = op == QLatin1String("periodic");
    if (!probe && script.isEmpty()) {
        log(QStringLiteral("warn"), tr("Selecione um script."));
        return;
    }
    Job job;
    job.operation = op;
    job.binary = worker_path_;
    auto& req = job.req;
    req.id = "r" + std::to_string(++sequence_);
    req.script_id = script.toStdString();
    req.code = code.toStdString();
    req.op = periodic ? "eval" : op.toStdString();
    if (req.op == "eval" && !periodic && historical()) {
        if (!sessions_ || session_id_.isEmpty()) {
            log(QStringLiteral("warn"), tr("Selecione uma sessão."));
            return;
        }
        req.source = data_source_.toStdString();
        req.origin = sessions_->demonstration() ? "demo" : "live";
        req.session = session_id_.toStdString();
        job.database = sessions_->recorder()->store().db_path();
        job.start = req.source == "window" ? window_start_ : 0;
        job.end = req.source == "window" ? window_end_ : std::numeric_limits<std::int64_t>::max();
        if (job.start < 0 || job.end <= job.start) {
            log(QStringLiteral("warn"), tr("O fim do intervalo deve ser posterior ao início."));
            return;
        }
    } else if (req.op == "eval") {
        if (telemetry_) std::tie(job.snapshot, job.evidence) = telemetry_->liveContext();
        if (!job.snapshot || !job.evidence || job.evidence->window_seconds != 60
            || mono_ns(job.snapshot->monotonic_ts) <= 0
            || job.evidence->window_end_ns != mono_ns(job.snapshot->monotonic_ts)) {
            if (!periodic) log(QStringLiteral("warn"), tr("Aguarde a próxima coleta."));
            return;
        }
        const bool demo = job.snapshot->capabilities.demonstration;
        req.source = req.origin = demo ? "demo" : "live";
        if (demo != telemetry_->demonstration() || (!periodic && req.source != data_source_.toStdString())) {
            log(QStringLiteral("warn"), tr("Fonte incompatível com a coleta."));
            return;
        }
        if (sessions_ && sessions_->demonstration() == demo) {
            if (auto point = sessions_->recorder()->recording_point(req.origin, mono_ns(job.snapshot->monotonic_ts))) {
                req.session = point->session;
                if (persist_derived_) job.recording = std::move(point);
            }
        }
    }

    cancellation_ = std::stop_source{};
    eval_busy_ = true;
    manual_busy_ = !probe && !periodic;
    const auto stop = cancellation_.get_token();
    // O receptor da resposta vive até o join no destrutor. Nenhum QObject da UI é consultado pela tarefa.
    QMetaObject::invokeMethod(worker_, [this, worker = worker_, job = std::move(job), stop]() mutable {
        worker->perform(job, stop);
        QMetaObject::invokeMethod(this, [this, job = std::move(job), stop]() mutable {
            const bool changed = job.binary != worker_path_;
            runtime_ = std::move(job.runtime);
            manual_busy_ = false;
            if (!stop.stop_requested() && !changed && job.operation != QLatin1String("probe")) {
                applyResponse(job);
            }
            eval_busy_ = false;
            if (changed) {
                runtime_.clear();
                probeWorker();
            } else {
                updateRuntime();
            }
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
    emit runtimeChanged();
}

void ScriptStudioController::applyResponse(const Job& job) {
    const auto& req = job.req;
    const auto& res = job.res;
    const auto script = QString::fromStdString(req.script_id);
    const auto source = QString::fromStdString(req.source);
    const bool current = req.source == "live" || req.source == "demo";
    const bool periodic = job.operation == QLatin1String("periodic");
    if (periodic) {
        const auto rec = store_.get(req.script_id);
        if (!rec.enabled || rec.source != req.code) return;
    }
    const bool publish = req.op == "eval" && source == data_source_
        && (!periodic || !open_ || (script == current_id_ && !dirty_));
    if (publish) {
        derived_.clear();
        custom_diags_.clear();
    }
    if (!job.error.isEmpty()) {
        log(QStringLiteral("error"), job.error);
        emit resultsChanged();
        return;
    }
    // Falha na reprodução ou validação não deve desativar um script periódico na coleta.
    const int previous = failures_.value(script);
    const int fails = current ? (res.ok && !res.timeout ? 0 : previous + 1) : previous;
    if (current) failures_.insert(script, fails);
    if (res.timeout) {
        log(QStringLiteral("timeout"), tr("%1 · Tempo de execução excedido.").arg(script));
    } else if (!res.ok) {
        log(QStringLiteral("error"),
            QStringLiteral("%1 · %2%3").arg(script, res.line > 0 ? QStringLiteral("L%1 ").arg(res.line) : QString{},
                                            QString::fromStdString(res.error)));
    } else {
        const auto origin = req.origin == "demo" ? tr("Demo") : tr("Live");
        const auto context = req.op == "validate" ? tr("Validação")
            : current ? origin : tr("Reprodução · %1 · %2").arg(origin, QString::fromStdString(req.session));
        log(QStringLiteral("ok"), tr("%1 · %2 · %3 ms").arg(script, context, QLocale().toString(res.ms, 'f', 2)));
        for (const auto& warning : res.warnings) log(QStringLiteral("warn"), QString::fromStdString(warning));
    }
    if (current && fails == 3) {
        log(QStringLiteral("breaker"), tr("%1 · Três falhas consecutivas.").arg(script));
        std::string err;
        (void)store_.set_enabled(req.script_id, false, err);
        rebuildLibrary();
    } else if (previous >= 3 && fails == 0) {
        rebuildLibrary();
    }
    if (!res.ok || res.timeout || req.op != "eval") {
        emit resultsChanged();
        return;
    }
    QVariantMap context{{QStringLiteral("script"), script},
                        {QStringLiteral("source"), source},
                        {QStringLiteral("origin"), QString::fromStdString(req.origin)},
                        {QStringLiteral("session"), QString::fromStdString(req.session)},
                        {QStringLiteral("at"), QVariant::fromValue(qlonglong(req.as_of_ns))},
                        {QStringLiteral("op"), job.operation}};
    if (job.snapshot) {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            job.snapshot->wall_ts.time_since_epoch()).count();
        if (ms > 0) context.insert(QStringLiteral("sampledAtMs"), QVariant::fromValue(qlonglong(ms)));
    }
    QVariantList derived;
    for (const auto& m : res.metrics) {
        if (m.id.rfind("custom.", 0) != 0) {
            log(QStringLiteral("warn"), tr("namespace custom"));
            continue;
        }
        if (!std::isfinite(m.value)) {
            log(QStringLiteral("warn"), tr("valor não finito"));
            continue;
        }
        QVariantMap row = context;
        row.insert(QStringLiteral("id"), QString::fromStdString(m.id));
        row.insert(QStringLiteral("name"), QString::fromStdString(m.name));
        row.insert(QStringLiteral("unit"), QString::fromStdString(m.unit));
        row.insert(QStringLiteral("value"), m.value);
        row.insert(QStringLiteral("entity"), QString::fromStdString(m.entity));
        derived.push_back(row);
        if (derived.size() >= scripting::kMaxMetricsOut) {
            break;
        }
    }
    if (job.recording && current && persist_derived_ && sessions_ && !derived.isEmpty()) {
        const auto hash = QString::fromLatin1(
            QCryptographicHash::hash(QByteArray::fromStdString(req.code), QCryptographicHash::Sha256)
                .toHex());
        sessions_->persistDerived(derived, script, hash, *job.recording);
    }
    if (!publish) return;
    derived_ = std::move(derived);
    for (const auto& d : res.diagnostics) {
        QVariantMap row = context;
        row.insert(QStringLiteral("title"), QString::fromStdString(d.title));
        row.insert(QStringLiteral("observation"), QString::fromStdString(d.observation));
        row.insert(QStringLiteral("hypothesis"), QString::fromStdString(d.hypothesis));
        row.insert(QStringLiteral("limitations"), QString::fromStdString(d.limitations));
        row.insert(QStringLiteral("entity"), QString::fromStdString(d.entity));
        QVariantList ev;
        for (const auto& e : d.evidence) {
            ev.push_back(QString::fromStdString(e));
        }
        row.insert(QStringLiteral("evidence"), ev);
        custom_diags_.push_back(row);
    }
    emit resultsChanged();
}

void ScriptStudioController::validate() {
    dispatch(QStringLiteral("validate"), current_id_, source_);
}

void ScriptStudioController::runManual() {
    dispatch(QStringLiteral("eval"), current_id_, source_);
}

void ScriptStudioController::runHistorical() {
    if (!historical()) {
        log(QStringLiteral("warn"), tr("Selecione uma sessão ou um intervalo."));
        return;
    }
    runManual();
}

void ScriptStudioController::cancel() {
    if (eval_busy_ && cancellation_.request_stop())
        log(QStringLiteral("info"), tr("Cancelamento solicitado."));
}

void ScriptStudioController::tickPeriodic() {
    if (eval_busy_ || worker_path_.isEmpty()) {
        return;
    }
    const auto enabled = store_.enabled_custom();
    if (enabled.empty()) {
        return;
    }
    const auto id = enabled[periodic_index_++ % enabled.size()];
    const auto rec = store_.get(id);
    if (rec.source.empty()) {
        return;
    }
    dispatch(QStringLiteral("periodic"), QString::fromStdString(id), QString::fromStdString(rec.source));
}

void ScriptStudioController::updateRuntime() {
    runtime_.remove(QStringLiteral("mainCpu"));
    runtime_.remove(QStringLiteral("collectMs"));
    if (telemetry_) {
        if (const auto snapshot = telemetry_->liveContext().first) {
            const auto& stats = snapshot->stats;
            if (stats.self_cpu_available) runtime_.insert(QStringLiteral("mainCpu"), stats.self_cpu_percent);
            runtime_.insert(QStringLiteral("collectMs"), stats.total_duration_ms);
        }
    }
    emit runtimeChanged();
}

void ScriptStudioController::probeWorker() {
    if (!eval_busy_) dispatch(QStringLiteral("probe"), {}, {});
}

bool ScriptStudioController::importFromUrl(const QUrl& url) {
    return importScript(url.toLocalFile());
}

bool ScriptStudioController::exportToUrl(const QUrl& url) {
    return exportScript(url.toLocalFile());
}
