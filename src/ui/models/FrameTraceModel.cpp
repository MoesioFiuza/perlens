#include "FrameTraceModel.hpp"
#include "SessionController.hpp"
#include "frames/ExactAnalytics.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>
#include <cmath>
#include <limits>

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
        ++eventCount;
        if (events.size() == 160) continue;
        events.push_back(QVariantMap{{"kind", int(e.kind)}, {"start", rel(e.start, origin)},
            {"duration", (e.end - e.start) / 1e6}, {"peak", e.peak_ms}, {"n", e.intervals},
            {"threshold", e.threshold_ms}, {"median", e.reference_ms}, {"mad", e.mad_ms},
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

FrameTraceModel::FrameTraceModel(SessionController& sessions) : sessions_(sessions) {
    timer_.setInterval(250);
    connect(&timer_, &QTimer::timeout, this, &FrameTraceModel::tick);
}
FrameTraceModel::~FrameTraceModel() {
    if (cancelled_) cancelled_->store(true);
    if (task_.valid()) task_.wait();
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
        const auto prefix = "PERFLENS_FRAME_SOCKET=" + quote(socket) + " ";
        out.insert("socket", socket);
        if (QFileInfo(path).isExecutable()) {
            out.insert("native", prefix + quote(path) + " '/caminho/do/aplicativo'");
            out.insert("steam", prefix + quote(path) + " %command%");
            if (!QStandardPaths::findExecutable("gamemoderun").isEmpty())
                out.insert("gameMode", prefix + "gamemoderun " + quote(path) + " %command%");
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
    emit streamsChanged(); invalidate(true);
}
void FrameTraceModel::select(const QString& key) {
    if (selected_ == key || !parseKey(key)) return;
    selected_ = key; following_ = true; inspect_ = -1;
    invalidate(true);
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
            view_ = {{"state", tr("Não foi possível concluir a consulta de frames.")}};
        }
        emit changed();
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
            out.view.insert("invalid", qulonglong(data.invalid));
            out.view.insert("excluded", qulonglong(data.excluded));
            out.view.insert("missing", qulonglong(data.missing));
            out.view.insert("producerDrops", qulonglong(data.dropped));
            out.view.insert("writerDrops", qulonglong(writer.frames_dropped));
            out.view.insert("persisted", qulonglong(writer.frames_persisted));
            out.view.insert("writer", recorderState);
            out.view.insert("publicationMs", latency.nsecsElapsed() / 1e6);
            out.view.insert("following", following);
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
                        ? tr("Encerrada") : data.series.inactive ? tr("Sem chamadas recentes")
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
            finish(captureError.isEmpty() ? tr("Captura desativada") : tr("Receiver indisponível"), {},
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
                    stream.covered += continuity.observe(p, 0, f.recording_epoch, false,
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
