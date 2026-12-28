#include "SessionController.hpp"

#include "sessions/Export.hpp"
#include "core/Version.hpp"

#include <QtGlobal>
#include <algorithm>
#include <chrono>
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
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    if (!demonstration_ && qgetenv("PERFLENS_FRAME_CAPTURE") == QByteArrayLiteral("1")) {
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
    replay_timer_.setInterval(250);
    QObject::connect(&replay_timer_, &QTimer::timeout, this, [this] { tickReplay(); });
    clock_timer_.setInterval(250);
    QObject::connect(&clock_timer_, &QTimer::timeout, this, [this] { emit recordingChanged(); });
    poll_timer_.setInterval(1000);
    QObject::connect(&poll_timer_, &QTimer::timeout, this, [this] {
        emit recordingChanged();
        syncClock();
        if (overlay_ == QLatin1String("library")) {
            refreshLibrary();
        }
    });
    poll_timer_.start();
    refreshLibrary();
}

void SessionController::onTick(const perflens::core::TelemetrySnapshot& snapshot,
                               const std::vector<perflens::diagnostics::DiagnosticRecord>& diagnostics,
                               const std::vector<perflens::temporal::TemporalEvent>& events,
                               const perflens::platform::linuxos::SystemIdentity& identity, int interval_ms,
                               std::string_view lua_manifest) {
    {
        std::lock_guard lock(tick_mutex_);
        last_snapshot_ = snapshot;
        identity_ = identity;
        interval_ms_ = interval_ms;
        lua_manifest_ = std::string(lua_manifest);
    }
    recorder_.ingest(snapshot, diagnostics, events);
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
    perflens::core::TelemetrySnapshot snap;
    perflens::platform::linuxos::SystemIdentity ident;
    int interval = 1000;
    std::string manifest;
    {
        std::lock_guard lock(tick_mutex_);
        if (!last_snapshot_) {
            last_error_ = QStringLiteral("Aguardar a primeira amostra.");
            emit recordingChanged();
            return false;
        }
        snap = *last_snapshot_;
        ident = identity_;
        interval = interval_ms_;
        manifest = lua_manifest_;
    }
    perflens::sessions::WorkloadMeta w;
    w.application = application.toStdString();
    w.notes = notes.toStdString();
    std::string error;
    const bool ok = recorder_.start(name.toStdString(), description.toStdString(), w, snap, ident, qVersion(),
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
    if (name == QLatin1String("library")) {
        refreshLibrary();
    }
    emit overlayChanged();
}

void SessionController::renameSession(const QString& id, const QString& name) {
    std::string error;
    recorder_.store().rename(id.toStdString(), name.toStdString(), error);
    last_error_ = QString::fromStdString(error);
    refreshLibrary();
}

bool SessionController::deleteSession(const QString& id, bool confirmed) {
    if (!confirmed) {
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
    compare_ = std::move(m);
    overlay_ = QStringLiteral("compare");
    emit compareChanged();
    emit overlayChanged();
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
                                       const QString& scriptHash) {
    if (recorder_.state() != perflens::sessions::RecorderState::Recording) {
        return;
    }
    std::vector<perflens::sessions::PersistSample> out;
    for (const auto& row : samples) {
        const auto m = row.toMap();
        const auto id = m.value(QStringLiteral("id")).toString().toStdString();
        if (id.rfind("custom.", 0) != 0) {
            continue;
        }
        perflens::sessions::PersistSample s;
        s.metric_id = id;
        s.unit = m.value(QStringLiteral("unit")).toString().toStdString();
        s.entity = m.value(QStringLiteral("entity")).toString().toStdString();
        s.status = m.value(QStringLiteral("availability")).toString().toStdString();
        if (s.status.empty()) {
            s.status = "available";
        }
        s.freshness = "fresh";
        s.reason = "script=" + scriptId.toStdString() + " sha256=" + scriptHash.toStdString()
            + " origin=custom";
        s.value = m.value(QStringLiteral("value")).toDouble();
        out.push_back(std::move(s));
        if (out.size() >= 8) {
            break;
        }
    }
    recorder_.ingest_derived(std::move(out));
}
