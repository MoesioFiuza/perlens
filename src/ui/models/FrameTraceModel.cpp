#include "FrameTraceModel.hpp"
#include "SessionController.hpp"
#include "TelemetryController.hpp"
#include "core/time/MonotonicClock.hpp"
#include "frames/ExactAnalytics.hpp"
#include "frames/Investigate.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSet>
#include <QStandardPaths>
#include <cmath>
#include <limits>
#include <string_view>
#include <tuple>

namespace {
using namespace perflens::frames;
namespace db = perflens::sessions;
constexpr auto upper = std::numeric_limits<std::int64_t>::max();
constexpr std::uint64_t second = 1'000'000'000;
QString tr(const char* label) { return QCoreApplication::translate("FrameTraceModel", label); }
QString number(std::uint64_t n) { return QString::number(qulonglong(n)); }
QString keyText(const StreamKey& key) {
    const auto& [process, instance, device, queue] = key.first;
    return QStringList{number(process.first), number(process.second), number(instance), number(device),
                       number(queue), number(key.second)}.join('/');
}
std::optional<StreamKey> parseKey(const QString& text) {
    const auto parts = text.split('/');
    if (parts.size() != 6) return {};
    for (const auto& p : parts) {
        bool ok{};
        if (!p.toULongLong(&ok) || !ok) return {};
    }
    return StreamKey{{{parts[0].toUInt(), parts[1].toULongLong()}, parts[2].toULongLong(),
                      parts[3].toULongLong(), parts[4].toULongLong()}, parts[5].toULongLong()};
}
QVariantMap statsMap(const Statistics& s) {
    QVariantMap m{{"n", qulonglong(s.n)}};
    if (!s.n) return m;
    m.insert("fps", s.fps); m.insert("mean", s.mean); m.insert("median", s.median);
    m.insert("min", s.min); m.insert("max", s.max); m.insert("deviation", s.deviation); m.insert("mad", s.mad);
    for (const auto& [key, val] : {std::pair{"low1", s.low1}, {"low01", s.low01}, {"p95", s.p95},
                                  {"p99", s.p99}, {"p999", s.p999}})
        if (val) m.insert(key, *val);
    QVariantList hist;
    for (auto v : s.histogram) hist.push_back(qulonglong(v));
    m.insert("hist", hist);
    return m;
}
double rel(std::uint64_t t, std::uint64_t origin) { return (double(t) - double(origin)) / second; }
QVariantList streamList(const TraceData& data) {
    QVariantList out;
    ProcessKey previous{};
    for (const auto& s : data.streams) {
        const auto key = keyText(s.key);
        const auto name = QString::fromStdString(s.name);
        const auto& [process, instance, device, queue] = s.key.first;
        const auto summary = tr("PID %1 · Dispositivo %2 · Fila %3 · Swapchain %4")
                                 .arg(process.first).arg(device).arg(queue).arg(s.key.second);
        out.push_back(QVariantMap{{"key", key}, {"name", name}, {"label", name}, {"summary", summary},
            {"identity", key}, {"pid", process.first}, {"startTime", qulonglong(process.second)},
            {"instance", qulonglong(instance)}, {"device", qulonglong(device)},
            {"queue", qulonglong(queue)}, {"swapchain", qulonglong(s.key.second)},
            {"group", previous != process ? name : QString()},
            {"firstNs", qulonglong(s.first)}, {"lastNs", qulonglong(s.last)},
            {"count", qulonglong(s.count)}, {"last", rel(s.last, data.origin ? data.origin : s.first)},
            {"coverage", s.last > s.first ? double(s.covered)/(s.last-s.first) : 0.},
            {"state", s.ended ? tr("Encerrado") : s.inactive ? tr("Inativo") : tr("Observado")}});
        previous = process;
    }
    return out;
}
QString quote(const QString& raw) {
    QString s = raw;
    return "'" + s.replace("'", "'\\''") + "'";
}
struct Bounds { std::uint64_t from{}, to{}; };
Bounds bounds(std::uint64_t origin, std::uint64_t first, std::uint64_t last, int seconds,
              bool follow, double a, double b) {
    const auto safe = [&](double t) { return origin + std::uint64_t(std::clamp(t, 0., 1e8) * second); };
    if (!last || first > last) return {};
    if (!follow) {
        const auto from = std::clamp(safe(a), first, last);
        return {from, std::clamp(safe(b), from + 1, last + 1)};
    }
    const auto width = std::uint64_t(seconds) * second;
    return {width && last - first > width ? last - width : first, last + 1};
}

QVariantMap render(const TraceData& data, const StreamKey& key, Bounds span, double cursor,
                   const std::vector<Registry::Series::Bucket>& envelope = {}) {
    if (span.from >= span.to) return {};
    const auto& s = data.series;
    const auto origin = data.origin;
    std::vector<std::uint64_t> intervals;
    std::uint64_t covered{}, count{}, boundaries{};
    const Registry::Series::Point* closestPoint{};
    const auto inspect_ns = double(origin) + cursor * second;
    for (const auto& p : s.recent) {
        if (p.end < span.from || p.end >= span.to) continue;
        ++count;
        boundaries += p.boundary;
        if (p.interval && p.end - p.interval >= span.from) {
            covered += p.interval; intervals.push_back(p.interval);
        }
        if (cursor >= 0 && (!closestPoint ||
            std::abs(double(p.end) - inspect_ns) < std::abs(double(closestPoint->end) - inspect_ns)))
            closestPoint = &p;
    }
    if (data.inspected) closestPoint = &*data.inspected;
    const auto buckets = envelope.empty() ? s.envelope(span.from, span.to, 760) : envelope;
    QVariantList plot, events;
    double peak{};
    for (const auto& b : buckets) {
        if (!b.count) continue;
        plot.push_back(QVariantList{rel(b.min_end, origin), b.min_ns / 1e6,
                                    rel(b.max_end, origin), b.max_ns / 1e6});
        peak = std::max(peak, b.max_ns / 1e6);
    }
    std::size_t eventCount{};
    for (auto it = data.events.rbegin(); it != data.events.rend(); ++it) {
        const auto& e = *it;
        if (e.start >= span.to || e.end < span.from) continue;
        if (e.kind == FrameEvent::spike || e.kind == FrameEvent::slow_sequence || e.kind == FrameEvent::sustained)
            ++eventCount;
        if (events.size() == 160) continue;
        events.push_back(QVariantMap{{"kind", int(e.kind)}, {"start", rel(e.start, origin)},
            {"duration", (e.end - e.start) / 1e6}, {"peak", e.peak_ms}, {"n", e.intervals},
            {"threshold", e.threshold_ms}, {"median", e.reference_ms}, {"mad", e.mad_ms},
            {"id", QString::number(qulonglong(e.start)) + ":" + QString::number(int(e.kind))},
            {"severity", e.threshold_ms > 0 ? e.peak_ms/e.threshold_ms : 0.}});
    }
    QVariantMap inspect;
    if (cursor >= 0) {
        const db::FrameObservation* best{};
        unsigned index{};
        for (const auto& f : data.observations) {
            if (f.call.enter_ns < span.from || f.call.enter_ns >= span.to) continue;
            for (unsigned i = 0; i < f.call.target_count; ++i) {
                if (f.call.targets[i].swapchain == key.second && (!best ||
                    std::abs(double(f.call.enter_ns) - inspect_ns) < std::abs(double(best->call.enter_ns) - inspect_ns))) {
                    best = &f; index = i;
                }
            }
        }
        if (closestPoint) {
            inspect = {{"time", rel(closestPoint->end, origin)}, {"boundary", closestPoint->boundary}};
            if (closestPoint->interval) inspect.insert("interval", closestPoint->interval/1e6);
        }
        if (best) {
            const auto& p = best->call;
            if (!closestPoint || p.enter_ns == closestPoint->end) {
                inspect.insert("time", rel(p.enter_ns, origin));
                inspect.insert("seq", number(p.sequence)); inspect.insert("queue", number(p.queue));
                inspect.insert("swapchain", number(key.second)); inspect.insert("image", p.targets[index].image);
                inspect.insert("result", p.result);
                if ((p.flags & individual_results) || (p.target_count == 1 && !(p.flags & truncated)))
                    inspect.insert("targetResult", p.targets[index].result);
                inspect.insert("flags", p.flags); inspect.insert("quality", best->quality);
                inspect.insert("duration", (p.return_ns - p.enter_ns) / 1e6);
                inspect.insert("latency", (best->received_ns - p.return_ns) / 1e6);
            }
        }
    }
    return {{"from", rel(span.from, origin)}, {"to", rel(span.to, origin)}, {"plot", plot},
        {"peak", peak}, {"stats", statsMap(summarize(std::move(intervals)))}, {"events", events},
        {"eventCount", qulonglong(eventCount)}, {"inspect", inspect}, {"windowCount", qulonglong(count)},
        {"boundaries", qulonglong(boundaries)}, {"coverage", std::min(1., double(covered)/(span.to-span.from))},
        {"limited", s.removed_through && s.removed_through >= span.from}, {"eventLimited", data.limited || eventCount > 160}};
}
}

constexpr const char* kInvMetrics[] = {
    "cpu.utilization", "gpu.utilization", "cpu.frequency", "gpu.clock.sclk",
    "memory.used_ratio", "vram.used_ratio", "memory.used_bytes", "vram.used_bytes",
    "cpu.temperature.package", "gpu.temperature", "gpu.power", "cpu.energy.package_watts",
    "storage.read_bytes_per_s", "storage.write_bytes_per_s", "gtt.used_ratio",
    "cpu.pressure.some.avg10", "memory.pressure.some.avg10", "storage.pressure.some.avg10"};

QString metricUnit(std::string_view id) {
    if (id.find("temperature") != std::string_view::npos) return QStringLiteral("°C");
    if (id.find("power") != std::string_view::npos || id.find("watts") != std::string_view::npos)
        return QStringLiteral("W");
    if (id.find("frequency") != std::string_view::npos || id.find("clock") != std::string_view::npos)
        return QStringLiteral("MHz");
    if (id.find("per_s") != std::string_view::npos) return QStringLiteral("B/s");
    if (id.find("bytes") != std::string_view::npos) return QStringLiteral("B");
    return QStringLiteral("%");
}

bool isRate(std::string_view id) {
    return id.find("per_s") != std::string_view::npos || id.find("bytes_per") != std::string_view::npos;
}

QVariantMap regionMap(const perflens::frames::RegionStats& r) {
    QVariantMap out{{"n", qulonglong(r.n)}, {"p95Valid", r.p95_valid}, {"complete", r.complete}};
    if (r.n) {
        out.insert("mean", r.mean); out.insert("median", r.median);
        out.insert("min", r.min); out.insert("max", r.max);
    }
    if (r.p95_valid) out.insert("p95", r.p95);
    return out;
}

QVariantMap packInvestigation(const perflens::frames::InvestigationResult& r, const QStringList& visible) {
    QVariantList hypos, evidence, charts, assoc, limits, series;
    for (const auto& h : r.hypotheses) {
        QVariantList met, miss, contrary;
        for (const auto& s : h.met) met.push_back(QString::fromStdString(s));
        for (const auto& s : h.missing) miss.push_back(QString::fromStdString(s));
        for (const auto& s : h.contrary) contrary.push_back(QString::fromStdString(s));
        hypos.push_back(QVariantMap{{"id", QString::fromStdString(h.id)},
            {"title", QString::fromStdString(h.title)}, {"support", QString::fromUtf8(to_string(h.support))},
            {"observation", QString::fromStdString(h.observation)},
            {"interpretation", QString::fromStdString(h.interpretation)},
            {"met", met}, {"missing", miss}, {"contrary", contrary}});
    }
    for (const auto& e : r.evidence) {
        evidence.push_back(QVariantMap{{"id", QString::fromStdString(e.id)},
            {"metric", QString::fromStdString(e.metric)}, {"entity", QString::fromStdString(e.entity)},
            {"reference", e.reference}, {"observed", e.observed}, {"delta", e.delta},
            {"relative", e.relative}, {"n", qulonglong(e.observations)}, {"available", e.available},
            {"favorable", e.favorable}, {"limitation", QString::fromStdString(e.limitation)},
            {"resolutionNs", qlonglong(e.resolution_ns)}});
    }
    for (const auto& c : r.charts) {
        series.push_back(QString::fromStdString(c.id));
        if (!visible.isEmpty() && !visible.contains(QString::fromStdString(c.id))) continue;
        QVariantList values, times;
        for (const auto& p : c.points) {
            if (p.break_before && !values.isEmpty()) {
                values.push_back(QVariant{});
                times.push_back(qlonglong(p.monotonic_ns));
            }
            values.push_back(p.value);
            times.push_back(qlonglong(p.monotonic_ns));
        }
        charts.push_back(QVariantMap{{"id", QString::fromStdString(c.id)},
            {"unit", QString::fromStdString(c.unit)}, {"rate", c.rate},
            {"resolutionNs", qlonglong(c.resolution_ns)},
            {"limitation", QString::fromStdString(c.limitation)}, {"values", values}, {"times", times}});
    }
    QSet<QString> seen;
    for (const auto& id : series) seen.insert(id.toString());
    for (const char* id : kInvMetrics) {
        const auto qid = QString::fromLatin1(id);
        if (seen.contains(qid)) continue;
        series.push_back(qid);
        if (!visible.isEmpty() && !visible.contains(qid)) continue;
        charts.push_back(QVariantMap{{"id", qid}, {"unit", metricUnit(id)}, {"rate", isRate(id)},
            {"resolutionNs", 0}, {"limitation", tr("Não gravado neste recorte")},
            {"values", QVariantList{}}, {"times", QVariantList{}}});
    }
    for (const auto& a : r.associations) {
        assoc.push_back(QVariantMap{{"a", QString::fromStdString(a.metric_a)},
            {"b", QString::fromStdString(a.metric_b)}, {"pearson", a.pearson}, {"spearman", a.spearman},
            {"pairs", qulonglong(a.pairs)}, {"valid", a.valid}, {"lag", a.lag_steps},
            {"lagSeconds", a.lag_seconds}, {"coverage", a.coverage},
            {"reason", QString::fromStdString(a.reason)},
            {"limitation", QString::fromStdString(a.limitation)}});
    }
    for (const auto& l : r.limitations) limits.push_back(QString::fromStdString(l));
    QVariantMap process;
    if (r.process) {
        process = {{"pid", r.process->pid}, {"starttime", qulonglong(r.process->starttime)},
                   {"name", QString::fromStdString(r.process->name)}, {"confirmed", r.process->confirmed},
                   {"limitation", QString::fromStdString(r.process->limitation)}};
    }
    return {{"open", true}, {"busy", false}, {"window", r.window_seconds},
            {"eventId", QString::fromStdString(r.event_id)},
            {"stream", QString::fromStdString(r.stream_id)},
            {"session", QString::fromStdString(r.session_id)},
            {"preliminary", r.preliminary}, {"posteriorComplete", r.posterior_complete},
            {"before", regionMap(r.frames_before)}, {"event", regionMap(r.frames_event)},
            {"after", regionMap(r.frames_after)}, {"hypotheses", hypos}, {"evidence", evidence},
            {"charts", charts}, {"associations", assoc}, {"limitations", limits},
            {"process", process}, {"series", series}, {"visible", visible},
            {"domainStart", qlonglong(r.before_start)}, {"domainEnd", qlonglong(r.after_end)},
            {"origin", qulonglong(r.origin_ns)}, {"costMs", r.cost_ms}};
}

FrameTraceModel::FrameTraceModel(SessionController& sessions) : sessions_(sessions) {
    timer_.setInterval(250);
    connect(&timer_, &QTimer::timeout, this, &FrameTraceModel::tick);
}
void FrameTraceModel::setTelemetry(TelemetryController* telemetry) { telemetry_ = telemetry; }
FrameTraceModel::~FrameTraceModel() {
    if (cancelled_) cancelled_->store(true);
    if (invCancel_) invCancel_->store(true);
    if (task_.valid()) task_.wait();
    if (invTask_.valid()) invTask_.wait();
}
QVariantMap FrameTraceModel::launcher() const {
    const QString path = QCoreApplication::applicationDirPath() + "/perflens-run";
    QVariantMap out{{"path", path}, {"available", QFileInfo(path).isExecutable()},
                    {"relaunch", "PERFLENS_FRAME_CAPTURE=1 " + quote(QCoreApplication::applicationFilePath())}};
    const auto error = sessions_.frameCaptureError();
    if (!error.isEmpty()) out.insert("error", error);
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    out.insert("supported", true);
    if (auto* capture = sessions_.frameCapture()) {
        const auto socket = QString::fromStdString(capture->socket_path());
        out.insert("socket", socket);
        const auto run = QStandardPaths::findExecutable("perflens-run");
        const auto launcher = run.isEmpty() ? path : run;
        out.insert("launcher", launcher);
        out.insert("stable", !run.isEmpty());
        if (QFileInfo(launcher).isExecutable()) {
            out.insert("native", quote(launcher) + " '/caminho/do/aplicativo'");
            out.insert("steam", quote(launcher) + " %command%");
            if (!QStandardPaths::findExecutable("gamemoderun").isEmpty())
                out.insert("gameMode", quote(launcher) + " gamemoderun %command%");
        }
    }
#endif
    return out;
}
void FrameTraceModel::copy(const QString& value) {
    if (!value.isEmpty()) QGuiApplication::clipboard()->setText(value);
}
void FrameTraceModel::invalidate(bool clear) {
    if (cancelled_) cancelled_->store(true);
    exact_ = false;
    pending_ = active_;
    if (clear) view_.clear();
    if (active_ && !task_.valid()) submit();
    emit changed();
}
void FrameTraceModel::setActive(bool on) {
    if (active_ == on) return;
    active_ = on;
    if (on) timer_.start(); else timer_.stop();
    invalidate(!on);
}
void FrameTraceModel::setSource(const QString& id) {
    if (source_ == id) return;
    source_ = id; selected_.clear(); streams_.clear(); following_ = true; inspect_ = -1;
    emit streamsChanged(); closeInvestigation(); invalidate(true);
}
void FrameTraceModel::select(const QString& key) {
    if (selected_ == key || !parseKey(key)) return;
    selected_ = key; following_ = true; inspect_ = -1;
    closeInvestigation(); invalidate(true);
}
void FrameTraceModel::navigate(double a, double b) {
    if (!std::isfinite(a) || !std::isfinite(b) || b <= a) return;
    begin_ = a; end_ = b; following_ = false; inspect_ = -1; invalidate(true);
}
void FrameTraceModel::follow(int seconds) {
    if (seconds < 0 || seconds > 60) return;
    seconds_ = seconds; following_ = true; inspect_ = -1; invalidate(true);
}
void FrameTraceModel::inspect(double t) {
    if (!std::isfinite(t)) return;
    inspect_ = t; invalidate(false);
}
void FrameTraceModel::exact() {
    if (!active_ || source_.isEmpty() || selected_.isEmpty()) return;
    if (cancelled_) cancelled_->store(true);
    exact_ = true; pending_ = true;
    if (!task_.valid()) submit();
    emit changed();
}
void FrameTraceModel::setThreshold(double ms) {
    if (!std::isfinite(ms) || ms < 5 || ms > 250 || ms == threshold()) return;
    (source_.isEmpty() ? liveThreshold_ : replayThreshold_) = ms;
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    if (source_.isEmpty())
        if (auto* c = sessions_.frameCapture()) c->set_threshold(ms);
#endif
    invalidate(true);
}
void FrameTraceModel::tick() {
    if (telemetry_ && !telemetry_->uiActive()) return;
    if (task_.valid() && task_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            auto result = task_.get();
            if (!cancelled_->load()) {
                view_ = std::move(result.view);
                if (result.hasStreams) {
                    bool changedKeys = streams_.size() != result.streams.size();
                    for (qsizetype i = 0; !changedKeys && i < streams_.size(); ++i)
                        changedKeys = streams_[i].toMap().value("key") != result.streams[i].toMap().value("key");
                    streams_ = std::move(result.streams);
                    if (!selected_.isEmpty()) {
                        bool keep = false;
                        for (const auto& entry : streams_)
                            keep = keep || entry.toMap().value("key").toString() == selected_;
                        if (!keep) selected_.clear();
                    }
                    if (changedKeys) emit streamsChanged();
                }
                if (!result.selected.isEmpty() && selected_ != result.selected)
                    selected_ = result.selected;
                if (selected_.isEmpty() && streams_.size() == 1) {
                    selected_ = streams_.first().toMap().value("key").toString();
                    pending_ = true;
                }
            }
        } catch (const std::exception&) {
            view_ = {{"state", tr("Falha na consulta")}};
        }
        emit changed();
    }
    if (invTask_.valid() && invTask_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            auto packed = invTask_.get();
            if (!invCancel_ || !invCancel_->load()) {
                investigation_ = std::move(packed);
                emit investigationChanged();
            }
        } catch (const std::exception&) {
            if (!invCancel_ || !invCancel_->load()) {
                investigation_ = {{"open", true}, {"busy", false}, {"error", tr("Investigação indisponível")}};
                emit investigationChanged();
            }
        }
        if (std::exchange(invPending_, false)) runInvestigation();
    }
    bool refreshLive{};
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    refreshLive = source_.isEmpty() && sessions_.frameCapture();
#endif
    if (!task_.valid() && (pending_ || refreshLive)) submit();
}

void FrameTraceModel::submit() {
    pending_ = false;
    const bool exactRequest = std::exchange(exact_, false);
    auto flag = std::make_shared<std::atomic_bool>(false);
    cancelled_ = flag;
    const auto selection = parseKey(selected_);
    const auto source = source_;
    const auto dbPath = sessions_.recorder()->store().db_path();
    const bool demo = sessions_.demonstration() && source.isEmpty();
    const auto captureError = sessions_.frameCaptureError();
    const auto* recorder = sessions_.recorder();
    const auto threshold = this->threshold(), a = begin_, b = end_, cursor = inspect_;
    const auto seconds = seconds_;
    const bool following = following_;
    Bounds extent;
    for (const auto& entry : streams_) {
        const auto m = entry.toMap();
        if (m.value("key").toString() == selected_) {
            extent = {m.value("firstNs").toULongLong(), m.value("lastNs").toULongLong()}; break;
        }
    }
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    auto* capture = sessions_.frameCapture();
#endif
    task_ = std::async(std::launch::async, [=]() -> Result {
        QElapsedTimer latency;
        latency.start();
        const auto recorderState = QString::fromUtf8(db::to_string(recorder->state()));
        const auto writer = recorder->stats();
        Result out;
        TraceData data;
        const auto finish = [&](const QString& state, Bounds range, const QString& phase) {
            out.view.insert("state", state);
            out.view.insert("phase", phase);
            out.view.insert("oldest", rel(range.from, data.origin));
            out.view.insert("latest", rel(range.to, data.origin));
            out.view.insert("received", qulonglong(data.received));
            out.view.insert("datagrams", qulonglong(data.datagrams));
            out.view.insert("invalid", qulonglong(data.invalid));
            out.view.insert("badCred", qulonglong(data.bad_cred));
            out.view.insert("identityMismatch", qulonglong(data.identity_mismatch));
            out.view.insert("identityUnverified", qulonglong(data.identity_unverified));
            out.view.insert("protocolError", qulonglong(data.protocol_error));
            out.view.insert("excluded", qulonglong(data.excluded));
            out.view.insert("missing", qulonglong(data.missing));
            out.view.insert("producerDrops", qulonglong(data.dropped));
            out.view.insert("writerDrops", qulonglong(writer.frames_dropped));
            out.view.insert("persisted", qulonglong(writer.frames_persisted));
            out.view.insert("writer", recorderState);
            out.view.insert("publicationMs", latency.nsecsElapsed() / 1e6);
            out.view.insert("following", following);
            out.view.insert("originNs", qulonglong(data.origin));
        };
        if (source.isEmpty() && !demo) {
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
            if (capture) {
                auto liveKey = selection;
                data = capture->trace(liveKey);
                if (!liveKey && data.streams.size() == 1) {
                    liveKey = data.streams.front().key;
                    data = capture->trace(liveKey);
                    out.selected = keyText(*liveKey);
                }
                out.hasStreams = true; out.streams = streamList(data);
                const bool degraded = data.excluded || writer.frames_dropped || data.missing || data.dropped || data.invalid;
                if (liveKey && data.series.count) {
                    const auto from = data.series.first, to = data.series.last;
                    out.view = render(data, *liveKey, bounds(data.origin, from, to, seconds, following, a, b), cursor);
                    out.view.insert("historyLimited", data.series.count > data.series.recent.size());
                    out.view.insert("streamCount", qulonglong(data.series.count));
                    out.view.insert("streamState", data.series.ended ? tr("Encerrado") :
                        data.series.inactive ? tr("Inativo") : tr("Observado"));
                    finish(degraded ? tr("Captura degradada") : data.series.ended
                        ? tr("Encerrada") : data.series.inactive ? tr("Sem atividade")
                        : tr("Captura"), {from,to},
                        degraded ? "degraded" : data.series.ended ? "ended"
                        : data.series.inactive ? "quiet" : "capture");
                } else {
                    finish(degraded && !data.streams.empty() ? tr("Captura degradada") : data.streams.empty()
                        ? tr("Aguardando aplicação") : tr("Selecione a aplicação"), {},
                        degraded && !data.streams.empty() ? "degraded" : data.streams.empty() ? "waiting" : "select");
                }
                return out;
            }
#endif
            finish(captureError.isEmpty() ? tr("Captura desativada") : tr("Receptor indisponível"), {},
                   captureError.isEmpty() ? "disabled" : "unavailable");
            return out;
        }

        db::SqliteDb sql;
        std::string error;
        std::int64_t lastId{};
        QString state = tr("Demonstração · Interrompida");
        QString phase = "demo";
        if (!demo) {
            if (!sql.open(dbPath, SQLITE_OPEN_READONLY, error)) {
                finish(QString::fromStdString(error), {}, "empty"); return out;
            }
            sqlite3_busy_timeout(sql.get(), 150);
            sqlite3_progress_handler(sql.get(), 2048, [](void* p) {
                return static_cast<std::atomic_bool*>(p)->load() ? 1 : 0;
            }, flag.get());
            {
                db::SqliteStmt st;
                if (!st.prepare(sql.get(), "SELECT s.state,COALESCE(s.interrupt_reason,''),"
                    "COALESCE(o.monotonic_origin_ns,0),(SELECT COALESCE(MAX(id),0) FROM frame_calls WHERE session_id=s.id)"
                    " FROM sessions s LEFT JOIN frame_origins o ON o.session_id=s.id WHERE s.id=?", error)) {
                    finish(tr("Sem dados de frames"), {}, "empty"); return out;
                }
                st.bind_text(1, source.toStdString());
                if (st.step() != SQLITE_ROW || !(lastId = st.column_int64(3))) {
                    finish(tr("Sem dados de frames"), {}, "empty"); return out;
                }
                data.origin = st.column_int64(2);
                const auto status = st.column_text(0);
                if (status == "interrupted") {
                    state = tr("Reprodução · Interrompida"); phase = "replay_interrupted";
                } else if (status == "recording" || status == "paused") {
                    state = tr("Reprodução"); phase = "replay_open";
                } else if (status != "completed" || !st.column_text(1).empty()) {
                    state = tr("Reprodução · Incompleta"); phase = "replay_incomplete";
                } else {
                    state = tr("Reprodução"); phase = "replay";
                }
            }
        } else {
            data.origin = second;
        }
        auto active = selection;
        const auto scan = [&](Bounds range, bool scoped, auto emitObservation) {
            if (demo) {
                for (unsigned stream = 1; stream <= 2; ++stream) {
                    if (scoped && active->second != stream) continue;
                    auto ts = second;
                    for (unsigned i = 1; i <= 36'000 && ts < range.to; ++i) {
                        if (flag->load()) return false;
                        const auto base = stream == 1 ? 16'666'667ull : 14'000'000ull + (i % 71)*64'000ull;
                        const auto phase = i % 600;
                        ts += base + (phase == 97 ? 24'000'000 : phase >= 400 && phase < 420 ? 30'000'000 : 0);
                        if (i % 3000 == 2000) ts += 1'300'000'000;
                        if (ts < range.from || ts >= range.to || phase == 222) continue;
                        Present call;
                        call.pid = stream; call.process_start = stream; call.instance = call.device = call.queue = 1;
                        call.sequence = i; call.enter_ns = ts; call.return_ns = ts + 320'000;
                        call.target_count = 1; call.targets[0] = {stream, i % 3, 0};
                        emitObservation(db::FrameObservation{call, ts + 350'000, 1 + i/3000,
                            phase == 223 ? db::FrameObservation::source_gap : 0u});
                    }
                }
                return true;
            }
            std::optional<db::FrameReplayScope> scope;
            if (scoped) {
                const auto& [p, i, d, q] = active->first;
                scope = db::FrameReplayScope{p.first, p.second, i, d, q};
            }
            std::int64_t pos{};
            while (!flag->load()) {
                const auto page = db::SessionStore::read_frames(sql.get(), source.toStdString(), pos, lastId,
                    range.from, range.to, 1024, error, scope);
                if (!error.empty()) return false;
                for (const auto& row : page) { pos = row.cursor; emitObservation(row.observation); }
                if (page.size() < 1024) return true;
            }
            return false;
        };
        Bounds spanExtent = extent;
        if (!active || !spanExtent.to) {
            struct Summary { TraceStream stream; std::uint64_t seq{}; };
            std::map<StreamKey, Summary> found;
            Registry continuity(false);
            if (!scan({0, upper}, false, [&](const auto& f) {
                const auto& p = f.call;
                ++data.received;
                const auto q = queue_key(p);
                for (unsigned i = 0; i < p.target_count; ++i) {
                    const auto target = p.targets[i].swapchain;
                    if (!target) continue;
                    const StreamKey key{q, target};
                    if (!found.contains(key) && found.size() == Registry::max_series) { ++data.excluded; continue; }
                    auto& s = found[key];
                    if (s.seq == p.sequence) continue;
                    s.seq = p.sequence;
                    auto& stream = s.stream;
                    if (!stream.count) {
                        stream.key = key; stream.first = p.enter_ns;
                        stream.name = (demo ? tr("Demo %1") : tr("Processo %1")).arg(std::get<0>(q).first).toStdString();
                    }
                    stream.last = std::max(stream.last, p.enter_ns);
                    ++stream.count;
                    stream.covered += continuity.observe(p, 0, f.recording_epoch, f.quality & db::FrameObservation::source_gap,
                        !(f.quality & db::FrameObservation::clock_regression), target);
                }
            })) {
                finish(QString::fromStdString(error), {}, "empty"); return out;
            }
            for (const auto& [key, s] : found) data.streams.push_back(s.stream);
            out.hasStreams = true; out.streams = streamList(data);
            if (!active && !found.empty() && (demo || found.size() == 1))
                active = found.begin()->first;
            if (active) {
                if (const auto it = found.find(*active); it != found.end()) {
                    spanExtent = {it->second.stream.first, it->second.stream.last};
                    out.selected = keyText(*active);
                }
            }
            if (!active || !spanExtent.to) {
                finish(found.empty() ? tr("Sem dados de frames") : state, {},
                       found.empty() ? "empty" : "select");
                return out;
            }
            data.received = 0;
        }
        if (!data.origin) data.origin = spanExtent.from;
        const auto span = bounds(data.origin, spanExtent.from, spanExtent.to, seconds, following, a, b);
        const auto pass = [&](Registry& registry, auto accept) {
            std::uint64_t prev{};
            return scan(span, true, [&](const auto& f) {
                const auto& p = f.call;
                const auto lost = prev && p.sequence > prev && (f.quality & db::FrameObservation::source_gap)
                    ? p.sequence - prev - 1 : 0;
                prev = p.sequence;
                const auto ns = registry.observe(p, 0, f.recording_epoch,
                    f.quality & db::FrameObservation::source_gap,
                    !(f.quality & db::FrameObservation::clock_regression), active->second);
                accept(f, ns, lost);
            });
        };
        Registry registry;
        registry.set_threshold(threshold);
        std::vector<Registry::Series::Bucket> envelope(760);
        const auto width = std::max<std::uint64_t>(1, (span.to - span.from + envelope.size()-1)/envelope.size());
        std::uint64_t sumIntervals{}, nIntervals{};
        if (!pass(registry, [&](const db::FrameObservation& f, auto ns, auto lost) {
            ++data.received; data.missing += lost;
            data.invalid += bool(f.quality & db::FrameObservation::clock_regression);
            data.dropped = std::max(data.dropped, f.call.dropped);
            if (cursor >= 0 && std::any_of(f.call.targets.begin(), f.call.targets.begin()+f.call.target_count,
                    [&](const Target& t) { return t.swapchain == active->second; })) {
                const auto dist = [&](const auto& o) { return std::abs(rel(o.call.enter_ns,data.origin)-cursor); };
                if (data.observations.empty() || dist(f) < dist(data.observations[0])) {
                    if (data.observations.empty()) data.observations.push_back(f); else data.observations[0] = f;
                    const auto found = registry.series.find(*active);
                    if (found != registry.series.end() && !found->second.recent.empty())
                        data.inspected = found->second.recent.back();
                }
            }
            if (ns) {
                ++nIntervals; sumIntervals += ns;
                auto& v = envelope[(f.call.enter_ns-span.from)/width];
                if (!v.count || ns < v.min_ns) { v.min_ns = ns; v.min_end = f.call.enter_ns; }
                if (!v.count || ns > v.max_ns) { v.max_ns = ns; v.max_end = f.call.enter_ns; }
                ++v.count;
            }
        })) { finish(QString::fromStdString(error), {}, "empty"); return out; }
        registry.finish();
        auto it = registry.series.find(*active);
        if (it != registry.series.end()) data.series = std::move(it->second);
        for (const auto& e : registry.events) data.events.push_back(e.details);
        data.limited = registry.events_discarded != 0;
        out.view = render(data, *active, span, cursor, envelope);
        if (!demo) {
            std::string markerError;
            db::SqliteStmt markers;
            if (markers.prepare(sql.get(), "SELECT rel_ns,title FROM session_markers "
                    "WHERE session_id=? AND rel_ns>=? AND rel_ns<? ORDER BY rel_ns DESC LIMIT 161", markerError)) {
                markers.bind_text(1, source.toStdString());
                markers.bind_int64(2, std::int64_t(span.from) - std::int64_t(data.origin));
                markers.bind_int64(3, std::int64_t(span.to) - std::int64_t(data.origin));
                auto events = out.view.value("events").toList();
                while (markers.step() == SQLITE_ROW && !flag->load()) {
                    if (events.size() == 160) { out.view.insert("eventLimited", true); break; }
                    events.push_back(QVariantMap{{"kind", 10}, {"start", markers.column_int64(0)/double(second)},
                        {"duration", 0}, {"n", 0}, {"title", QString::fromStdString(markers.column_text(1))}});
                }
                std::stable_sort(events.begin(), events.end(), [](const auto& a, const auto& b) {
                    return a.toMap().value("start").toDouble() > b.toMap().value("start").toDouble();
                });
                out.view.insert("events", events);
            }
        }
        out.view.insert("coverage", span.to > span.from ? double(sumIntervals)/(span.to-span.from) : 0.);
        out.view.insert("validCount", qulonglong(nIntervals));
        out.view.insert("streamCount", qulonglong(data.series.count));
        if (exactRequest && !demo) {
            const auto stats = exact_statistics([&](auto emitInterval) {
                Registry scanRegistry(false);
                return pass(scanRegistry, [&](const auto&, auto ns, auto) { if (ns) emitInterval(ns); });
            });
            if (stats) { out.view.insert("stats", statsMap(*stats)); out.view.insert("exact", true); }
            else if (!flag->load()) out.view.insert("exactError", tr("Cálculo exato indisponível"));
        }
        finish(state, spanExtent, phase);
        return out;
    });
    emit changed();
}

void FrameTraceModel::closeInvestigation() {
    if (invCancel_) invCancel_->store(true);
    invPending_ = false;
    investigation_ = {};
    emit investigationChanged();
}

void FrameTraceModel::investigate(double start, double durationMs, int kind, int windowSeconds) {
    if (!std::isfinite(start) || start < 0 || !std::isfinite(durationMs) || durationMs < 0) return;
    const auto origin = view_.value("originNs").toULongLong();
    if (origin > std::uint64_t(upper) || start * second + durationMs * 1e6 + 60. * second >= double(upper - origin))
        return;
    invStart_ = start;
    invDuration_ = std::max(0.0, durationMs);
    invKind_ = kind;
    invWindow_ = perflens::frames::clamp_window(windowSeconds ? windowSeconds : invWindow_);
    investigation_ = {{"open", true}, {"busy", true}, {"window", invWindow_}};
    emit investigationChanged();
    runInvestigation();
}

void FrameTraceModel::setInvestigationWindow(int windowSeconds) {
    invWindow_ = perflens::frames::clamp_window(windowSeconds);
    if (investigation_.value("open").toBool()) runInvestigation();
}

void FrameTraceModel::toggleInvestigationSeries(const QString& id) {
    if (id.isEmpty()) return;
    const auto i = invSeries_.indexOf(id);
    if (i >= 0) invSeries_.removeAt(i);
    else invSeries_.push_back(id);
    if (investigation_.value("open").toBool()) runInvestigation();
}

void FrameTraceModel::runInvestigation() {
    if (invCancel_) invCancel_->store(true);
    if (invTask_.valid()) {
        invPending_ = true;
        return;
    }
    auto flag = std::make_shared<std::atomic_bool>(false);
    invCancel_ = flag;
    const auto selection = parseKey(selected_);
    if (!selection) { closeInvestigation(); return; }
    const auto source = source_;
    const auto dbPath = sessions_.recorder()->store().db_path();
    const bool demo = sessions_.demonstration() && source.isEmpty();
    const auto window = invWindow_;
    const auto startRel = invStart_;
    const auto durationMs = invDuration_;
    const auto kind = invKind_;
    const auto visible = invSeries_;
    const auto originHint = view_.value("originNs").toULongLong();
    const auto streamKey = selected_;
    std::uint64_t lastPresentation{};
    for (const auto& entry : streams_) {
        const auto stream = entry.toMap();
        if (stream.value("key").toString() == streamKey) {
            lastPresentation = stream.value("lastNs").toULongLong();
            break;
        }
    }
    std::vector<perflens::frames::MetricBand> live;
    std::vector<perflens::core::ProcessRecord> procs;
    const auto originNs = static_cast<std::int64_t>(originHint);
    if (!demo && source.isEmpty() && telemetry_) {
        const auto radius = std::int64_t(window) * std::int64_t(second);
        const auto event = originNs + std::int64_t(startRel * second);
        const auto end = event + std::int64_t(std::max(1., durationMs) * 1e6) + radius;
        for (const char* id : kInvMetrics) {
            perflens::frames::MetricBand band;
            band.id = id;
            band.rate = isRate(id);
            band.unit = metricUnit(id).toStdString();
            band.points = telemetry_->copyHistory(id, event - radius, end);
            if (!band.points.empty()) live.push_back(std::move(band));
        }
        procs = telemetry_->copyProcesses();
    }
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    auto* capture = sessions_.frameCapture();
#endif
    invTask_ = std::async(std::launch::async, [=]() -> QVariantMap {
        using namespace perflens::frames;
        if (flag->load()) return {};
        InvestigationQuery q;
        q.session_id = source.isEmpty() ? (demo ? "demo" : "live") : source.toStdString();
        q.stream_id = streamKey.toStdString();
        q.window_seconds = window;
        q.origin_ns = static_cast<std::int64_t>(originHint);
        q.event.kind = FrameEvent::Kind(std::clamp(kind, 0, 9));
        q.event.start = originHint + std::uint64_t(std::max(0.0, startRel) * second);
        q.event.end = q.event.start + std::uint64_t(std::max(1.0, durationMs) * 1e6);
        q.event_id = std::to_string(q.event.start) + ":" + std::to_string(kind);
        const auto W = std::int64_t(window) * std::int64_t(second);
        const Bounds range{q.event.start > std::uint64_t(W) ? q.event.start - std::uint64_t(W) : 0,
                           q.event.end + std::uint64_t(W)};
        if (demo) {
            auto ts = second;
            for (unsigned i = 1; i <= 36'000 && ts < range.to; ++i) {
                if (flag->load()) return {};
                const auto base = selection->second == 2 ? 14'000'000ull + (i % 71)*64'000ull : 16'666'667ull;
                const auto phase = i % 600;
                ts += base + (phase == 97 ? 24'000'000 : phase >= 400 && phase < 420 ? 30'000'000 : 0);
                if (i % 3000 == 2000) ts += 1'300'000'000;
                if (ts < range.from || ts >= range.to || phase == 222) continue;
                FrameInterval iv;
                iv.end_ns = ts;
                iv.interval_ns = base + (phase == 97 ? 24'000'000 : phase >= 400 && phase < 420 ? 30'000'000 : 0);
                iv.boundary = i % 3000 == 2000;
                q.frames.push_back(iv);
            }
            if (!q.origin_ns) q.origin_ns = std::int64_t(second);
            attach_demo_metrics(q, demo_scene_for(kind, q.event.start));
        } else if (source.isEmpty()) {
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
            if (capture) {
                auto key = selection;
                auto data = capture->trace(key);
                for (const auto& p : data.series.recent) {
                    if (p.end < range.from || p.end >= range.to) continue;
                    FrameInterval iv;
                    iv.end_ns = p.end;
                    iv.interval_ns = p.interval;
                    iv.failed = p.failed;
                    iv.boundary = p.boundary;
                    q.frames.push_back(iv);
                }
            }
#endif
            q.metrics = live;
            const auto process = std::get<0>(selection->first);
            for (const auto& p : procs) {
                if (static_cast<std::uint32_t>(p.pid) == process.first && p.starttime == process.second) {
                    q.process = ProcessMatch{static_cast<std::uint32_t>(p.pid), p.starttime, p.name, true, {}};
                    break;
                }
            }
            if (!q.process) {
                q.process = ProcessMatch{process.first, process.second, {}, false,
                    "PID+starttime sem correspondência no host (namespace/Proton possível)."};
            }
        } else {
            db::SqliteDb sql;
            std::string error;
            if (!sql.open(dbPath, SQLITE_OPEN_READONLY, error)) {
                return {{"open", true}, {"busy", false}, {"error", QString::fromStdString(error)}};
            }
            sqlite3_busy_timeout(sql.get(), 150);
            sqlite3_progress_handler(sql.get(), 2048, [](void* p) {
                return static_cast<std::atomic_bool*>(p)->load() ? 1 : 0;
            }, flag.get());
            const auto& [proc, inst, dev, queue] = selection->first;
            db::FrameReplayScope scope{proc.first, proc.second, inst, dev, queue};
            std::int64_t pos{}, lastId = std::numeric_limits<std::int64_t>::max();
            Registry continuity;
            while (!flag->load()) {
                const auto page = db::SessionStore::read_frames(sql.get(), source.toStdString(), pos, lastId,
                    std::int64_t(range.from), std::int64_t(range.to), 1024, error, scope);
                if (!error.empty()) return {{"open", true}, {"busy", false}, {"error", QString::fromStdString(error)}};
                for (const auto& row : page) {
                    pos = row.cursor;
                    const auto& f = row.observation;
                    const bool missing = f.quality & db::FrameObservation::source_gap;
                    q.capture_loss |= missing;
                    continuity.observe(f.call, 0, f.recording_epoch, missing,
                        !(f.quality & db::FrameObservation::clock_regression), selection->second);
                }
                if (page.size() < 1024) break;
            }
            if (flag->load()) return {};
            if (auto it = continuity.series.find(*selection); it != continuity.series.end()) {
                q.capture_loss |= it->second.removed_through != 0;
                for (const auto& p : it->second.recent) {
                    FrameInterval iv;
                    iv.end_ns = p.end;
                    iv.interval_ns = p.interval;
                    iv.failed = p.failed || p.invalid_time;
                    iv.boundary = p.boundary;
                    q.frames.push_back(iv);
                }
            }
            db::SqliteStmt samples;
            if (!samples.prepare(sql.get(),
                    "SELECT s.rel_ns,s.value,s.status,s.freshness,m.unit FROM metric_samples s "
                    "JOIN session_metrics m ON m.id=s.metric_row AND m.session_id=s.session_id "
                    "WHERE s.session_id=? AND m.metric_id=? AND s.rel_ns>=? AND s.rel_ns<? ORDER BY s.rel_ns",
                    error)) return {{"open", true}, {"busy", false}, {"error", QString::fromStdString(error)}};
            for (const char* id : kInvMetrics) {
                samples.reset();
                samples.bind_text(1, q.session_id);
                samples.bind_text(2, id);
                samples.bind_int64(3, std::max<std::int64_t>(0, std::int64_t(range.from) - originNs));
                samples.bind_int64(4, std::int64_t(range.to) - originNs);
                MetricBand band;
                band.id = id;
                band.rate = isRate(id);
                bool gap = false;
                int rc;
                while ((rc = samples.step()) == SQLITE_ROW) {
                    if (flag->load()) return {};
                    if (samples.column_text(3) == "reused") continue;
                    if (samples.column_null(1) || samples.column_text(2) != "available"
                        || samples.column_text(3) != "fresh" || !std::isfinite(samples.column_double(1))) {
                        gap = true;
                        continue;
                    }
                    if (band.points.size() >= perflens::core::SeriesHistory::max_points)
                        return {{"open", true}, {"busy", false}, {"error", tr("Intervalo de investigação muito longo")}};
                    if (band.points.empty()) band.unit = samples.column_text(4);
                    band.points.push_back({originNs + samples.column_int64(0), samples.column_double(1), gap});
                    gap = false;
                }
                if (rc != SQLITE_DONE) return {{"open", true}, {"busy", false}, {"error", tr("Falha ao ler as métricas")}};
                if (!band.points.empty()) q.metrics.push_back(std::move(band));
            }
        }
        // The query ends before range.to; the stream extent establishes whether it has elapsed.
        q.future_complete = q.future_complete && lastPresentation >= range.to;
        const auto clocks = perflens::core::check_clock_domain();
        q.clocks_aligned = clocks.same_domain;
        q.clock_note = clocks.note;
        if (flag->load()) return {};
        auto packed = packInvestigation(perflens::frames::investigate(q), visible);
        packed.insert("scene", demo ? QString::fromStdString(demo_scene_for(kind, q.event.start)) : QString());
        return packed;
    });
}
