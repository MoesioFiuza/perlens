#include "ScriptStudioController.hpp"

#include "SessionController.hpp"
#include "TelemetryController.hpp"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDateTime>
#include <QGuiApplication>
#include <QUrl>
#include <cmath>
#include <fstream>
#include <unistd.h>

namespace {

double proc_rss(pid_t pid) {
    if (pid <= 0) {
        return 0;
    }
    std::ifstream in("/proc/" + std::to_string(pid) + "/statm");
    std::uint64_t pages = 0;
    if (in >> pages >> pages) {
        return static_cast<double>(pages) * static_cast<double>(sysconf(_SC_PAGESIZE));
    }
    return 0;
}

double self_rss() {
    std::ifstream in("/proc/self/statm");
    std::uint64_t pages = 0;
    if (in >> pages >> pages) {
        return static_cast<double>(pages) * static_cast<double>(sysconf(_SC_PAGESIZE));
    }
    return 0;
}

} // namespace

ScriptStudioController::ScriptStudioController(QObject* parent)
    : QObject(parent) {
    periodic_.setInterval(5000);
    QObject::connect(&periodic_, &QTimer::timeout, this, [this] { tickPeriodic(); });
    periodic_.start();
    rebuildLibrary();
    updateRuntime();
}

void ScriptStudioController::setTelemetry(TelemetryController* telemetry) { telemetry_ = telemetry; }

void ScriptStudioController::setSessions(SessionController* sessions) { sessions_ = sessions; }

void ScriptStudioController::setWorkerBinary(const QString& path) {
    host_.set_binary(path.toStdString());
    (void)host_.probe();
    updateRuntime();
}

void ScriptStudioController::setOpen(bool on) {
    if (open_ == on) {
        return;
    }
    open_ = on;
    if (on) {
        refresh();
        (void)host_.probe();
        updateRuntime();
        if (current_id_.isEmpty() && !library_.isEmpty()) {
            select(library_.first().toMap().value(QStringLiteral("id")).toString(), true);
        }
    }
    emit openChanged();
}

void ScriptStudioController::setSource(const QString& text) {
    if (read_only_ || source_ == text) {
        return;
    }
    source_ = text;
    dirty_ = true;
    emit currentChanged();
}

void ScriptStudioController::setDataSource(const QString& src) {
    if (src != QLatin1String("live") && src != QLatin1String("demo") && src != QLatin1String("session")
        && src != QLatin1String("window")) {
        return;
    }
    data_source_ = src;
    emit dataSourceChanged();
}

void ScriptStudioController::setSessionId(const QString& id) {
    session_id_ = id;
    emit dataSourceChanged();
}

void ScriptStudioController::setWindowStartNs(qint64 ns) {
    window_start_ = ns;
    emit dataSourceChanged();
}

void ScriptStudioController::setWindowEndNs(qint64 ns) {
    window_end_ = ns;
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
        m.insert(QStringLiteral("breaker"), breaker_tripped_ && current_id_ == QString::fromStdString(rec.id));
        library_.push_back(m);
    }
    for (const auto& s : perflens::scripting::public_api_v1()) {
        QVariantMap c;
        c.insert(QStringLiteral("label"), QString::fromStdString(s.signature));
        c.insert(QStringLiteral("insert"), QString::fromStdString(s.signature));
        c.insert(QStringLiteral("detail"), QString::fromStdString(s.notes));
        completions_.push_back(c);
    }
    if (telemetry_) {
        const auto metrics = telemetry_->metrics();
        for (auto it = metrics.begin(); it != metrics.end(); ++it) {
            QVariantMap c;
            c.insert(QStringLiteral("label"), it.key());
            c.insert(QStringLiteral("insert"), QStringLiteral("ctx:metric(\"%1\")").arg(it.key()));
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
    breaker_tripped_ = false;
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

perflens::scripting::IpcRequest ScriptStudioController::packRequest(const QString& op) const {
    perflens::scripting::IpcRequest req;
    req.id = "r" + std::to_string(QDateTime::currentMSecsSinceEpoch());
    req.op = op.toStdString();
    req.script_id = current_id_.toStdString();
    req.code = source_.toStdString();
    QString src = data_source_;
    if (telemetry_ && telemetry_->demonstration() && src == QLatin1String("live")) {
        src = QStringLiteral("demo");
    }
    req.source = src.toStdString();

    if (src == QLatin1String("session") || src == QLatin1String("window")) {
        if (!sessions_) {
            return req;
        }
        const auto& store = sessions_->recorder()->store();
        const auto sid = session_id_.toStdString();
        const auto ids = store.metric_ids(sid);
        const auto t0 = window_start_;
        auto t1 = window_end_;
        if (t1 <= t0) {
            t1 = t0 + 30'000'000'000ll;
        }
        req.as_of_ns = t1;
        int n = 0;
        for (const auto& id : ids) {
            if (n >= 128) {
                break;
            }
            const auto vals = store.query_values(sid, id, t0, t1);
            if (vals.empty()) {
                continue;
            }
            perflens::scripting::PackedMetric m;
            m.id = id;
            m.available = true;
            m.value = vals.back();
            m.status = "available";
            m.freshness = "historical";
            m.entity = "session";
            req.metrics.push_back(std::move(m));
            ++n;
        }
        return req;
    }

    if (!telemetry_) {
        return req;
    }
    const auto metrics = telemetry_->metrics();
    int n = 0;
    for (auto it = metrics.begin(); it != metrics.end() && n < 192; ++it, ++n) {
        const auto map = it.value().toMap();
        perflens::scripting::PackedMetric m;
        m.id = it.key().toStdString();
        m.unit = map.value(QStringLiteral("unit")).toString().toStdString();
        m.status = map.value(QStringLiteral("status")).toString().toStdString();
        m.freshness = map.value(QStringLiteral("freshness")).toString().toStdString();
        m.reason = map.value(QStringLiteral("reason")).toString().toStdString();
        m.available = map.value(QStringLiteral("available")).toBool();
        m.value = map.value(QStringLiteral("value")).toDouble();
        req.metrics.push_back(std::move(m));
    }
    for (const auto& row : telemetry_->temporalStats()) {
        const auto map = row.toMap();
        perflens::scripting::PackedStat st;
        st.metric_id = map.value(QStringLiteral("id")).toString().toStdString();
        st.n = map.value(QStringLiteral("n")).toInt();
        st.sufficient = map.value(QStringLiteral("sufficient")).toBool();
        st.mean = map.value(QStringLiteral("mean")).toDouble();
        st.median = map.value(QStringLiteral("median")).toDouble();
        st.ewma = map.value(QStringLiteral("ewma")).toDouble();
        st.min = map.value(QStringLiteral("min")).toDouble();
        st.max = map.value(QStringLiteral("max")).toDouble();
        st.p95_valid = map.value(QStringLiteral("p95Valid")).toBool();
        st.p95 = map.value(QStringLiteral("p95")).toDouble();
        req.stats.push_back(std::move(st));
    }
    for (const auto& row : telemetry_->temporalEvents()) {
        const auto map = row.toMap();
        perflens::scripting::PackedEvent ev;
        ev.type = map.value(QStringLiteral("type")).toString().toStdString();
        ev.metric = map.value(QStringLiteral("metric")).toString().toStdString();
        ev.active = map.value(QStringLiteral("active")).toBool();
        ev.observed = map.value(QStringLiteral("observed")).toDouble();
        req.events.push_back(std::move(ev));
        if (req.events.size() >= 24) {
            break;
        }
    }
    for (const auto& row : telemetry_->storage()) {
        const auto map = row.toMap();
        if (map.value(QStringLiteral("kind")).toString() != QLatin1String("disk")) {
            continue;
        }
        perflens::scripting::PackedStorage s;
        s.id = map.value(QStringLiteral("id")).toString().toStdString();
        s.read_iops = map.value(QStringLiteral("readIops")).toDouble();
        s.write_iops = map.value(QStringLiteral("writeIops")).toDouble();
        s.queue_depth = map.value(QStringLiteral("queueDepth")).toDouble();
        s.busy_percent = map.value(QStringLiteral("busyRatio")).toDouble();
        s.busy_percent_raw = map.value(QStringLiteral("busyRatioRaw")).toDouble();
        s.read_latency_ms = map.value(QStringLiteral("readLatencyMs")).toDouble();
        req.storage.push_back(std::move(s));
    }
    if (auto* procs = telemetry_->processes()) {
        const int n = std::min(8, procs->count());
        for (int i = 0; i < n; ++i) {
            const auto map = procs->recordAt(i);
            perflens::scripting::PackedProcess p;
            p.pid = map.value(QStringLiteral("pid")).toInt();
            p.name = map.value(QStringLiteral("name")).toString().toStdString();
            p.cpu = map.value(QStringLiteral("cpu")).toDouble();
            p.memory = map.value(QStringLiteral("memory")).toDouble();
            req.processes.push_back(std::move(p));
        }
    }
    for (const auto& row : telemetry_->temporalCorrelations()) {
        if (req.correlations.size() >= perflens::scripting::kMaxCorrelations) {
            break;
        }
        const auto map = row.toMap();
        perflens::scripting::PackedCorrelation c;
        c.metric_a = map.value(QStringLiteral("a")).toString().toStdString();
        c.metric_b = map.value(QStringLiteral("b")).toString().toStdString();
        c.pearson = map.value(QStringLiteral("pearson")).toDouble();
        c.spearman = map.value(QStringLiteral("spearman")).toDouble();
        c.lag_steps = map.value(QStringLiteral("lag")).toInt();
        c.pairs = map.value(QStringLiteral("pairs")).toInt();
        c.window_seconds = map.value(QStringLiteral("windowSeconds")).toInt();
        if (c.window_seconds <= 0) {
            c.window_seconds = telemetry_->temporalWindowSeconds();
        }
        c.valid = map.value(QStringLiteral("valid")).toBool();
        c.reason = map.value(QStringLiteral("reason")).toString().toStdString();
        c.limitation = map.value(QStringLiteral("limitation")).toString().toStdString();
        if (c.limitation.empty()) {
            c.limitation = "Correlação não implica causalidade.";
        }
        req.correlations.push_back(std::move(c));
    }
    req.as_of_ns = telemetry_->cursorNs();
    return req;
}

void ScriptStudioController::applyResponse(const perflens::scripting::IpcResponse& res, const QString& op,
                                           const QString& executedCode) {
    if (res.timeout) {
        log(QStringLiteral("timeout"), tr("timeout"));
        ++consecutive_fail_;
    } else if (!res.ok) {
        log(QStringLiteral("error"),
            QStringLiteral("L%1 %2").arg(res.line).arg(QString::fromStdString(res.error)));
        ++consecutive_fail_;
    } else {
        consecutive_fail_ = 0;
        log(QStringLiteral("ok"),
            QStringLiteral("%1  %2 ms  lua %3 B  instr %4  fonte %5")
                .arg(op)
                .arg(res.ms, 0, 'f', 2)
                .arg(qulonglong(res.lua_bytes))
                .arg(res.instructions)
                .arg(data_source_));
    }
    if (consecutive_fail_ >= 3) {
        log(QStringLiteral("breaker"), tr("circuit breaker"));
        std::string err;
        (void)store_.set_enabled(current_id_.toStdString(), false, err);
        breaker_tripped_ = true;
        rebuildLibrary();
        consecutive_fail_ = 0;
    }
    derived_.clear();
    for (const auto& m : res.metrics) {
        if (m.id.rfind("custom.", 0) != 0) {
            log(QStringLiteral("warn"), tr("namespace custom"));
            continue;
        }
        if (!std::isfinite(m.value)) {
            log(QStringLiteral("warn"), tr("valor não finito"));
            continue;
        }
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::fromStdString(m.id));
        row.insert(QStringLiteral("name"), QString::fromStdString(m.name));
        row.insert(QStringLiteral("unit"), QString::fromStdString(m.unit));
        row.insert(QStringLiteral("value"), m.value);
        row.insert(QStringLiteral("entity"), QString::fromStdString(m.entity));
        row.insert(QStringLiteral("script"), current_id_);
        row.insert(QStringLiteral("source"), data_source_);
        derived_.push_back(row);
        if (derived_.size() >= 8) {
            break;
        }
    }
    custom_diags_.clear();
    for (const auto& d : res.diagnostics) {
        QVariantMap row;
        row.insert(QStringLiteral("title"), QString::fromStdString(d.title));
        row.insert(QStringLiteral("observation"), QString::fromStdString(d.observation));
        row.insert(QStringLiteral("hypothesis"), QString::fromStdString(d.hypothesis));
        row.insert(QStringLiteral("limitations"), QString::fromStdString(d.limitations));
        row.insert(QStringLiteral("entity"), QString::fromStdString(d.entity));
        row.insert(QStringLiteral("origin"), QStringLiteral("custom"));
        row.insert(QStringLiteral("script"), current_id_);
        QVariantList ev;
        for (const auto& e : d.evidence) {
            ev.push_back(QString::fromStdString(e));
        }
        row.insert(QStringLiteral("evidence"), ev);
        custom_diags_.push_back(row);
    }
    const auto live = data_source_ == QLatin1String("live") || data_source_ == QLatin1String("demo");
    if (persist_derived_ && sessions_ && live && op != QLatin1String("validate") && !derived_.isEmpty()) {
        const auto hash = QString::fromLatin1(
            QCryptographicHash::hash(executedCode.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
        QVariantList payload;
        const auto when = QDateTime::currentMSecsSinceEpoch();
        for (const auto& row : derived_) {
            auto m = row.toMap();
            m.insert(QStringLiteral("origin"), data_source_);
            m.insert(QStringLiteral("session"), QString::fromStdString(sessions_->recorder()->current().id));
            m.insert(QStringLiteral("at"), when);
            m.insert(QStringLiteral("op"), op);
            payload.push_back(m);
        }
        sessions_->persistDerived(payload, current_id_, hash);
    }
    updateRuntime();
    emit resultsChanged();
}

void ScriptStudioController::validate() {
    if (eval_busy_) {
        log(QStringLiteral("warn"), tr("ocupado"));
        return;
    }
    eval_busy_ = true;
    auto req = packRequest(QStringLiteral("validate"));
    auto res = host_.call(req, perflens::scripting::WorkerHost::kEvalTimeoutMs);
    eval_busy_ = false;
    applyResponse(res, QStringLiteral("validate"), QString::fromStdString(req.code));
}

void ScriptStudioController::runManual() {
    if (eval_busy_) {
        log(QStringLiteral("warn"), tr("ocupado"));
        return;
    }
    eval_busy_ = true;
    auto req = packRequest(QStringLiteral("eval"));
    auto res = host_.call(req, perflens::scripting::WorkerHost::kEvalTimeoutMs);
    eval_busy_ = false;
    applyResponse(res, QStringLiteral("eval"), QString::fromStdString(req.code));
}

void ScriptStudioController::runHistorical() {
    data_source_ = QStringLiteral("window");
    emit dataSourceChanged();
    runManual();
}

void ScriptStudioController::cancel() {
    host_.terminate();
    eval_busy_ = false;
    log(QStringLiteral("ok"), tr("worker encerrado"));
    updateRuntime();
}

void ScriptStudioController::tickPeriodic() {
    if (eval_busy_ || !host_.isolation_ok()) {
        return;
    }
    const auto enabled = store_.enabled_custom();
    if (enabled.empty()) {
        return;
    }
    static std::size_t idx = 0;
    const auto id = enabled[idx++ % enabled.size()];
    const auto rec = store_.get(id);
    if (rec.source.empty()) {
        return;
    }
    eval_busy_ = true;
    perflens::scripting::IpcRequest req = packRequest(QStringLiteral("eval"));
    req.script_id = id;
    req.code = rec.source;
    auto res = host_.call(req, perflens::scripting::WorkerHost::kEvalTimeoutMs);
    eval_busy_ = false;
    const auto keep = current_id_;
    current_id_ = QString::fromStdString(id);
    applyResponse(res, QStringLiteral("periodic"), QString::fromStdString(req.code));
    current_id_ = keep;
}

void ScriptStudioController::updateRuntime() {
    QVariantMap m;
    m.insert(QStringLiteral("isolationOk"), host_.isolation_ok());
    m.insert(QStringLiteral("isolation"), QString::fromStdString(host_.isolation_detail()));
    m.insert(QStringLiteral("spawnMs"), host_.cost().spawn_ms);
    m.insert(QStringLiteral("ipcMs"), host_.cost().ipc_ms);
    m.insert(QStringLiteral("evalMs"), host_.cost().last_eval_ms);
    m.insert(QStringLiteral("timeouts"), QVariant::fromValue(qulonglong(host_.cost().timeouts)));
    m.insert(QStringLiteral("failures"), QVariant::fromValue(qulonglong(host_.cost().failures)));
    m.insert(QStringLiteral("evals"), QVariant::fromValue(qulonglong(host_.cost().evals)));
    m.insert(QStringLiteral("workerPid"), QVariant::fromValue(qlonglong(host_.worker_pid())));
    m.insert(QStringLiteral("workerRss"), proc_rss(host_.worker_pid()));
    m.insert(QStringLiteral("mainRss"), self_rss());
    if (telemetry_) {
        m.insert(QStringLiteral("mainCpu"), telemetry_->instrumentation().value(QStringLiteral("selfCpu")));
        m.insert(QStringLiteral("collectMs"), telemetry_->instrumentation().value(QStringLiteral("totalMs")));
    }
    runtime_ = std::move(m);
    emit runtimeChanged();
}

void ScriptStudioController::probeWorker() {
    (void)host_.probe();
    updateRuntime();
}

bool ScriptStudioController::importFromUrl(const QUrl& url) {
    return importScript(url.toLocalFile());
}

bool ScriptStudioController::exportToUrl(const QUrl& url) {
    return exportScript(url.toLocalFile());
}
