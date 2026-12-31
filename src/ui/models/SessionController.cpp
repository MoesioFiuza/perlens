#include "SessionController.hpp"

#include "sessions/Export.hpp"
#include "sessions/Sqlite.hpp"
#include "core/Version.hpp"

#include <QMetaObject>
#include <QtGlobal>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <mutex>

namespace {

QVariantMap statsMap(const perflens::sessions::PersistenceStats& s) {
    QVariantMap m;
    m.insert(QStringLiteral("queueDepth"), s.queue_depth);
    m.insert(QStringLiteral("queuePeak"), s.queue_peak);
    m.insert(QStringLiteral("queueBytes"), QVariant::fromValue(qulonglong(s.queue_bytes)));
    m.insert(QStringLiteral("queueBytesPeak"), QVariant::fromValue(qulonglong(s.queue_bytes_peak)));
    m.insert(QStringLiteral("writeBatchMs"), s.write_batch_ms);
    m.insert(QStringLiteral("txnMs"), s.txn_ms);
    m.insert(QStringLiteral("commitMs"), s.commit_ms);
    m.insert(QStringLiteral("checkpointMs"), s.checkpoint_ms);
    m.insert(QStringLiteral("queueWaitMs"), s.queue_wait_ms);
    m.insert(QStringLiteral("persistPerS"), s.persist_per_s);
    m.insert(QStringLiteral("usefulBytesPerS"), s.useful_bytes_per_s);
    m.insert(QStringLiteral("ioWriteBytesPerS"), s.io_write_bytes_per_s);
    m.insert(QStringLiteral("txnPerS"), s.txn_per_s);
    m.insert(QStringLiteral("writerCpu"), s.writer_cpu_percent);
    m.insert(QStringLiteral("finalizeMs"), s.finalize_ms);
    m.insert(QStringLiteral("usefulBytes"), QVariant::fromValue(qulonglong(s.useful_bytes)));
    m.insert(QStringLiteral("ioWriteBytes"), QVariant::fromValue(qulonglong(s.io_write_bytes)));
    m.insert(QStringLiteral("checkpoints"), QVariant::fromValue(qulonglong(s.checkpoints)));
    m.insert(QStringLiteral("txns"), QVariant::fromValue(qulonglong(s.txns)));
    m.insert(QStringLiteral("persisted"), QVariant::fromValue(qulonglong(s.persisted)));
    m.insert(QStringLiteral("framesPersisted"), QVariant::fromValue(qulonglong(s.frames_persisted)));
    m.insert(QStringLiteral("framesDropped"), QVariant::fromValue(qulonglong(s.frames_dropped)));
    m.insert(QStringLiteral("dropped"), QVariant::fromValue(qulonglong(s.dropped)));
    m.insert(QStringLiteral("dbBytes"), QVariant::fromValue(qulonglong(s.db_bytes)));
    m.insert(QStringLiteral("walBytes"), QVariant::fromValue(qulonglong(s.wal_bytes)));
    m.insert(QStringLiteral("shmBytes"), QVariant::fromValue(qulonglong(s.shm_bytes)));
    m.insert(QStringLiteral("snapshotsPerTxn"), s.snapshots_per_txn);
    m.insert(QStringLiteral("walFrames"), s.wal_frames);
    m.insert(QStringLiteral("walCheckpointed"), s.wal_checkpointed);
    m.insert(QStringLiteral("walPending"), s.wal_pending);
    m.insert(QStringLiteral("checkpointRc"), s.checkpoint_rc);
    m.insert(QStringLiteral("checkpointsFull"), QVariant::fromValue(qulonglong(s.checkpoints_full)));
    m.insert(QStringLiteral("checkpointsPartial"), QVariant::fromValue(qulonglong(s.checkpoints_partial)));
    m.insert(QStringLiteral("writeAmp"), s.write_amp);
    m.insert(QStringLiteral("checkpointResult"), QString::fromStdString(s.checkpoint_result));
    m.insert(QStringLiteral("journalMode"), QString::fromStdString(s.journal_mode));
    m.insert(QStringLiteral("synchronous"), QString::fromStdString(s.synchronous));
    m.insert(QStringLiteral("walAutocheckpoint"), s.wal_autocheckpoint);
    m.insert(QStringLiteral("pageSize"), s.page_size);
    m.insert(QStringLiteral("journalSizeLimit"), QVariant::fromValue(qlonglong(s.journal_size_limit)));
    m.insert(QStringLiteral("busyTimeoutMs"), s.busy_timeout_ms);
    m.insert(QStringLiteral("queryMs"), s.query_ms);
    m.insert(QStringLiteral("compareMs"), s.compare_ms);
    m.insert(QStringLiteral("exclusive"), s.exclusive);
    m.insert(QStringLiteral("coverageLoss"), s.coverage_loss);
    m.insert(QStringLiteral("lastError"), QString::fromStdString(s.last_error));
    return m;
}

} // namespace

bool SessionController::operationFailed() const {
    if (!last_error_.isEmpty() && last_error_ != startup_error_) return true;
    if (exclusive()) {
        const auto persisted = QString::fromStdString(recorder_.stats().last_error);
        return !persisted.isEmpty() && persisted != startup_error_;
    }
    return false;
}

QVariantMap SessionController::summaryToVariant(const perflens::sessions::SessionSummary& s) {
    QVariantMap m;
    m.insert(QStringLiteral("id"), QString::fromStdString(s.id));
    m.insert(QStringLiteral("name"), QString::fromStdString(s.name));
    m.insert(QStringLiteral("description"), QString::fromStdString(s.description));
    m.insert(QStringLiteral("origin"), QString::fromStdString(s.origin));
    m.insert(QStringLiteral("state"), QString::fromStdString(s.state));
    m.insert(QStringLiteral("startedUnix"), QVariant::fromValue(qlonglong(s.started_unix)));
    m.insert(QStringLiteral("durationNs"), QVariant::fromValue(qlonglong(s.duration_ns)));
    m.insert(QStringLiteral("sampleCount"), QVariant::fromValue(qlonglong(s.sample_count)));
    m.insert(QStringLiteral("dropped"), QVariant::fromValue(qlonglong(s.dropped_samples)));
    m.insert(QStringLiteral("coverage"), s.coverage_ratio);
    m.insert(QStringLiteral("hardware"), QString::fromStdString(s.hardware_summary));
    m.insert(QStringLiteral("bytes"), QVariant::fromValue(qlonglong(s.bytes_logical)));
    m.insert(QStringLiteral("events"), QVariant::fromValue(qlonglong(s.event_count)));
    m.insert(QStringLiteral("diagnostics"), QVariant::fromValue(qlonglong(s.diagnostic_count)));
    m.insert(QStringLiteral("interrupt"), QString::fromStdString(s.interrupt_reason));
    m.insert(QStringLiteral("lastSampleNs"), QVariant::fromValue(qlonglong(s.last_sample_ns)));
    return m;
}

SessionController::SessionController(bool demonstration, QObject* parent)
    : QObject(parent)
    , demonstration_(demonstration)
    , recorder_(demonstration) {
    identity_ = perflens::platform::linuxos::read_system_identity();
    std::string error;
    (void)recorder_.open(error);
    if (!error.empty()) {
        last_error_ = QString::fromStdString(error);
    } else if (!recorder_.exclusive()) {
        last_error_ = QStringLiteral("sem escritor exclusivo");
    }
    startup_error_ = last_error_;
    if (!exclusive()) {
        const bool update = storageSchema() > 0 && storageSchema() < requiredSchema()
            && startup_error_.startsWith(QStringLiteral("Banco no schema "))
            && startup_error_.endsWith(QStringLiteral("perflens --migrate-sessions"));
        if (update) storage_state_ = QStringLiteral("update");
        else if (startup_error_.startsWith(QStringLiteral("outra instância detém ")))
            storage_state_ = QStringLiteral("locked");
        else if (storageSchema() > requiredSchema()) storage_state_ = QStringLiteral("newer");
        else storage_state_ = QStringLiteral("error");
    }
    if (storage_state_ == QLatin1String("error") || storage_state_ == QLatin1String("newer"))
        std::clog << "Sessões: " << startup_error_.toStdString() << '\n';
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    if (!demonstration_) {
        std::string capture_error;
        auto capture = std::make_unique<perflens::frames::Capture>(recorder_);
        if (capture->start(capture_error)) {
            std::clog << "PERFLENS_FRAME_SOCKET=" << capture->socket_path() << '\n' << std::flush;
            frame_capture_ = std::move(capture);
        } else {
            frame_capture_error_ = QString::fromStdString(capture_error);
            std::clog << capture_error << '\n';
        }
    }
#endif
    compare_worker_.setMaxThreadCount(1);
    replay_timer_.setInterval(250);
    QObject::connect(&replay_timer_, &QTimer::timeout, this, [this] { tickReplay(); });
    clock_timer_.setInterval(250);
    QObject::connect(&clock_timer_, &QTimer::timeout, this, [this] {
        emit recordingChanged();
    });
    poll_timer_.setInterval(1000);
    QObject::connect(&poll_timer_, &QTimer::timeout, this, [this] {
        const QString fault = operationFailed() ? (!last_error_.isEmpty() && last_error_ != startup_error_
            ? last_error_ : QString::fromStdString(recorder_.stats().last_error)) : QString{};
        if (fault != logged_operation_error_) {
            if (!fault.isEmpty()) std::clog << "Sessões: " << fault.toStdString() << '\n';
            logged_operation_error_ = fault;
        }
        emit recordingChanged();
        syncClock();
        if (overlay_ == QLatin1String("library")) {
            refreshLibrary();
        }
    });
    poll_timer_.start();
    refreshLibrary();
}

SessionController::~SessionController() {
    cancelFrameCompare();
    // O worker usa o store e o contexto Qt até enfileirar a resposta.
    compare_worker_.waitForDone();
}

namespace {

perflens::sessions::FrameReplayScope parseScope(const QString& text) {
    perflens::sessions::FrameReplayScope s;
    const auto p = text.split(QLatin1Char('/'));
    if (p.size() >= 5) {
        s.pid = p[0].toUInt();
        s.process_start = p[1].toULongLong();
        s.instance = p[2].toULongLong();
        s.device = p[3].toULongLong();
        s.queue = p[4].toULongLong();
    }
    return s;
}

std::uint64_t parseSwapchain(const QString& text) {
    const auto p = text.split(QLatin1Char('/'));
    return p.size() >= 6 ? p[5].toULongLong() : 0;
}

QVariant optVar(const std::optional<double>& v) {
    return v ? QVariant(*v) : QVariant();
}

} // namespace

QVariantMap SessionController::frameCompareToVariant(const perflens::sessions::FrameCompareResult& r) {
    QVariantMap m;
    m.insert(QStringLiteral("mode"), QStringLiteral("frames"));
    m.insert(QStringLiteral("ok"), r.ok);
    m.insert(QStringLiteral("error"), QString::fromStdString(r.error));
    m.insert(QStringLiteral("costMs"), r.cost_ms);
    m.insert(QStringLiteral("method"), QString::fromStdString(r.method_version));
    m.insert(QStringLiteral("mixedSemantics"), r.mixed_semantics);
    auto side = [](const perflens::sessions::FrameSideStats& s) {
        QVariantMap o;
        o.insert(QStringLiteral("id"), QString::fromStdString(s.summary.id));
        o.insert(QStringLiteral("name"), QString::fromStdString(s.summary.name));
        o.insert(QStringLiteral("origin"), QString::fromStdString(s.summary.origin));
        o.insert(QStringLiteral("state"), QString::fromStdString(s.summary.state));
        o.insert(QStringLiteral("application"), QString::fromStdString(s.summary.name));
        o.insert(QStringLiteral("stream"), QString::fromStdString(s.stream.identity));
        o.insert(QStringLiteral("durationNs"), QVariant::fromValue(qlonglong(s.summary.duration_ns)));
        o.insert(QStringLiteral("coverage"), s.summary.coverage_ratio);
        o.insert(QStringLiteral("drops"), QVariant::fromValue(qlonglong(s.summary.dropped_samples)));
        o.insert(QStringLiteral("presentations"), QVariant::fromValue(qlonglong(s.presentations)));
        o.insert(QStringLiteral("losses"), QVariant::fromValue(qlonglong(s.losses)));
        o.insert(QStringLiteral("gaps"), QVariant::fromValue(qlonglong(s.gaps)));
        o.insert(QStringLiteral("fps"), s.frametime.fps);
        o.insert(QStringLiteral("intervalMs"), s.summary.interval_ms);
        o.insert(QStringLiteral("fg"), QString::fromStdString(s.declared.fg));
        o.insert(QStringLiteral("fgMul"), QString::fromStdString(s.declared.fg_mul));
        o.insert(QStringLiteral("game"), QString::fromStdString(s.declared.game));
        o.insert(QStringLiteral("api"), QString::fromStdString(s.declared.api));
        o.insert(QStringLiteral("proton"), QString::fromStdString(s.declared.proton));
        o.insert(QStringLiteral("preset"), QString::fromStdString(s.declared.preset));
        o.insert(QStringLiteral("upscaler"), QString::fromStdString(s.declared.upscaler));
        o.insert(QStringLiteral("outputRes"), QString::fromStdString(s.declared.output_res));
        o.insert(QStringLiteral("scenario"), QString::fromStdString(s.declared.scenario));
        o.insert(QStringLiteral("semantics"), QString::fromStdString(s.capture_semantics));
        QVariantList env;
        for (const auto& e : s.environment) {
            env.push_back(QVariantMap{{QStringLiteral("key"), QString::fromStdString(e.key)},
                                      {QStringLiteral("value"), QString::fromStdString(e.value)},
                                      {QStringLiteral("source"), QString::fromStdString(e.source)}});
        }
        o.insert(QStringLiteral("env"), env);
        QVariantList ft, t, pw, pwt;
        for (auto v : s.series_ft_ms) ft.push_back(v);
        for (auto v : s.series_t_s) t.push_back(v);
        for (auto v : s.series_power_w) pw.push_back(v);
        for (auto v : s.series_power_t_s) pwt.push_back(v);
        o.insert(QStringLiteral("ft"), ft);
        o.insert(QStringLiteral("t"), t);
        o.insert(QStringLiteral("pw"), pw);
        o.insert(QStringLiteral("pwt"), pwt);
        return o;
    };
    m.insert(QStringLiteral("a"), side(r.a));
    m.insert(QStringLiteral("b"), side(r.b));
    QVariantList rows;
    for (const auto& x : r.metrics) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::fromStdString(x.id));
        row.insert(QStringLiteral("unit"), QString::fromStdString(x.unit));
        row.insert(QStringLiteral("lowerBetter"), x.lower_better);
        row.insert(QStringLiteral("a"), optVar(x.a));
        row.insert(QStringLiteral("b"), optVar(x.b));
        row.insert(QStringLiteral("abs"), optVar(x.abs_diff));
        row.insert(QStringLiteral("pct"), optVar(x.pct_diff));
        row.insert(QStringLiteral("note"), QString::fromStdString(x.note));
        rows.push_back(row);
    }
    m.insert(QStringLiteral("metrics"), rows);
    QVariantList comps;
    for (const auto& c : r.comparability) {
        comps.push_back(QVariantMap{{QStringLiteral("field"), QString::fromStdString(c.field)},
                                    {QStringLiteral("a"), QString::fromStdString(c.a)},
                                    {QStringLiteral("b"), QString::fromStdString(c.b)},
                                    {QStringLiteral("status"), QString::fromStdString(c.status)}});
    }
    m.insert(QStringLiteral("comparability"), comps);
    QStringList findings;
    for (const auto& f : r.findings) {
        findings.push_back(QString::fromStdString(f));
    }
    QStringList limits;
    for (const auto& f : r.limitations) {
        limits.push_back(QString::fromStdString(f));
    }
    m.insert(QStringLiteral("findings"), findings);
    m.insert(QStringLiteral("limitations"), limits.join(QLatin1Char(' ')));
    m.insert(QStringLiteral("limitList"), limits);
    QVariantMap hist;
    QVariantList densA, densB, edges, ecdfX, ecdfA, ecdfB;
    for (auto v : r.histogram.density_a) densA.push_back(v);
    for (auto v : r.histogram.density_b) densB.push_back(v);
    for (auto v : r.histogram.edges_ms) edges.push_back(v);
    for (auto v : r.histogram.ecdf_x_ms) ecdfX.push_back(v);
    for (auto v : r.histogram.ecdf_a) ecdfA.push_back(v);
    for (auto v : r.histogram.ecdf_b) ecdfB.push_back(v);
    hist.insert(QStringLiteral("densityA"), densA);
    hist.insert(QStringLiteral("densityB"), densB);
    hist.insert(QStringLiteral("edges"), edges);
    hist.insert(QStringLiteral("ecdfX"), ecdfX);
    hist.insert(QStringLiteral("ecdfA"), ecdfA);
    hist.insert(QStringLiteral("ecdfB"), ecdfB);
    m.insert(QStringLiteral("hist"), hist);
    m.insert(QStringLiteral("context"), r.ok ? QStringLiteral("frames") : QStringLiteral("insufficient"));
    return m;
}

void SessionController::cancelFrameCompare() {
    if (compare_cancel_) compare_cancel_->store(true);
    compare_cancel_.reset();
    compare_worker_.clear();
    compare_busy_ = false;
}

void SessionController::onTick(const perflens::core::TelemetrySnapshot& snapshot,
                               const std::vector<perflens::diagnostics::DiagnosticRecord>& diagnostics,
                               const std::vector<perflens::temporal::TemporalEvent>& events,
                               const perflens::platform::linuxos::SystemIdentity& identity, int interval_ms,
                               std::string_view lua_manifest) {
    onSharedTick(std::make_shared<const perflens::core::TelemetrySnapshot>(snapshot),
                 diagnostics, events, identity, interval_ms, lua_manifest);
}

void SessionController::onSharedTick(std::shared_ptr<const perflens::core::TelemetrySnapshot> snapshot,
                                    const std::vector<perflens::diagnostics::DiagnosticRecord>& diagnostics,
                                    const std::vector<perflens::temporal::TemporalEvent>& events,
                                    const perflens::platform::linuxos::SystemIdentity& identity, int interval_ms,
                                    std::string_view lua_manifest) {
    if (!snapshot) return;
    std::shared_ptr<const perflens::core::TelemetrySnapshot> previous;
    {
        std::lock_guard lock(tick_mutex_);
        previous = std::move(last_snapshot_);
        last_snapshot_ = snapshot;
        identity_ = identity;
        interval_ms_ = interval_ms;
        lua_manifest_ = lua_manifest;
    }
    recorder_.ingest(*snapshot, diagnostics, events);
}

QString SessionController::recorderState() const {
    return QString::fromUtf8(perflens::sessions::to_string(recorder_.state()));
}

QString SessionController::sessionName() const {
    return QString::fromStdString(recorder_.current().name);
}

qint64 SessionController::elapsedNs() const {
    return static_cast<qint64>(recorder_.current().last_sample_ns);
}

qint64 SessionController::recordingElapsedNs() const {
    return static_cast<qint64>(recorder_.recording_elapsed_ns());
}

QVariantMap SessionController::persistStats() const {
    return statsMap(recorder_.stats());
}

void SessionController::refreshLibrary() {
    QVariantList list;
    for (const auto& s : recorder_.store().list()) {
        list.push_back(summaryToVariant(s));
    }
    library_ = std::move(list);
    emit libraryChanged();
}

bool SessionController::startRecording(const QString& name, const QString& description,
                                       const QString& application, const QString& notes) {
    std::shared_ptr<const perflens::core::TelemetrySnapshot> snap;
    perflens::platform::linuxos::SystemIdentity ident;
    int interval = 1000;
    std::string manifest;
    {
        std::lock_guard lock(tick_mutex_);
        snap = last_snapshot_;
        ident = identity_;
        interval = interval_ms_;
        manifest = lua_manifest_;
    }
    if (!snap) {
        last_error_ = QStringLiteral("Aguardar a primeira amostra.");
        emit recordingChanged();
        return false;
    }
    perflens::sessions::WorkloadMeta w;
    w.application = application.toStdString();
    w.notes = notes.toStdString();
    std::string error;
    const bool ok = recorder_.start(name.toStdString(), description.toStdString(), std::move(w), *snap, ident, qVersion(),
                                    manifest, interval, error);
    if (!ok) {
        last_error_ = QString::fromStdString(error);
    } else {
        last_error_.clear();
    }
    emit recordingChanged();
    syncClock();
    refreshLibrary();
    return ok;
}

void SessionController::syncClock() {
    const auto st = recorder_.state();
    const bool run = st == perflens::sessions::RecorderState::Recording
        || st == perflens::sessions::RecorderState::Paused;
    if (run) {
        if (!clock_timer_.isActive()) {
            clock_timer_.start();
        }
    } else if (clock_timer_.isActive()) {
        clock_timer_.stop();
    }
}

void SessionController::pauseRecording() {
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    if (frame_capture_) frame_capture_->pause_recording();
    else
#endif
        recorder_.pause();
    emit recordingChanged();
}

void SessionController::resumeRecording() {
    recorder_.resume();
    emit recordingChanged();
}

void SessionController::stopRecording() {
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    if (frame_capture_) frame_capture_->stop_recording();
    else
#endif
        recorder_.stop();
    emit recordingChanged();
    syncClock();
    refreshLibrary();
}

void SessionController::addMarker(const QString& kind, const QString& title, const QString& description) {
    perflens::sessions::PersistMarker m;
    m.kind = kind.toStdString();
    m.title = title.toStdString();
    m.description = description.toStdString();
    m.rel_ns = recorder_.current().last_sample_ns;
    recorder_.add_marker(std::move(m));
    emit recordingChanged();
}

void SessionController::setOverlay(const QString& name) {
    overlay_ = name;
    if (name != QLatin1String("compare") && compare_busy_) {
        cancelFrameCompare();
        compare_.clear();
        emit compareChanged();
    }
    if (name == QLatin1String("library")) {
        refreshLibrary();
    }
    emit overlayChanged();
}

void SessionController::renameSession(const QString& id, const QString& name) {
    std::string error;
    if (!recorder_.store().rename(id.toStdString(), name.toStdString(), error) && error.empty())
        error = "Não foi possível renomear a sessão.";
    last_error_ = QString::fromStdString(error);
    refreshLibrary();
}

bool SessionController::deleteSession(const QString& id, bool confirmed) {
    if (!confirmed) {
        return false;
    }
    // A sessão em gravação nunca é excluída.
    const auto state = recorder_.state();
    using perflens::sessions::RecorderState;
    if ((state == RecorderState::Recording || state == RecorderState::Paused || state == RecorderState::Finalizing)
        && recorder_.current().id == id.toStdString()) {
        last_error_ = QStringLiteral("Uma sessão em gravação não pode ser excluída.");
        emit recordingChanged();
        return false;
    }
    std::string error;
    const bool ok = recorder_.store().remove(id.toStdString(), error);
    last_error_ = QString::fromStdString(error);
    refreshLibrary();
    return ok;
}

void SessionController::openReplay(const QString& id) {
    replay_id_ = id;
    auto meta = recorder_.store().get(id.toStdString());
    replay_duration_ = meta ? meta->last_sample_ns : 0;
    replay_cursor_ = 0;
    replay_playing_ = false;
    overlay_ = QStringLiteral("replay");
    loadReplayWindow();
    emit overlayChanged();
    emit replayChanged();
}

void SessionController::loadReplayWindow() {
    if (replay_id_.isEmpty()) {
        return;
    }
    const auto id = replay_id_.toStdString();
    const auto t1 = replay_cursor_ > 0 ? replay_cursor_ : replay_duration_;
    const auto t0 = std::max<qint64>(0, t1 - 60'000'000'000ll);
    QVariantMap series;
    const char* metrics[] = {"cpu.utilization", "gpu.utilization", "memory.used_ratio",
                             "vram.used_ratio", "storage.read_bytes_per_s", "network.rx_bytes_per_s",
                             nullptr};
    for (int i = 0; metrics[i]; ++i) {
        auto win = recorder_.store().query_series(id, metrics[i], t0, t1, 720, true);
        QVariantList values;
        QVariantList times;
        for (const auto& p : win.points) {
            values.push_back(p.value ? QVariant(*p.value) : QVariant());
            times.push_back(QVariant::fromValue(qlonglong(p.rel_ns)));
        }
        QVariantMap row;
        row.insert(QStringLiteral("values"), values);
        row.insert(QStringLiteral("times"), times);
        row.insert(QStringLiteral("unit"), QString::fromStdString(win.unit));
        row.insert(QStringLiteral("downsampled"), win.downsampled);
        series.insert(QString::fromUtf8(metrics[i]), row);
    }
    replay_series_ = std::move(series);
    QVariantList markers;
    for (const auto& m : recorder_.store().query_markers(id)) {
        markers.push_back(QVariantMap{{"kind", QString::fromStdString(m.kind)},
                                      {"title", QString::fromStdString(m.title)},
                                      {"relNs", QVariant::fromValue(qlonglong(m.rel_ns))}});
    }
    replay_markers_ = std::move(markers);
    QVariantList diags;
    for (const auto& d : recorder_.store().query_diagnostics(id)) {
        diags.push_back(QVariantMap{{"ruleId", QString::fromStdString(d.rule_id)},
                                    {"title", QString::fromStdString(d.title)},
                                    {"life", QString::fromStdString(d.life)},
                                    {"observation", QString::fromStdString(d.observation)},
                                    {"hypothesis", QString::fromStdString(d.hypothesis)},
                                    {"limitations", QString::fromStdString(d.limitations)}});
    }
    replay_diagnostics_ = std::move(diags);
    QVariantList ev;
    for (const auto& e : recorder_.store().query_events(id)) {
        ev.push_back(QVariantMap{{"type", QString::fromStdString(e.type)},
                                 {"metric", QString::fromStdString(e.metric)},
                                 {"startNs", QVariant::fromValue(qlonglong(e.start_ns))}});
    }
    replay_events_ = std::move(ev);
}

void SessionController::setReplayPlaying(bool playing) {
    replay_playing_ = playing;
    if (playing) {
        replay_timer_.start();
    } else {
        replay_timer_.stop();
    }
    emit replayChanged();
}

void SessionController::setReplaySpeed(double speed) {
    if (speed == 0.5 || speed == 1.0 || speed == 2.0 || speed == 4.0) {
        replay_speed_ = speed;
        emit replayChanged();
    }
}

void SessionController::setReplayCursor(qint64 ns) {
    replay_cursor_ = std::max<qint64>(0, std::min(ns, replay_duration_));
    loadReplayWindow();
    emit replayChanged();
}

void SessionController::tickReplay() {
    replay_cursor_ += static_cast<qint64>(250'000'000.0 * replay_speed_);
    if (replay_cursor_ >= replay_duration_) {
        replay_cursor_ = replay_duration_;
        replay_playing_ = false;
        replay_timer_.stop();
    }
    loadReplayWindow();
    emit replayChanged();
}

void SessionController::closeReplay() {
    replay_playing_ = false;
    replay_timer_.stop();
    replay_id_.clear();
    overlay_.clear();
    emit overlayChanged();
    emit replayChanged();
}

void SessionController::compare(const QString& a, const QString& b, const QString& align) {
    cancelFrameCompare();
    last_frame_compare_.reset();
    auto mode = perflens::sessions::AlignMode::Relative;
    if (align == QLatin1String("normalized")) {
        mode = perflens::sessions::AlignMode::Normalized;
    } else if (align == QLatin1String("marker")) {
        mode = perflens::sessions::AlignMode::Marker;
    }
    const auto result =
        perflens::sessions::compare_sessions(recorder_.store(), a.toStdString(), b.toStdString(), mode, 0, 0, 0);
    QVariantMap m;
    m.insert(QStringLiteral("context"), QString::fromStdString(result.context));
    m.insert(QStringLiteral("limitations"), QString::fromStdString(result.limitations));
    m.insert(QStringLiteral("costMs"), result.cost_ms);
    QStringList diffs;
    for (const auto& d : result.fingerprint_diffs) {
        diffs.push_back(QString::fromStdString(d));
    }
    m.insert(QStringLiteral("diffs"), diffs);
    QVariantList rows;
    for (const auto& r : result.rows) {
        QVariantMap row;
        row.insert(QStringLiteral("metric"), QString::fromStdString(r.metric_id));
        row.insert(QStringLiteral("aMean"), r.a_mean);
        row.insert(QStringLiteral("bMean"), r.b_mean);
        row.insert(QStringLiteral("aMedian"), r.a_median);
        row.insert(QStringLiteral("bMedian"), r.b_median);
        row.insert(QStringLiteral("abs"), r.abs_mean);
        row.insert(QStringLiteral("rel"), r.rel_mean);
        row.insert(QStringLiteral("relValid"), r.rel_valid);
        row.insert(QStringLiteral("p95Valid"), r.p95_valid);
        row.insert(QStringLiteral("p99Valid"), r.p99_valid);
        row.insert(QStringLiteral("aP95"), r.a_p95);
        row.insert(QStringLiteral("bP95"), r.b_p95);
        row.insert(QStringLiteral("note"), QString::fromStdString(r.note));
        rows.push_back(row);
    }
    m.insert(QStringLiteral("rows"), rows);
    m.insert(QStringLiteral("mode"), QStringLiteral("telemetry"));
    compare_ = std::move(m);
    overlay_ = QStringLiteral("compare");
    emit compareChanged();
    emit overlayChanged();
}

void SessionController::compareFrames(const QString& a, const QString& b, const QString& streamA,
                                      const QString& streamB, qint64 a0, qint64 a1, qint64 b0, qint64 b1) {
    cancelFrameCompare();
    last_frame_compare_.reset();
    compare_a_ = a;
    compare_b_ = b;
    compare_stream_a_ = streamA;
    compare_stream_b_ = streamB;
    compare_a0_ = a0;
    compare_a1_ = a1;
    compare_b0_ = b0;
    compare_b1_ = b1;
    overlay_ = QStringLiteral("compare");
    compare_busy_ = true;
    compare_ = {{QStringLiteral("mode"), QStringLiteral("frames")}, {QStringLiteral("busy"), true}};
    compare_cancel_ = std::make_shared<std::atomic<bool>>(false);
    const bool demo_ids = a.startsWith(QLatin1String("demo:"));
    auto req = perflens::sessions::FrameCompareRequest{};
    req.session_a = a.toStdString();
    req.session_b = b.toStdString();
    req.stream_a = parseScope(streamA);
    req.stream_b = parseScope(streamB);
    req.swapchain_a = parseSwapchain(streamA);
    req.swapchain_b = parseSwapchain(streamB);
    req.a0 = a0;
    req.a1 = a1;
    req.b0 = b0;
    req.b1 = b1;
    const auto scene = demo_ids ? a.mid(5).toStdString() : std::string{};
    const auto* store = &recorder_.store();
    compare_worker_.start([this, token = compare_cancel_, req = std::move(req), scene, store] {
        if (token->load()) return;
        auto result = std::make_shared<const perflens::sessions::FrameCompareResult>(
            scene.empty() ? perflens::sessions::compare_frame_sessions(*store, req, token.get())
                          : perflens::sessions::demo_frame_compare(scene));
        if (token->load()) return;
        auto map = frameCompareToVariant(*result);
        if (token->load()) return;
        QMetaObject::invokeMethod(this, [this, token, result, map = std::move(map)]() mutable {
            if (compare_cancel_ != token) return;
            compare_cancel_.reset();
            last_frame_compare_ = result;
            compare_ = std::move(map);
            compare_busy_ = false;
            last_error_ = QString::fromStdString(result->error);
            emit compareChanged();
            emit recordingChanged();
        }, Qt::QueuedConnection);
    });
    emit overlayChanged();
    emit compareChanged();
}

void SessionController::swapFrameCompare() {
    compareFrames(compare_b_, compare_a_, compare_stream_b_, compare_stream_a_, compare_b0_, compare_b1_,
                  compare_a0_, compare_a1_);
}

QVariantList SessionController::listFrameStreams(const QString& id) const {
    QVariantList out;
    std::string error;
    perflens::sessions::SqliteDb db;
    if (!db.open(recorder_.store().db_path(), SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, error)) {
        return out;
    }
    for (const auto& s : perflens::sessions::list_frame_streams(db.get(), id.toStdString())) {
        QVariantMap m;
        m.insert(QStringLiteral("identity"), QString::fromStdString(s.identity));
        m.insert(QStringLiteral("presentations"), QVariant::fromValue(qlonglong(s.presentations)));
        m.insert(QStringLiteral("firstNs"), QVariant::fromValue(qlonglong(s.first_ns)));
        m.insert(QStringLiteral("lastNs"), QVariant::fromValue(qlonglong(s.last_ns)));
        out.push_back(m);
    }
    return out;
}

bool SessionController::setDeclaredGraphics(const QString& id, const QVariantMap& fields) {
    perflens::sessions::DeclaredGraphics g;
    auto take = [&](const char* k) { return fields.value(QLatin1String(k)).toString().toStdString(); };
    g.game = take("game");
    g.api = take("api");
    g.proton = take("proton");
    g.output_res = take("outputRes");
    g.internal_res = take("internalRes");
    g.preset = take("preset");
    g.upscaler = take("upscaler");
    g.quality = take("quality");
    g.fg = take("fg");
    g.fg_mul = take("fgMul");
    g.optiscaler = take("optiscaler");
    g.optiscaler_ver = take("optiscalerVer");
    g.vsync = take("vsync");
    g.fps_limit = take("fpsLimit");
    g.rt = take("rt");
    g.scenario = take("scenario");
    g.notes = take("notes");
    std::string error;
    const bool ok = perflens::sessions::merge_declared_graphics(recorder_.store(), id.toStdString(), g, error);
    last_error_ = QString::fromStdString(error);
    emit recordingChanged();
    return ok;
}

bool SessionController::exportFrameCompare(const QString& path, const QString& format, bool overwrite) {
    if (!last_frame_compare_) {
        last_error_ = QStringLiteral("nenhuma comparação de frames");
        emit recordingChanged();
        return false;
    }
    std::string error;
    const bool ok = perflens::sessions::export_frame_compare(*last_frame_compare_, path.toStdString(),
                                                            format.toStdString(), overwrite, error);
    last_error_ = QString::fromStdString(error);
    emit recordingChanged();
    return ok;
}

bool SessionController::exportCsv(const QString& id, const QString& path, bool overwrite) {
    std::string error;
    const bool ok = perflens::sessions::export_csv(recorder_.store(), id.toStdString(), {}, path.toStdString(),
                                                   overwrite, error);
    last_error_ = QString::fromStdString(error);
    emit recordingChanged();
    return ok;
}

bool SessionController::exportJson(const QString& id, const QString& path, bool overwrite) {
    std::string error;
    const bool ok =
        perflens::sessions::export_json(recorder_.store(), id.toStdString(), path.toStdString(), overwrite, error);
    last_error_ = QString::fromStdString(error);
    emit recordingChanged();
    return ok;
}

void SessionController::persistDerived(const QVariantList& samples, const QString& scriptId,
                                       const QString& scriptHash,
                                       const perflens::sessions::Recorder::RecordingPoint& point) {
    if (scriptHash.size() != 64 || point.session.empty() || point.origin != (demonstration_ ? "demo" : "live")) return;
    const auto origin = QString::fromStdString(point.origin);
    const auto session = QString::fromStdString(point.session);
    std::vector<perflens::sessions::Recorder::DerivedSample> out;
    out.reserve(8);
    for (const auto& row : samples) {
        const auto m = row.toMap();
        const auto op = m.value(QStringLiteral("op")).toString();
        if (m.value(QStringLiteral("origin")).toString() != origin
            || m.value(QStringLiteral("session")).toString() != session
            || m.value(QStringLiteral("source")).toString() != origin
            || (op != QLatin1String("eval") && op != QLatin1String("periodic"))) continue;
        bool at_ok = false, value_ok = false;
        const auto at = m.value(QStringLiteral("at")).toLongLong(&at_ok);
        const auto value = m.value(QStringLiteral("value")).toDouble(&value_ok);
        if (!at_ok || at != point.at_ns || !value_ok || !std::isfinite(value)) continue;
        perflens::sessions::PersistSample s;
        s.metric_id = m.value(QStringLiteral("id")).toString().toStdString();
        if (!s.metric_id.starts_with("custom.")) continue;
        s.unit = m.value(QStringLiteral("unit")).toString().toStdString();
        s.entity = m.value(QStringLiteral("entity")).toString().toStdString();
        s.status = m.value(QStringLiteral("availability")).toString().toStdString();
        if (s.status.empty()) {
            s.status = "available";
        }
        s.freshness = "fresh";
        s.reason = "script=" + scriptId.toStdString() + " sha256=" + scriptHash.toStdString()
            + " origin=" + point.origin + " session=" + point.session
            + " generation=" + std::to_string(point.generation)
            + " op=" + op.toStdString()
            + " t=" + std::to_string(at);
        s.value = value;
        out.push_back({at, std::move(s)});
        if (out.size() >= 8) {
            break;
        }
    }
    recorder_.ingest_derived(point, std::move(out));
}
