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

constexpr const char* kHistorySeries[] = {
    "cpu.utilization",
    "cpu.frequency",
    "cpu.pressure.some.avg10",
    "cpu.energy.package_watts",
    "cpu.temperature.package",
    "gpu.utilization",
    "gpu.clock.sclk",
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
    render_enabled_.store(active);
    applySchedulerPause();
    if (active) {
        requestView();
        if (live_.first) applySnapshot(*live_.first);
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
    interval_ms_ = int(scheduler_.interval().count());
    emit snapshotChanged();
}

void TelemetryController::setGraphicProfile(bool enabled) {
    linux_.set_graphic_profile(enabled);
}

std::vector<std::pair<std::int64_t, double>> TelemetryController::copyHistory(const std::string& id) const {
    std::vector<std::pair<std::int64_t, double>> out;
    std::lock_guard lock(history_mutex_);
    out.reserve(history_.points(id).size());
    for (const auto& p : history_.points(id))
        if (p.monotonic_ns > 0) out.emplace_back(p.monotonic_ns, p.value);
    return out;
}

std::vector<perflens::temporal::SamplePoint> TelemetryController::copyHistory(
    const std::string& id, std::int64_t from, std::int64_t to) const {
    std::lock_guard lock(history_mutex_);
    const auto& points = history_.points(id);
    auto it = std::ranges::lower_bound(points, from, {}, &perflens::core::TimedValue::monotonic_ns);
    const auto end = std::ranges::lower_bound(it, points.end(), to, {}, &perflens::core::TimedValue::monotonic_ns);
    std::vector<perflens::temporal::SamplePoint> result;
    result.reserve(end - it);
    for (; it != end; ++it)
        result.push_back({it->monotonic_ns, it->value, it->break_before, it->period_ns});
    return result;
}

std::vector<perflens::core::ProcessRecord> TelemetryController::copyProcesses() const {
    return last_processes_;
}

QString TelemetryController::appVersion() const {
    return QString::fromUtf8(perflens::core::kAppVersion);
}

void TelemetryController::inspectDiagnostic(const QString& ruleId, qint64 startNs, int windowSeconds) {
    (void)ruleId;
    inspectEvidence({}, startNs, windowSeconds);
}

void TelemetryController::inspectEvidence(const QVariantList& metrics, qint64 startNs, int windowSeconds) {
    if (windowSeconds > 0) inspection_.seconds = windowSeconds;
    inspection_.cursor = startNs > 0 ? startNs : view_.end;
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
        inspection_.metrics = std::move(ids);
    }
    requestView();
}

void TelemetryController::setVisiblePanel(int panel) {
    visible_panel_ = panel;
}

void TelemetryController::enqueueSnapshot(perflens::core::TelemetrySnapshot snapshot) {
    // Collection owns retention. Only the pending visual snapshot may be replaced.
    appendHistory(snapshot);
    LiveContext context;
    {
        engine_.ingest_live(snapshot);
        snapshot.stats.engine_duration_ms = engine_.engine_ms();
        snapshot.stats.engine_deferred = engine_.deferred();
        snapshot.stats.dropped_snapshots = dropped_snapshots_.load();
        diagnostics_.evaluate(snapshot, engine_);
        snapshot.stats.lua_duration_ms = diagnostics_.stats().total_ms;
        snapshot.stats.lua_deferred = diagnostics_.stats().deferred;
        snapshot.stats.lua_produced = diagnostics_.stats().produced;
        snapshot.stats.lua_failed = diagnostics_.stats().failed;
        context = {std::make_shared<const perflens::core::TelemetrySnapshot>(std::move(snapshot)),
                   std::make_shared<const perflens::temporal::EvidencePack>(engine_.live_evidence())};
    }
    if (sessions_) {
        sessions_->onSharedTick(context.first, diagnostics_.records(), engine_.events(), identity_raw_,
                          int(context.first->interval.count()), manifest_);
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
        if (auto* capture = sessions_->frameCapture())
            linux_.set_monitored_processes(capture->monitored_processes());
#endif
    }
    publish(std::move(context));
}

void TelemetryController::requestView() {
    ++inspection_.revision;
    scheduler_.request_view([this, request = inspection_] {
        worker_revision_ = request.revision;
        engine_.set_window_seconds(request.seconds);
        engine_.set_selected_metrics(request.metrics);
        if (request.cursor > 0) engine_.set_cursor_ns(request.cursor);
        else engine_.set_follow_live(true);
        publish({});
    });
}

void TelemetryController::publish(LiveContext context) {
    std::optional<View> next;
    if (render_enabled_.load()) {
        engine_.refresh_view();
        auto& view = next.emplace();
        view.revision = worker_revision_;
        view.seconds = engine_.window_seconds();
        view.begin = engine_.window_start_ns();
        view.end = engine_.window_end_ns();
        view.follow = engine_.follow_live();
        view.expired = engine_.cursor_expired();
        view.partial = engine_.evidence().deferred;
        publishTemporal(view);
        publishDiagnostics(view);
    }
    {
        std::lock_guard lock(pending_mutex_);
        if (context.first) {
            if (pending_.first) ++dropped_snapshots_;
            pending_.swap(context);
        }
        if (next) pending_view_.swap(next);
        if (std::exchange(apply_queued_, true)) return;
    }
    QMetaObject::invokeMethod(this, [this] { drainPending(); }, Qt::QueuedConnection);
}

void TelemetryController::drainPending() {
    LiveContext snap;
    std::optional<View> next;
    {
        std::lock_guard lock(pending_mutex_);
        snap.swap(pending_);
        next.swap(pending_view_);
        apply_queued_ = false;
    }
    const bool update = ui_active_ && next && next->revision == inspection_.revision;
    if (update) view_ = std::move(*next);
    if (snap.first) {
        live_ = std::move(snap);
        if (ui_active_) applySnapshot(*live_.first);
    }
    if (update) {
        emit temporalChanged();
        emit diagnosticsChanged();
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
        if (sample->unit == "lanes") {
            display = QStringLiteral("×") + num(sample->value, 0);
            map.insert(QStringLiteral("unit"), QString());
        } else if (sample->unit == "V") {
            display = num(sample->value, 3);
        } else if (sample->unit == "%" || sample->unit == "°C" || sample->unit == "W") {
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
    inspection_.seconds = seconds;
    requestView();
}

void TelemetryController::inspectAt(qint64 ns) {
    if (ns <= 0 || ns > view_.end) return;
    inspection_.cursor = ns;
    requestView();
}

void TelemetryController::returnToLive() {
    inspection_.cursor = 0;
    requestView();
}

void TelemetryController::toggleTemporalMetric(const QString& id) {
    auto& selected = inspection_.metrics;
    const auto key = id.toStdString();
    const auto it = std::find(selected.begin(), selected.end(), key);
    if (it != selected.end()) {
        if (selected.size() > 1) {
            selected.erase(it);
        }
    } else if (selected.size() < 6) {
        selected.push_back(key);
    }
    requestView();
}

void TelemetryController::publishTemporal(View& view) const {
    const auto pointsToList = [](const std::vector<perflens::temporal::SamplePoint>& points) {
        QVariantList values;
        QVariantList times;
        const auto step = perflens::temporal::cadence_ns(points);
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& p = points[i];
            if (i && !perflens::temporal::continuous(points[i-1], p, step)) {
                values.push_back(QVariant{});
                times.push_back(qlonglong(p.monotonic_ns));
            }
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
        {"storage.write_bytes_per_s", "Escrita", "seriesB"},
        {"cpu.pressure.some.avg10", "Pressão da CPU", "seriesC"},
        {"memory.pressure.some.avg10", "Pressão de memória", "seriesB"},
        {"storage.pressure.some.avg10", "Pressão de armazenamento", "seriesD"},
        {"cpu.frequency", "Frequência da CPU", "seriesA"},
        {"cpu.temperature.package", "Temperatura da CPU", "seriesA"},
        {"gpu.power", "Potência da GPU", "seriesB"},
        {"network.rx_bytes_per_s", "Rede RX", "seriesB"},
        {"demo.correlated", "Demo correlacionada", "seriesC"},
        {"demo.uncorrelated", "Demo sem correlação", "seriesD"},
    };

    QVariantList tracks;
    QVariantMap cursor_values;
    const auto cursor = engine_.cursor_ns();
    for (const auto& track : kTracks) {
        if (!demonstration_ && std::string_view(track.id).starts_with("demo.")) continue;
        bool selected = false;
        for (const auto& id : engine_.selected_metrics()) {
            if (id == track.id) {
                selected = true;
                break;
            }
        }
        const auto pts = selected ? engine_.series(track.id) : std::vector<perflens::temporal::SamplePoint>{};
        const auto [values, times] = pointsToList(pts);
        const auto step = pts.empty() ? 0 : pts.back().period_ns;
        const auto gap = step ? 1.5 * step : 2.5e9;
        if (!pts.empty() && cursor - pts.back().monotonic_ns <= gap && engine_.available_at_cursor(track.id))
            cursor_values.insert(QString::fromUtf8(track.id), pts.back().value);
        QVariantMap row;
        row.insert("gapNs", double(perflens::temporal::kRetentionNs));
        row.insert(QStringLiteral("id"), QString::fromUtf8(track.id));
        row.insert(QStringLiteral("label"), QString::fromUtf8(track.label));
        row.insert(QStringLiteral("color"), QString::fromUtf8(track.color));
        row.insert(QStringLiteral("unit"), QString::fromStdString(engine_.unit(track.id)));
        row.insert(QStringLiteral("selected"), selected);
        row.insert(QStringLiteral("values"), values);
        row.insert(QStringLiteral("times"), times);
        tracks.push_back(row);
    }
    view.tracks = std::move(tracks);
    view.values = std::move(cursor_values);

    QVariantList events;
    for (const auto& event : engine_.evidence().events) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::fromStdString(event.id));
        row.insert(QStringLiteral("type"), QString::fromUtf8(perflens::temporal::to_string(event.type)));
        row.insert(QStringLiteral("metric"), QString::fromStdString(event.metric));
        row.insert(QStringLiteral("startNs"), QVariant::fromValue(qlonglong(event.start_ns)));
        row.insert(QStringLiteral("endNs"), QVariant::fromValue(qlonglong(event.end_ns)));
        row.insert(QStringLiteral("active"), event.active);
        row.insert("insufficient", event.insufficient);
        if (!event.insufficient) row.insert(QStringLiteral("observed"), event.observed);
        row.insert(QStringLiteral("baseline"), event.baseline);
        row.insert(QStringLiteral("evidence"), QString::fromStdString(event.evidence));
        events.push_back(row);
    }
    view.events = std::move(events);

    QVariantList stats;
    for (const auto& st : engine_.evidence().stats) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), QString::fromStdString(st.metric_id));
        row.insert(QStringLiteral("n"), int(st.n));
        row.insert(QStringLiteral("sufficient"), st.sufficient);
        row.insert(QStringLiteral("reason"), QString::fromStdString(st.insufficient_reason));
        row.insert("coverage", std::min(1., st.covered_ns / (view.seconds * 1e9)));
        if (!st.sufficient) { stats.push_back(row); continue; }
        row.insert(QStringLiteral("min"), st.min);
        row.insert(QStringLiteral("max"), st.max);
        row.insert(QStringLiteral("mean"), st.mean);
        if (st.time_weighted) row.insert(QStringLiteral("twMean"), st.time_weighted_mean);
        row.insert(QStringLiteral("median"), st.median);
        row.insert(QStringLiteral("stddev"), st.stddev);
        if (st.p95_valid) row.insert(QStringLiteral("p95"), st.p95);
        row.insert(QStringLiteral("p95Valid"), st.p95_valid);
        if (st.p99_valid) row.insert(QStringLiteral("p99"), st.p99);
        row.insert(QStringLiteral("p99Valid"), st.p99_valid);
        row.insert(QStringLiteral("ewma"), st.ewma);
        row.insert(QStringLiteral("mad"), st.mad);
        if (st.trend_valid) row.insert(QStringLiteral("slope"), st.slope_per_s);
        row.insert(QStringLiteral("method"), QString::fromStdString(st.percentile_method));
        stats.push_back(row);
    }
    view.stats = std::move(stats);

    QVariantList corr;
    for (const auto& c : engine_.evidence().correlations) {
        QVariantMap row;
        row.insert(QStringLiteral("a"), QString::fromStdString(c.metric_a));
        row.insert(QStringLiteral("b"), QString::fromStdString(c.metric_b));
        if (c.valid) {
            row.insert(QStringLiteral("pearson"), c.pearson);
            row.insert(QStringLiteral("spearman"), c.spearman);
            if (c.lag_steps) {
                row.insert(QStringLiteral("lag"), c.lag_steps);
                row.insert(QStringLiteral("lagSeconds"), c.lag_seconds);
            }
        }
        row.insert("coverage", c.coverage);
        row.insert("frequency", c.frequency_hz);
        row.insert("alignment", c.aligned_fraction);
        row.insert(QStringLiteral("pairs"), int(c.pairs));
        row.insert(QStringLiteral("valid"), c.valid);
        row.insert(QStringLiteral("reason"), QString::fromStdString(c.reason));
        row.insert(QStringLiteral("limitation"), QString::fromStdString(c.limitation));
        row.insert(QStringLiteral("windowSeconds"), engine_.window_seconds());
        corr.push_back(row);
    }
    view.correlations = std::move(corr);

    QVariantList limits;
    for (const auto& line : engine_.evidence().limitations) {
        limits.push_back(QString::fromStdString(line));
    }
    view.limits = std::move(limits);
}

void TelemetryController::publishDiagnostics(View& view) const {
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
    view.diagnostics = std::move(list);
    QVariantMap st;
    st.insert(QStringLiteral("totalMs"), diagnostics_.stats().total_ms);
    st.insert(QStringLiteral("deferred"), diagnostics_.stats().deferred);
    st.insert(QStringLiteral("produced"), diagnostics_.stats().produced);
    st.insert(QStringLiteral("failed"), diagnostics_.stats().failed);
    st.insert(QStringLiteral("disabled"), diagnostics_.stats().disabled);
    st.insert(QStringLiteral("rules"), diagnostics_.rule_count());
    view.diagnosticStats = std::move(st);
}

void TelemetryController::applySnapshot(const perflens::core::TelemetrySnapshot& snapshot) {
    const auto apply_t0 = std::chrono::steady_clock::now();
    collection_state_ = QString::fromStdString(snapshot.collection_state);
    collection_detail_ = QString::fromStdString(snapshot.collection_detail);

    QVariantMap metrics;
    for (const auto& [id, sample] : snapshot.samples) {
        metrics.insert(QString::fromStdString(id), metricToVariant(&sample));
    }
    metrics_ = std::move(metrics);
    publishSeries(std::chrono::duration_cast<std::chrono::nanoseconds>(snapshot.monotonic_ts.time_since_epoch()).count());

    QVariantMap inst;
    inst.insert(QStringLiteral("totalMs"), snapshot.stats.total_duration_ms);
    inst.insert(QStringLiteral("lagMs"), snapshot.stats.lag_ms);
    inst.insert(QStringLiteral("dropped"), QVariant::fromValue(qulonglong(snapshot.stats.dropped_snapshots)));
    {
        std::lock_guard lock(history_mutex_);
        inst.insert(QStringLiteral("storedSamples"), int(history_.stored_samples()));
    }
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
        const bool available = sensor.status == perflens::core::MetricStatus::Available && std::isfinite(sensor.value);
        const int decimals = sensor.unit == "V" ? 3 : sensor.unit == "RPM" ? 0 : 1;
        if (available) map.insert(QStringLiteral("value"), sensor.value);
        map.insert(QStringLiteral("display"), available ? QLocale().toString(sensor.value, 'f', decimals)
                                                         : QStringLiteral("—"));
        if (sensor.has_crit && std::isfinite(sensor.crit))
            map.insert(QStringLiteral("critical"), QLocale().toString(sensor.crit, 'f', decimals));
        map.insert(QStringLiteral("status"),
                   QString::fromUtf8(perflens::core::to_string(sensor.status).data()));
        map.insert(QStringLiteral("reason"), QString::fromStdString(sensor.unavailable_reason));
        map.insert(QStringLiteral("available"), available);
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
}

void TelemetryController::appendHistory(const perflens::core::TelemetrySnapshot& snapshot) {
    const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(snapshot.monotonic_ts.time_since_epoch()).count();
    std::lock_guard lock(history_mutex_);
    history_.advance(now);
    for (const char* id : kHistorySeries) {
        const auto* sample = perflens::core::find_sample(snapshot, id);
        if (!sample || sample->freshness == perflens::core::ObservationFreshness::Reused
            || sample->monotonic_ts > snapshot.monotonic_ts) continue;
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(sample->monotonic_ts.time_since_epoch()).count();
        history_.append(id, sample->ingestible() ? sample->value : std::numeric_limits<double>::quiet_NaN(), ns);
    }
}

void TelemetryController::publishSeries(std::int64_t now) {
    QVariantMap series;
    QVariantMap series_times;
    for (const char* id : kHistorySeries) {
        QVariantList values, times;
        // The small overview plots show three minutes. Inspection retains the full history.
        const auto row = copyHistory(id, now - 180'000'000'000LL, now + 1);
        values.reserve(row.size());
        times.reserve(row.size());
        for (const auto& p : row) {
            if (p.break_before && !values.isEmpty()) {
                values.push_back(QVariant{});
                times.push_back(qlonglong(p.monotonic_ns));
            }
            values.push_back(p.value);
            times.push_back(qlonglong(p.monotonic_ns));
        }
        series.insert(QString::fromUtf8(id), values);
        series_times.insert(QString::fromUtf8(id), times);
    }
    series_ = std::move(series);
    series_times_ = std::move(series_times);
}
