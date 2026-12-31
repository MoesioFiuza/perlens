#include "TelemetryController.hpp"

#include "SessionController.hpp"
#include "core/Version.hpp"
#include "core/telemetry/MetricStatus.hpp"

#include <QLocale>
#include <QMetaObject>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace {

QVariantList toQList(const std::vector<double>& values) {
    QVariantList list;
    list.reserve(int(values.size()));
    for (double v : values) {
        list.push_back(v);
    }
    return list;
}

constexpr const char* kHistorySeries[] = {
    "cpu.utilization",
    "cpu.frequency",
    "cpu.pressure.some.avg10",
    "cpu.energy.package_watts",
    "cpu.temperature.package",
    "gpu.utilization",
    "gpu.temperature",
    "gpu.power",
    "gpu.temperature.junction",
    "memory.used_ratio",
    "memory.used_bytes",
    "memory.swap_ratio",
    "memory.pressure.some.avg10",
    "vram.used_ratio",
    "vram.used_bytes",
    "gtt.used_ratio",
    "storage.read_bytes_per_s",
    "storage.write_bytes_per_s",
    "storage.read_iops",
    "storage.write_iops",
    "storage.pressure.some.avg10",
    "network.rx_bytes_per_s",
    "network.tx_bytes_per_s",
    "network.rx_packets_per_s",
    "network.tx_packets_per_s",
    "network.tcp.retrans_per_s",
};

QString formatUptime(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) {
        return QStringLiteral("—");
    }
    const auto total = static_cast<int>(seconds);
    const int d = total / 86400;
    const int h = (total % 86400) / 3600;
    const int m = (total % 3600) / 60;
    if (d > 0) {
        return QStringLiteral("%1d %2h %3m").arg(d).arg(h).arg(m);
    }
    return QStringLiteral("%1h %2m").arg(h).arg(m);
}

} // namespace

TelemetryController::TelemetryController(bool demonstration, QObject* parent)
    : QObject(parent)
    , demonstration_(demonstration)
    , diagnostics_(demonstration) {
    provider_ = demonstration_ ? static_cast<perflens::core::ITelemetryProvider*>(&demo_)
                               : static_cast<perflens::core::ITelemetryProvider*>(&linux_);

    identity_raw_ = perflens::platform::linuxos::read_system_identity();
    const auto& identity = identity_raw_;
    hostname_ = QString::fromStdString(identity.hostname);
    distribution_ = QString::fromStdString(identity.distribution);
    session_ = QString::fromStdString(identity.session);
    if (!identity.desktop.empty()) {
        if (!session_.isEmpty()) {
            session_ += QStringLiteral(" · ");
        }
        session_ += QString::fromStdString(identity.desktop);
    }
    kernel_ = QString::fromStdString(identity.kernel);
    architecture_ = QString::fromStdString(identity.architecture);

    scheduler_.set_provider(provider_);
    scheduler_.set_listener([this](perflens::core::TelemetrySnapshot snapshot) {
        enqueueSnapshot(std::move(snapshot));
    });
}

TelemetryController::~TelemetryController() {
    scheduler_.stop();
}

void TelemetryController::start() {
    scheduler_.start();
}

void TelemetryController::applySchedulerPause() {
    scheduler_.pause(collection_paused_ || (!background_collection_ && !ui_active_));
}

void TelemetryController::setPaused(bool paused) {
    if (collection_paused_ == paused) {
        applySchedulerPause();
        return;
    }
    collection_paused_ = paused;
    applySchedulerPause();
    emit snapshotChanged();
}

void TelemetryController::setUiActive(bool active) {
    if (ui_active_ == active) {
        applySchedulerPause();
        return;
    }
    ui_active_ = active;
    applySchedulerPause();
    if (active) {
        publishSeries();
        emit snapshotChanged();
    }
    emit uiActiveChanged();
}

void TelemetryController::setBackgroundCollection(bool enabled) {
    background_collection_ = enabled;
    applySchedulerPause();
}

void TelemetryController::setSessions(SessionController* sessions) {
    sessions_ = sessions;
}

void TelemetryController::setIntervalMs(int ms) {
    scheduler_.set_interval(std::chrono::milliseconds{ms});
    interval_ms_ = ms;
    emit snapshotChanged();
}

void TelemetryController::setGraphicProfile(bool enabled) {
    linux_.set_graphic_profile(enabled);
}

std::vector<std::pair<std::int64_t, double>> TelemetryController::copyHistory(const std::string& id) const {
    const auto values = history_.values(id);
    const auto times = history_.times(id);
    std::vector<std::pair<std::int64_t, double>> out;
    const auto n = std::min(values.size(), times.size());
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (times[i] > 0) {
            out.emplace_back(times[i], values[i]);
        }
    }
    return out;
}

std::vector<perflens::core::ProcessRecord> TelemetryController::copyProcesses() const {
    return last_processes_;
}

QString TelemetryController::appVersion() const {
    return QString::fromUtf8(perflens::core::kAppVersion);
}

void TelemetryController::inspectDiagnostic(const QString& ruleId, qint64 startNs, int windowSeconds) {
    (void)ruleId;
    std::lock_guard lock(engine_mutex_);
    if (windowSeconds > 0) {
        engine_.set_window_seconds(windowSeconds);
    }
    if (startNs > 0) {
        engine_.set_cursor_ns(startNs);
    }
    publishTemporal();
    emit temporalChanged();
}

void TelemetryController::inspectEvidence(const QVariantList& metrics, qint64 startNs, int windowSeconds) {
    std::lock_guard lock(engine_mutex_);
    if (windowSeconds > 0) {
        engine_.set_window_seconds(windowSeconds);
    }
    if (startNs > 0) {
        engine_.set_cursor_ns(startNs);
    }
    std::vector<std::string> ids;
    for (const auto& m : metrics) {
        if (ids.size() >= 6) {
            break;
        }
        const auto s = m.toString();
        if (!s.isEmpty()) {
            ids.push_back(s.toStdString());
        }
    }
    if (!ids.empty()) {
        engine_.set_selected_metrics(std::move(ids));
    }
    engine_.set_follow_live(false);
    publishTemporal();
    emit temporalChanged();
}

void TelemetryController::setVisiblePanel(int panel) {
    visible_panel_ = panel;
}

void TelemetryController::enqueueSnapshot(perflens::core::TelemetrySnapshot snapshot) {
    {
        std::lock_guard lock(engine_mutex_);
        engine_.ingest(snapshot);
        diagnostics_.evaluate(snapshot, engine_);
        snapshot.stats.engine_duration_ms = engine_.engine_ms();
        snapshot.stats.engine_deferred = engine_.deferred();
        snapshot.stats.lua_duration_ms = diagnostics_.stats().total_ms;
        snapshot.stats.lua_deferred = diagnostics_.stats().deferred;
        snapshot.stats.lua_produced = diagnostics_.stats().produced;
        snapshot.stats.lua_failed = diagnostics_.stats().failed;
        if (sessions_) {
            sessions_->onTick(snapshot, diagnostics_.records(), engine_.events(), identity_raw_,
                              interval_ms_, diagnostics_.rule_manifest());
        }
    }
    {
        std::lock_guard lock(pending_mutex_);
        if (pending_) {
            ++dropped_snapshots_;
        }
        pending_ = std::move(snapshot);
    }
    bool expected = false;
    if (apply_queued_.compare_exchange_strong(expected, true)) {
        QMetaObject::invokeMethod(
            this, [this] { drainPending(); }, Qt::QueuedConnection);
    }
}

void TelemetryController::drainPending() {
    std::optional<perflens::core::TelemetrySnapshot> snap;
    {
        std::lock_guard lock(pending_mutex_);
        snap.swap(pending_);
    }
    if (snap) {
        applySnapshot(std::move(*snap));
    }
    {
        std::lock_guard lock(pending_mutex_);
        if (pending_) {
            QMetaObject::invokeMethod(
                this, [this] { drainPending(); }, Qt::QueuedConnection);
        } else {
            apply_queued_.store(false);
        }
    }
}

QVariantMap TelemetryController::metricToVariant(const perflens::core::MetricSample* sample) {
    QVariantMap map;
    if (sample == nullptr) {
        map.insert(QStringLiteral("id"), QString());
        map.insert(QStringLiteral("value"), QVariant());
        map.insert(QStringLiteral("display"), QStringLiteral("—"));
        map.insert(QStringLiteral("unit"), QString());
        map.insert(QStringLiteral("status"), QStringLiteral("unavailable"));
        map.insert(QStringLiteral("reason"), QStringLiteral("Ausente"));
        map.insert(QStringLiteral("available"), false);
        return map;
    }
    map.insert(QStringLiteral("id"), QString::fromStdString(sample->id));
    map.insert(QStringLiteral("unit"), QString::fromStdString(sample->unit));
    map.insert(QStringLiteral("status"),
               QString::fromUtf8(perflens::core::to_string(sample->status).data()));
    map.insert(QStringLiteral("reason"), QString::fromStdString(sample->unavailable_reason));
    map.insert(QStringLiteral("source"), QString::fromStdString(sample->source));
    map.insert(QStringLiteral("freshness"),
               QString::fromUtf8(perflens::core::to_string(sample->freshness).data()));
    map.insert(QStringLiteral("reused"), sample->freshness == perflens::core::ObservationFreshness::Reused);
    map.insert(QStringLiteral("available"), sample->has_value());
    if (sample->has_value()) {
        map.insert(QStringLiteral("value"), sample->value);
        const QLocale loc;
        const auto num = [&](double v, int digits) { return loc.toString(v, 'f', digits); };
        QString display;
        if (sample->unit == "%" || sample->unit == "°C" || sample->unit == "W" || sample->unit == "V") {
            display = num(sample->value, 1);
        } else if (sample->unit == "MHz") {
            if (sample->value >= 1000.0) {
                display = num(sample->value / 1000.0, sample->value >= 10000.0 ? 1 : 2);
                map.insert(QStringLiteral("unit"), QStringLiteral("GHz"));
            } else {
                display = num(sample->value, 0);
            }
        } else if (sample->unit == "RPM") {
            display = num(sample->value, 0);
        } else if (sample->unit == "B") {
            const double gib = sample->value / (1024.0 * 1024.0 * 1024.0);
            display = num(gib, 1);
            map.insert(QStringLiteral("unit"), QStringLiteral("GiB"));
        } else if (sample->unit == "B/s") {
            const double mib = sample->value / (1024.0 * 1024.0);
            display = num(mib, 1);
            map.insert(QStringLiteral("unit"), QStringLiteral("MiB/s"));
        } else if (sample->unit.empty() && !sample->unavailable_reason.empty()) {
            display = QString::fromStdString(sample->unavailable_reason);
        } else if (sample->unit.empty()) {
            display = num(sample->value, 2);
        } else {
            display = num(sample->value, 1);
        }
        map.insert(QStringLiteral("display"), display);
    } else {
        map.insert(QStringLiteral("value"), QVariant());
        map.insert(QStringLiteral("display"), QStringLiteral("—"));
    }
    return map;
}

QVariantMap TelemetryController::nodeToVariant(const perflens::core::TopologyNode& node) {
    QVariantMap map;
    map.insert(QStringLiteral("id"), QString::fromStdString(node.id));
    map.insert(QStringLiteral("kind"),
               QString::fromUtf8(perflens::core::to_string(node.kind).data()));
    map.insert(QStringLiteral("label"), QString::fromStdString(node.label));
    map.insert(QStringLiteral("index"), node.logical_index);
    QVariantList children;
    children.reserve(int(node.children.size()));
    for (const auto& child : node.children) {
        children.push_back(nodeToVariant(child));
    }
    map.insert(QStringLiteral("children"), children);
    return map;
}

void TelemetryController::setTemporalWindowSeconds(int seconds) {
    std::lock_guard lock(engine_mutex_);
    engine_.set_window_seconds(seconds);
    publishTemporal();
    emit temporalChanged();
}

void TelemetryController::inspectAt(qint64 ns) {
    std::lock_guard lock(engine_mutex_);
    engine_.set_cursor_ns(ns);
    publishTemporal();
    emit temporalChanged();
}

void TelemetryController::returnToLive() {
    std::lock_guard lock(engine_mutex_);
    engine_.set_follow_live(true);
    publishTemporal();
    emit temporalChanged();
}

void TelemetryController::toggleTemporalMetric(const QString& id) {
    std::lock_guard lock(engine_mutex_);
    auto selected = engine_.selected_metrics();
    const auto key = id.toStdString();
    const auto it = std::find(selected.begin(), selected.end(), key);
    if (it != selected.end()) {
        if (selected.size() > 1) {
            selected.erase(it);
        }
    } else if (selected.size() < 6) {
        selected.push_back(key);
    }
    engine_.set_selected_metrics(std::move(selected));
    publishTemporal();
    emit temporalChanged();
}

void TelemetryController::publishTemporal() {
    const auto pointsToList = [](const std::vector<perflens::temporal::SamplePoint>& points) {
        QVariantList values;
        QVariantList times;
        for (const auto& p : points) {
            values.push_back(p.value);
            times.push_back(QVariant::fromValue(qlonglong(p.monotonic_ns)));
        }
        return std::pair<QVariantList, QVariantList>{values, times};
    };

    static const struct {
        const char* id;
        const char* label;
        const char* color;
    } kTracks[] = {
        {"cpu.utilization", "CPU", "seriesA"},
        {"gpu.utilization", "GPU", "seriesB"},
        {"memory.used_ratio", "RAM", "seriesC"},
        {"vram.used_ratio", "VRAM", "seriesD"},
        {"storage.read_bytes_per_s", "Leitura", "seriesA"},
        {"network.rx_bytes_per_s", "Rede RX", "seriesB"},
        {"demo.correlated", "Demo correlacionada", "seriesC"},
        {"demo.uncorrelated", "Demo sem correlação", "seriesD"},
    };

    QVariantList tracks;
    QVariantMap cursor_values;
    const auto cursor = engine_.cursor_ns();
    for (const auto& track : kTracks) {
        bool selected = false;
        for (const auto& id : engine_.selected_metrics()) {
            if (id == track.id) {
                selected = true;
                break;
            }
        }
        const auto pts = engine_.series(track.id);
        const auto [values, times] = pointsToList(pts);
        QVariant nearest;
        for (const auto& p : pts) {
            if (p.monotonic_ns <= cursor) {
                nearest = p.value;
            }
        }
        if (nearest.isValid()) {
            cursor_values.insert(QString::fromUtf8(track.id), nearest);
        }
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::fromUtf8(track.id));
        row.insert(QStringLiteral("label"), QString::fromUtf8(track.label));
        row.insert(QStringLiteral("color"), QString::fromUtf8(track.color));
        row.insert(QStringLiteral("unit"), QString::fromStdString(engine_.unit(track.id)));
        row.insert(QStringLiteral("selected"), selected);
        row.insert(QStringLiteral("values"), values);
        row.insert(QStringLiteral("times"), times);
        tracks.push_back(row);
    }
    temporal_tracks_ = std::move(tracks);
    cursor_values_ = std::move(cursor_values);

    QVariantList events;
    QVariantList markers;
    for (const auto& event : engine_.events()) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::fromStdString(event.id));
        row.insert(QStringLiteral("type"), QString::fromUtf8(perflens::temporal::to_string(event.type)));
        row.insert(QStringLiteral("metric"), QString::fromStdString(event.metric));
        row.insert(QStringLiteral("startNs"), QVariant::fromValue(qlonglong(event.start_ns)));
        row.insert(QStringLiteral("endNs"), QVariant::fromValue(qlonglong(event.end_ns)));
        row.insert(QStringLiteral("active"), event.active);
        row.insert(QStringLiteral("observed"), event.observed);
        row.insert(QStringLiteral("baseline"), event.baseline);
        row.insert(QStringLiteral("evidence"), QString::fromStdString(event.evidence));
        events.push_back(row);
        markers.push_back(QVariant::fromValue(qlonglong(event.start_ns)));
    }
    temporal_events_ = std::move(events);

    QVariantList stats;
    for (const auto& st : engine_.evidence().stats) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::fromStdString(st.metric_id));
        row.insert(QStringLiteral("n"), int(st.n));
        row.insert(QStringLiteral("sufficient"), st.sufficient);
        row.insert(QStringLiteral("reason"), QString::fromStdString(st.insufficient_reason));
        row.insert(QStringLiteral("min"), st.min);
        row.insert(QStringLiteral("max"), st.max);
        row.insert(QStringLiteral("mean"), st.mean);
        row.insert(QStringLiteral("twMean"), st.time_weighted_mean);
        row.insert(QStringLiteral("median"), st.median);
        row.insert(QStringLiteral("stddev"), st.stddev);
        row.insert(QStringLiteral("p95"), st.p95);
        row.insert(QStringLiteral("p95Valid"), st.p95_valid);
        row.insert(QStringLiteral("p99"), st.p99);
        row.insert(QStringLiteral("p99Valid"), st.p99_valid);
        row.insert(QStringLiteral("ewma"), st.ewma);
        row.insert(QStringLiteral("mad"), st.mad);
        row.insert(QStringLiteral("slope"), st.slope_per_s);
        row.insert(QStringLiteral("method"), QString::fromStdString(st.percentile_method));
        stats.push_back(row);
    }
    temporal_stats_ = std::move(stats);

    QVariantList corr;
    for (const auto& c : engine_.evidence().correlations) {
        QVariantMap row;
        row.insert(QStringLiteral("a"), QString::fromStdString(c.metric_a));
        row.insert(QStringLiteral("b"), QString::fromStdString(c.metric_b));
        row.insert(QStringLiteral("pearson"), c.pearson);
        row.insert(QStringLiteral("spearman"), c.spearman);
        row.insert(QStringLiteral("lag"), c.lag_steps);
        row.insert(QStringLiteral("lagSeconds"), c.lag_seconds);
        row.insert(QStringLiteral("pairs"), int(c.pairs));
        row.insert(QStringLiteral("valid"), c.valid);
        row.insert(QStringLiteral("reason"), QString::fromStdString(c.reason));
        row.insert(QStringLiteral("limitation"), QString::fromStdString(c.limitation));
        row.insert(QStringLiteral("windowSeconds"), engine_.window_seconds());
        corr.push_back(row);
    }
    temporal_correlations_ = std::move(corr);

    QVariantList limits;
    for (const auto& line : engine_.evidence().limitations) {
        limits.push_back(QString::fromStdString(line));
    }
    evidence_limitations_ = std::move(limits);
}

void TelemetryController::publishDiagnostics() {
    QVariantList list;
    for (const auto& rec : diagnostics_.records()) {
        QVariantMap row;
        row.insert(QStringLiteral("ruleId"), QString::fromStdString(rec.rule_id));
        row.insert(QStringLiteral("entity"), QString::fromStdString(rec.entity));
        row.insert(QStringLiteral("title"), QString::fromStdString(rec.title));
        row.insert(QStringLiteral("category"), QString::fromStdString(rec.category));
        row.insert(QStringLiteral("observation"), QString::fromStdString(rec.observation));
        row.insert(QStringLiteral("hypothesis"), QString::fromStdString(rec.hypothesis));
        row.insert(QStringLiteral("limitations"), QString::fromStdString(rec.limitations));
        row.insert(QStringLiteral("investigate"), QString::fromStdString(rec.investigate));
        row.insert(QStringLiteral("active"), rec.active);
        row.insert(QStringLiteral("life"), QString::fromUtf8(perflens::diagnostics::to_string(rec.life)));
        row.insert(QStringLiteral("windowSeconds"), rec.window_seconds);
        row.insert(QStringLiteral("startNs"), QVariant::fromValue(qlonglong(rec.start_ns)));
        QStringList ev;
        for (const auto& e : rec.evidence) {
            ev.push_back(QString::fromStdString(e));
        }
        row.insert(QStringLiteral("evidence"), ev);
        list.push_back(row);
    }
    diagnostics_view_ = std::move(list);
    QVariantMap st;
    st.insert(QStringLiteral("totalMs"), diagnostics_.stats().total_ms);
    st.insert(QStringLiteral("deferred"), diagnostics_.stats().deferred);
    st.insert(QStringLiteral("produced"), diagnostics_.stats().produced);
    st.insert(QStringLiteral("failed"), diagnostics_.stats().failed);
    st.insert(QStringLiteral("disabled"), diagnostics_.stats().disabled);
    st.insert(QStringLiteral("rules"), diagnostics_.rule_count());
    diagnostic_stats_view_ = std::move(st);
}

void TelemetryController::applySnapshot(perflens::core::TelemetrySnapshot snapshot) {
    const auto apply_t0 = std::chrono::steady_clock::now();
    {
        std::lock_guard lock(engine_mutex_);
        publishTemporal();
        publishDiagnostics();
    }
    collection_state_ = QString::fromStdString(snapshot.collection_state);
    collection_detail_ = QString::fromStdString(snapshot.collection_detail);
    interval_ms_ = int(snapshot.interval.count());

    QVariantMap metrics;
    for (const auto& [id, sample] : snapshot.samples) {
        metrics.insert(QString::fromStdString(id), metricToVariant(&sample));
    }
    metrics_ = std::move(metrics);
    appendHistory(snapshot);
    if (ui_active_) {
        publishSeries();
    }

    snapshot.stats.dropped_snapshots = dropped_snapshots_;
    snapshot.stats.stored_samples = history_.stored_samples();
    QVariantMap inst;
    inst.insert(QStringLiteral("totalMs"), snapshot.stats.total_duration_ms);
    inst.insert(QStringLiteral("lagMs"), snapshot.stats.lag_ms);
    inst.insert(QStringLiteral("dropped"), QVariant::fromValue(qulonglong(snapshot.stats.dropped_snapshots)));
    inst.insert(QStringLiteral("storedSamples"), int(snapshot.stats.stored_samples));
    inst.insert(QStringLiteral("selfCpu"), snapshot.stats.self_cpu_percent);
    inst.insert(QStringLiteral("selfCpuAvailable"), snapshot.stats.self_cpu_available);
    inst.insert(QStringLiteral("selfRss"), snapshot.stats.self_rss_bytes);
    inst.insert(QStringLiteral("selfRssAvailable"), snapshot.stats.self_rss_available);
    inst.insert(QStringLiteral("selfPss"), snapshot.stats.self_pss_bytes);
    inst.insert(QStringLiteral("selfPssAvailable"), snapshot.stats.self_pss_available);
    inst.insert(QStringLiteral("selfWrite"), snapshot.stats.self_write_bytes);
    inst.insert(QStringLiteral("selfWritePerS"), snapshot.stats.self_write_bytes_per_s);
    inst.insert(QStringLiteral("selfWriteAvailable"), snapshot.stats.self_write_available);
    QVariantList threads;
    for (const auto& th : snapshot.stats.threads) {
        QVariantMap row;
        row.insert(QStringLiteral("name"), QString::fromStdString(th.name));
        row.insert(QStringLiteral("tid"), qulonglong(th.tid));
        row.insert(QStringLiteral("cpu"), th.percent);
        threads.push_back(row);
    }
    inst.insert(QStringLiteral("threads"), threads);
    inst.insert(QStringLiteral("engineMs"), snapshot.stats.engine_duration_ms);
    inst.insert(QStringLiteral("engineDeferred"), snapshot.stats.engine_deferred);
    inst.insert(QStringLiteral("luaMs"), snapshot.stats.lua_duration_ms);
    inst.insert(QStringLiteral("luaDeferred"), snapshot.stats.lua_deferred);
    inst.insert(QStringLiteral("luaProduced"), snapshot.stats.lua_produced);
    inst.insert(QStringLiteral("luaFailed"), snapshot.stats.lua_failed);
    QVariantList timings;
    for (const auto& timing : snapshot.stats.collectors) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::fromStdString(timing.id));
        row.insert(QStringLiteral("ms"), timing.duration_ms);
        row.insert(QStringLiteral("ran"), timing.ran);
        row.insert(QStringLiteral("failures"), timing.read_failures);
        timings.push_back(row);
    }
    inst.insert(QStringLiteral("collectors"), timings);
    instrumentation_ = std::move(inst);

    if (ui_active_) {
    topology_ = QVariantList{nodeToVariant(snapshot.topology.root)};

    auto collect_cpus = [&](const char* prefix_c) {
        QVariantList out;
        const std::string prefix = prefix_c;
        for (const auto& [id, sample] : snapshot.samples) {
            if (id.rfind(prefix, 0) != 0 || !id.ends_with(".utilization")) {
                continue;
            }
            const auto rest = id.substr(prefix.size());
            const auto dot = rest.find('.');
            if (dot == std::string::npos) {
                continue;
            }
            const int index = QString::fromStdString(rest.substr(0, dot)).toInt();
            QVariantMap item;
            item.insert(QStringLiteral("index"), index);
            item.insert(QStringLiteral("utilization"), metricToVariant(&sample));
            const auto freq_id = prefix + std::to_string(index) + ".frequency";
            item.insert(QStringLiteral("frequency"),
                        metricToVariant(perflens::core::find_sample(snapshot, freq_id)));
            out.push_back(item);
        }
        return out;
    };
    QVariantList logical = collect_cpus("cpu.logical.");
    if (logical.isEmpty()) {
        logical = collect_cpus("cpu.core.");
    }
    std::sort(logical.begin(), logical.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value(QStringLiteral("index")).toInt()
            < b.toMap().value(QStringLiteral("index")).toInt();
    });
    logical_cpus_ = std::move(logical);
    logical_cpu_count_ = logical_cpus_.size();

    if (const auto* uptime = perflens::core::find_sample(snapshot, "system.uptime_seconds")) {
        uptime_ = uptime->has_value() ? formatUptime(uptime->value) : QStringLiteral("—");
    }

    QVariantList storage;
    for (const auto& device : snapshot.storage) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), QString::fromStdString(device.id));
        map.insert(QStringLiteral("name"), QString::fromStdString(device.name));
        map.insert(QStringLiteral("kind"), QString::fromStdString(device.kind));
        map.insert(QStringLiteral("mount"), QString::fromStdString(device.mount));
        map.insert(QStringLiteral("fstype"), QString::fromStdString(device.fstype));
        map.insert(QStringLiteral("capacity"), device.capacity_bytes);
        map.insert(QStringLiteral("used"), device.used_bytes);
        map.insert(QStringLiteral("readRate"), device.read_bytes_per_s);
        map.insert(QStringLiteral("writeRate"), device.write_bytes_per_s);
        map.insert(QStringLiteral("readIops"), device.read_iops);
        map.insert(QStringLiteral("writeIops"), device.write_iops);
        map.insert(QStringLiteral("readLatencyMs"), device.read_latency_ms);
        map.insert(QStringLiteral("writeLatencyMs"), device.write_latency_ms);
        map.insert(QStringLiteral("inflight"), device.inflight);
        map.insert(QStringLiteral("busyRatio"), device.busy_ratio);
        map.insert(QStringLiteral("busyRatioRaw"), device.busy_ratio_raw);
        map.insert(QStringLiteral("queueDepth"), device.queue_depth);
        map.insert(QStringLiteral("temperature"), device.temperature_c);
        map.insert(QStringLiteral("temperatureAvailable"), device.temperature_available);
        map.insert(QStringLiteral("model"), QString::fromStdString(device.model));
        map.insert(QStringLiteral("status"),
                   QString::fromUtf8(perflens::core::to_string(device.status).data()));
        map.insert(QStringLiteral("reason"), QString::fromStdString(device.unavailable_reason));
        map.insert(QStringLiteral("available"), device.status == perflens::core::MetricStatus::Available);
        storage.push_back(map);
    }
    storage_ = std::move(storage);

    QVariantList network;
    for (const auto& iface : snapshot.network) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), QString::fromStdString(iface.id));
        map.insert(QStringLiteral("name"), QString::fromStdString(iface.name));
        map.insert(QStringLiteral("operstate"), QString::fromStdString(iface.operstate));
        map.insert(QStringLiteral("kind"), QString::fromStdString(iface.kind));
        map.insert(QStringLiteral("rx"), iface.rx_bytes_per_s);
        map.insert(QStringLiteral("tx"), iface.tx_bytes_per_s);
        map.insert(QStringLiteral("rxPackets"), iface.rx_packets_per_s);
        map.insert(QStringLiteral("txPackets"), iface.tx_packets_per_s);
        map.insert(QStringLiteral("rxErrors"), iface.rx_errors);
        map.insert(QStringLiteral("txErrors"), iface.tx_errors);
        map.insert(QStringLiteral("rxDropped"), iface.rx_dropped);
        map.insert(QStringLiteral("txDropped"), iface.tx_dropped);
        map.insert(QStringLiteral("speed"), iface.speed_mbps);
        map.insert(QStringLiteral("mtu"), iface.mtu);
        map.insert(QStringLiteral("rxErrorsPerS"), iface.rx_errors_per_s);
        map.insert(QStringLiteral("txErrorsPerS"), iface.tx_errors_per_s);
        map.insert(QStringLiteral("rxDroppedPerS"), iface.rx_dropped_per_s);
        map.insert(QStringLiteral("txDroppedPerS"), iface.tx_dropped_per_s);
        map.insert(QStringLiteral("status"),
                   QString::fromUtf8(perflens::core::to_string(iface.status).data()));
        map.insert(QStringLiteral("reason"), QString::fromStdString(iface.unavailable_reason));
        map.insert(QStringLiteral("available"), iface.status == perflens::core::MetricStatus::Available);
        network.push_back(map);
    }
    network_ = std::move(network);

    QVariantList sensors;
    for (const auto& sensor : snapshot.sensors) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), QString::fromStdString(sensor.id));
        map.insert(QStringLiteral("label"), QString::fromStdString(sensor.label));
        map.insert(QStringLiteral("unit"), QString::fromStdString(sensor.unit));
        map.insert(QStringLiteral("device"), QString::fromStdString(sensor.device));
        map.insert(QStringLiteral("origin"), QString::fromStdString(sensor.origin));
        map.insert(QStringLiteral("hwmon"), QString::fromStdString(sensor.hwmon));
        map.insert(QStringLiteral("controller"), QString::fromStdString(sensor.controller));
        map.insert(QStringLiteral("kind"), QString::fromStdString(sensor.kind));
        map.insert(QStringLiteral("value"), sensor.value);
        map.insert(QStringLiteral("display"),
                   sensor.status == perflens::core::MetricStatus::Available
                       ? QLocale().toString(sensor.value, 'f', 1)
                       : QStringLiteral("—"));
        map.insert(QStringLiteral("status"),
                   QString::fromUtf8(perflens::core::to_string(sensor.status).data()));
        map.insert(QStringLiteral("reason"), QString::fromStdString(sensor.unavailable_reason));
        map.insert(QStringLiteral("available"),
                   sensor.status == perflens::core::MetricStatus::Available);
        sensors.push_back(map);
    }
    sensors_ = std::move(sensors);

    QVariantList devices;
    for (const auto& device : snapshot.devices) {
        QVariantMap map;
        map.insert(QStringLiteral("id"), QString::fromStdString(device.id));
        map.insert(QStringLiteral("kind"), QString::fromStdString(device.kind));
        map.insert(QStringLiteral("name"), QString::fromStdString(device.name));
        map.insert(QStringLiteral("vendor"), QString::fromStdString(device.vendor));
        map.insert(QStringLiteral("driver"), QString::fromStdString(device.driver));
        map.insert(QStringLiteral("notes"), QString::fromStdString(device.notes));
        devices.push_back(map);
    }
    devices_ = std::move(devices);

    last_processes_ = snapshot.processes;
    ++apply_tick_;
    if (visible_panel_ == 0 || visible_panel_ == 6 || (apply_tick_ % 5) == 0) {
        processes_.replace(snapshot.processes);
    }
    }
    instrumentation_.insert(QStringLiteral("qmlApplyMs"),
                            std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - apply_t0)
                                .count());
    emit snapshotChanged();
    emit temporalChanged();
    emit diagnosticsChanged();
}

void TelemetryController::appendHistory(const perflens::core::TelemetrySnapshot& snapshot) {
    for (const auto& [id, sample] : snapshot.samples) {
        if (!sample.ingestible()) {
            continue;
        }
        for (const char* series_id : kHistorySeries) {
            if (id == series_id) {
                const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                    sample.monotonic_ts.time_since_epoch())
                                    .count();
                history_.append(id, sample.value, ns);
                break;
            }
        }
    }
}

void TelemetryController::publishSeries() {
    QVariantMap series;
    QVariantMap series_times;
    for (const char* id : kHistorySeries) {
        series.insert(QString::fromUtf8(id), QVariant::fromValue(toQList(history_.values(id))));
        QVariantList times;
        for (const auto t : history_.times(id)) {
            times.push_back(QVariant::fromValue(qlonglong(t)));
        }
        series_times.insert(QString::fromUtf8(id), times);
    }
    series_ = std::move(series);
    series_times_ = std::move(series_times);
}
