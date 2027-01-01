#include "PerformanceComparisonModel.hpp"

#include "sessions/Sqlite.hpp"
#include "sessions/VisualBucket.hpp"

#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace {
using namespace perflens::sessions;
QString qs(const std::string& s) { return QString::fromStdString(s); }
QVariant num(std::optional<double> x) { return x && std::isfinite(*x) ? QVariant(*x) : QVariant(); }
QString label(int index) { return QString(QChar(u'A' + index)); }
QString safe(QString value) {
    static const QRegularExpression path(QStringLiteral(R"((?:^|[\s=(])(?:[/~]|[a-zA-Z]:[\\/])|file://|(?:^|\s)[A-Z_]{3,}=)"));
    return path.match(value).hasMatch() ? QString() : value;
}
QString displayedHardware(QString value) {
    static const QRegularExpression duplicate(QStringLiteral(R"(^\s*(AMD|Intel|NVIDIA)\s+\1\b)"),
                                              QRegularExpression::CaseInsensitiveOption);
    auto match = duplicate.match(value);
    if (match.hasMatch()) value.replace(match.capturedStart(), match.capturedLength(), match.captured(1));
    return value;
}
QVariant clean(QVariant v) {
    if (v.typeId() == QMetaType::QString) return safe(v.toString());
    if (v.typeId() == QMetaType::QVariantMap) {
        auto m = v.toMap(); for (auto& x : m) x = clean(x); return m;
    }
    if (v.typeId() == QMetaType::QVariantList) {
        auto l = v.toList(); for (auto& x : l) x = clean(x); return l;
    }
    return v;
}
QString csvCell(QString value) {
    if (!value.isEmpty() && QStringLiteral("=+@\t\r").contains(value[0])) value.prepend(u'\'');
    if (value.startsWith(u'-')) {
        bool number = false;
        value.toDouble(&number);
        if (!number) value.prepend(u'\'');
    }
    return u'"' + value.replace(u'"', QStringLiteral("\"\"")) + u'"';
}
}

PerformanceComparisonModel::PerformanceComparisonModel(const SessionStore& store) : store_(store) {
    worker_.setMaxThreadCount(1);
    worker_.setExpiryTimeout(2000);
}

PerformanceComparisonModel::~PerformanceComparisonModel() {
    if (job_) job_->store(true, std::memory_order_relaxed);
    worker_.clear();
    worker_.waitForDone();
}

bool PerformanceComparisonModel::valid(int i) const { return i >= 0 && std::size_t(i) < selection_.size(); }

const PerformanceComparisonModel::Data* PerformanceComparisonModel::data(int i) const {
    if (!valid(i)) return nullptr;
    auto it = cache_.find(selection_[i]);
    return it != cache_.end() ? &it->second : nullptr;
}

QVariantMap PerformanceComparisonModel::choice(const QString& id) const {
    for (const auto& v : catalog_) {
        auto row = v.toMap();
        if (row.value("id") == id) return row;
    }
    return {};
}

void PerformanceComparisonModel::open(const QStringList& ids, const QString& reference,
                                      const QVariantList& catalog, const QString& stream) {
    close();
    catalog_ = catalog;
    for (const auto& id : ids) {
        if (selection_.size() == 6) break;
        if (id == reference && std::ranges::none_of(selection_, [&](const Selection& s) { return s.id == id; }))
            reference_ = int(selection_.size());
        auto chosen = stream;
        if (chosen.isEmpty()) chosen = choice(id).value(QStringLiteral("stream")).toString();
        selection_.push_back({id, chosen, 0, 0});
    }
    request();
}

void PerformanceComparisonModel::close() {
    if (job_) job_->store(true, std::memory_order_relaxed);
    job_.reset();
    worker_.clear();
    cache_.clear();
    selection_.clear();
    catalog_.clear();
    reference_ = 0;
    notice_.clear();
    emit changed();
}

void PerformanceComparisonModel::cancel() {
    if (!job_) return;
    job_->store(true, std::memory_order_relaxed);
    job_.reset();
    worker_.clear();
    notice_ = tr("Análise cancelada.");
    emit changed();
}

void PerformanceComparisonModel::reload() {
    cache_.clear();
    request();
}

void PerformanceComparisonModel::add(const QString& id) {
    if (selection_.size() >= 6 || choice(id).isEmpty()) return;
    selection_.push_back({id, {}, 0, 0});
    request();
}

void PerformanceComparisonModel::remove(int i) {
    if (!valid(i) || selection_.size() <= 2) return;
    selection_.erase(selection_.begin() + i);
    if (reference_ == i) reference_ = 0;
    else if (reference_ > i) --reference_;
    request();
}

void PerformanceComparisonModel::move(int i, int direction) {
    if (!valid(i) || (direction != -1 && direction != 1) || !valid(i + direction)) return;
    const int j = i + direction;
    std::swap(selection_[i], selection_[j]);
    if (reference_ == i) reference_ = j;
    else if (reference_ == j) reference_ = i;
    emit changed();
}

void PerformanceComparisonModel::setReference(int i) {
    if (!valid(i) || reference_ == i) return;
    reference_ = i;
    emit changed();
}

void PerformanceComparisonModel::setTarget(double fps) {
    if (!std::isfinite(fps) || fps < 1 || fps > 10000 || fps == target_) return;
    target_ = fps;
    emit changed();
}

void PerformanceComparisonModel::setRange(int i, int stream, double from, double to, int swapchain) {
    const auto* d = data(i);
    if (!d || !std::isfinite(from) || !std::isfinite(to) || from < 0 || to < 0 || from > 1e8 || to > 1e8
        || (to != 0 && to <= from)) {
        notice_ = tr("Intervalo inválido.");
        emit changed();
        return;
    }
    auto value = selection_[i];
    if (stream >= 0 && std::size_t(stream) < d->streams->size()) {
        const auto& info = (*d->streams)[stream];
        auto base = qs(info.identity).section(u'/', 0, 4);
        const auto& ids = (base == qs(d->side->stream.identity).section(u'/', 0, 4)
                           && !d->side->stream.targets.empty())
            ? d->side->stream.targets : info.targets;
        if (swapchain >= 0 && std::size_t(swapchain) < ids.size())
            base += u'/' + QString::number(qulonglong(ids[swapchain]));
        value.stream = base;
    }
    value.from = std::llround(from * 1e9);
    value.to = std::llround(to * 1e9);
    if (value == selection_[i]) return;
    selection_[i] = std::move(value);
    request();
}

void PerformanceComparisonModel::request() {
    std::erase_if(cache_, [&](const auto& e) {
        return std::ranges::find(selection_, e.first) == selection_.end();
    });
    // Referência, posição e visibilidade nunca agendam leituras.
    if (job_) job_->store(true, std::memory_order_relaxed);
    job_.reset();
    worker_.clear();
    notice_.clear();
    std::vector<Selection> missing;
    for (const auto& item : selection_)
        if (!cache_.contains(item) && std::ranges::find(missing, item) == missing.end()) missing.push_back(item);
    if (missing.empty()) { emit changed(); return; }
    job_ = std::make_shared<std::atomic<bool>>(false);
    const auto token = job_;
    worker_.start([this, token, missing = std::move(missing), retained = cache_]() mutable {
        std::map<QString, std::shared_ptr<const Streams>> known;
        std::map<QString, SessionSummary> snapshots;
        Cache out;
        for (const auto& [k, v] : retained) {
            known.insert_or_assign(k.id, v.streams);
            snapshots.insert_or_assign(k.id, v.side->summary);
            auto canonical = k;
            canonical.stream = qs(v.side->stream.identity);
            out.emplace(canonical, v);
        }
        std::string error;
        SqliteDb db;
        if (!token->load(std::memory_order_relaxed)
            && db.open(store_.db_path(), SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, error)) {
            sqlite3_progress_handler(db.get(), 1024, [](void* p) {
                return static_cast<std::atomic<bool>*>(p)->load(std::memory_order_relaxed) ? 1 : 0;
            }, token.get());
            for (const auto& key : missing) {
                if (token->load(std::memory_order_relaxed)) break;
                auto meta = snapshots.find(key.id);
                if (meta == snapshots.end()) {
                    const auto loaded = store_.get(key.id.toStdString());
                    if (!loaded) { error = "Sessão não encontrada"; break; }
                    meta = snapshots.emplace(key.id, *loaded).first;
                }
                auto& streams = known[key.id];
                if (!streams) streams = std::make_shared<const Streams>(comparison_streams(db.get(), meta->second.id, error));
                if (!error.empty()) break;
                const perflens::sessions::FrameStreamInfo* stream = nullptr;
                std::uint64_t swapchain = 0;
                if (key.stream.isEmpty()) {
                    if (streams->size() > 1) { error = "Escolha o stream"; break; }
                    if (!streams->empty()) stream = &streams->front();
                } else {
                    const auto id = key.stream.section(u'/', 0, 4).toStdString();
                    swapchain = key.stream.section(u'/', 5, 5).toULongLong();
                    auto match = std::ranges::find(*streams, id, &FrameStreamInfo::identity);
                    if (match == streams->end()) { error = "Fluxo não encontrado"; break; }
                    stream = &*match;
                }
                auto canonical = key;
                canonical.stream = stream ? qs(stream->identity) : QString();
                if (swapchain) canonical.stream += u'/' + QString::number(swapchain);
                Data value;
                if (auto same = out.find(canonical); same != out.end()) value = same->second;
                if (!value.side) {
                    FrameScanOptions opts;
                    opts.cancel = token.get();
                    opts.streams = streams.get();
                    opts.explicit_stream = stream != nullptr;
                    auto side = load_frame_side(store_, db.get(), meta->second, stream ? stream->scope : FrameReplayScope{},
                                                swapchain, key.from, key.to, error, opts);
                    if (token->load(std::memory_order_relaxed)) break;
                    if (!error.empty()) break;
                    value = {std::make_shared<const Side>(std::move(side)), streams};
                    out.emplace(canonical, value);
                }
                // Publica cada entrada pronta; cancelar não descarta as anteriores.
                QMetaObject::invokeMethod(this, [this, token, key, value] {
                    if (job_ != token) return;
                    cache_.insert_or_assign(key, value);
                    emit changed();
                }, Qt::QueuedConnection);
            }
        }
        if (token->load(std::memory_order_relaxed)) return;
        QMetaObject::invokeMethod(this, [this, token, error] {
            if (job_ != token) return;
            job_.reset();
            if (!error.empty()) {
                qWarning("Comparação: %s", error.c_str());
                notice_ = tr("Não foi possível analisar todas as sessões.");
            }
            emit changed();
        }, Qt::QueuedConnection);
    });
    emit changed();
}

QVariantList PerformanceComparisonModel::entries() const {
    QVariantList list;
    for (int i = 0; valid(i); ++i) {
        const auto& key = selection_[i];
        auto row = choice(key.id);
        row.insert("label", label(i));
        row.insert("from", key.from / 1e9);
        row.insert("to", key.to / 1e9);
        auto d = data(i);
        row.insert("ready", d != nullptr);
        if (d) {
            const auto& s = *d->side;
            const auto recorded = qs(s.summary.name);
            if (row.value("name").toString().isEmpty() && recorded != QStringLiteral("Sessão"))
                row.insert("name", recorded);
            else if (row.value("name").toString() == QStringLiteral("Sessão"))
                row.insert("name", QString());
            row.insert("observedSeconds", s.observed_ns / 1e9);
            QVariantList streams;
            int current = -1;
            QString previous;
            int queue = 0;
            const auto ended = s.summary.state == "completed" || s.summary.state == "interrupted"
                || s.summary.state == "failed";
            const auto live = s.summary.state == "recording" || s.summary.state == "paused";
            for (const auto& stream : *d->streams) {
                if (qs(stream.identity).section(u'/', 0, 4) == qs(s.stream.identity).section(u'/', 0, 4))
                    current = streams.size();
                const auto process = stream.comm.empty() ? tr("Processo %1").arg(stream.scope.pid)
                                                         : qs(stream.comm);
                const auto group = process != previous;
                if (group) queue = 0;
                ++queue;
                previous = process;
                QVariantList targets;
                int currentTarget = -1;
                const auto selected = s.stream.swapchain;
                const auto& found = (qs(stream.identity).section(u'/', 0, 4)
                    == qs(s.stream.identity).section(u'/', 0, 4) && !s.stream.targets.empty())
                    ? s.stream.targets : stream.targets;
                for (std::size_t t = 0; t < found.size(); ++t) {
                    if (found[t] == selected) currentTarget = int(t);
                    targets.append(QVariantMap{{"id", qulonglong(found[t])},
                                               {"label", tr("Swapchain %1").arg(int(t) + 1)}});
                }
                const auto state = ended ? tr("Encerrado") : live ? tr("Ativo") : tr("Inativo");
                QString name = group ? process : QString();
                if (d->streams->size() > 1)
                    name = name.isEmpty() ? tr("Fila %1").arg(queue) : name + u" · " + tr("Fila %1").arg(queue);
                streams.push_back(QVariantMap{
                    {"label", name.isEmpty() ? process : name},
                    {"group", group ? process : QString()},
                    {"pid", qulonglong(stream.scope.pid)},
                    {"comm", qs(stream.comm)},
                    {"application", qs(stream.declared_app)},
                    {"state", state},
                    {"swapchains", targets},
                    {"swapchainIndex", currentTarget}});
            }
            row.insert("streams", streams);
            row.insert("streamIndex", current);
            row.insert("swapchainIndex", s.stream.swapchain ? [&] {
                for (const auto& stream : *d->streams)
                    if (qs(stream.identity).section(u'/', 0, 4) == qs(s.stream.identity).section(u'/', 0, 4))
                        for (std::size_t t = 0; t < stream.targets.size(); ++t)
                            if (stream.targets[t] == s.stream.swapchain) return int(t);
                return -1;
            }() : -1);
            row.insert("stream", qs(s.stream.identity));
            row.insert("seriesReduced", s.series_reduced);
            row.insert("fg", qs(s.declared.fg));
            row.insert("fgMul", qs(s.declared.fg_mul));
            row.insert("rangeStartNs", qlonglong(s.range_begin_ns));
            row.insert("rangeEndNs", qlonglong(s.range_end_ns));
            row.insert("startedUnix", qlonglong(s.summary.started_unix));
            row.insert("duration", std::max<qint64>(0, s.range_end_ns - s.range_begin_ns) / 1e9);
            row.insert("observedNs", qlonglong(s.observed_ns));
            row.insert("gpuCoveredNs", qlonglong(s.gpu_power.valid_ns));
            row.insert("gpuMatchedNs", qlonglong(s.gpu_power.matched_ns));
            row.insert("gpuMatchedPresentations", qlonglong(s.gpu_power.matched_presentations));
            row.insert("gpuMatchedJoules", num(s.gpu_power.matched_energy_j));
            row.insert("streamTime", s.relative_to_stream);
            const bool active = s.summary.state == "recording" || s.summary.state == "paused" || s.summary.state == "finalizing";
            row.insert("quality", !s.frametime.n ? "unavailable" : s.truncated ? "partial" : "exact");
            row.insert("provisional", active);
            row.insert("telemetryLimited", s.telemetry_limited);
            row.insert("frameLimited", s.truncated);
            row.insert("multiTarget", s.swapchains > 1 && !s.stream.swapchain);
            row.insert("frameIntervals", qlonglong(s.frametime.n));
            for (int j = 0; j < i; ++j) {
                const auto* other = data(j);
                if (other && selection_[j].id == key.id && other->side->stream.identity == s.stream.identity
                    && other->side->range_begin_ns == s.range_begin_ns && other->side->range_end_ns == s.range_end_ns) {
                    row.insert("duplicate", label(j)); break;
                }
            }
        }
        list.append(row);
    }
    return list;
}

QVariantList PerformanceComparisonModel::metrics() const {
    QVariantList list;
    FrameSideStats empty;
    const auto* ref = data(reference_);
    std::vector<std::vector<MetricPair>> columns;
    for (int i = 0; valid(i); ++i) {
        const auto* d = data(i);
        columns.push_back(compare_frame_metrics(ref ? *ref->side : empty, d ? *d->side : empty, target_));
    }
    if (columns.empty()) return list;
    for (std::size_t row = 0; row < columns[0].size(); ++row) {
        const auto& first = columns[0][row];
        QVariantList cells;
        for (auto& column : columns) {
            const auto& m = column[row];
            cells.append(QVariantMap{{"value",num(m.b)},{"delta",num(m.abs_diff)},{"relative",num(m.pct_diff)}});
        }
        list.append(QVariantMap{{"id",qs(first.id)},{"unit",qs(first.unit)},{"cells",cells}});
    }
    return list;
}

QVariantList PerformanceComparisonModel::environment() const {
    using Field = std::pair<QString, bool>;
    std::map<Field, QVariantList> fields;
    for (int i = 0; valid(i); ++i) {
        const auto* d = data(i);
        if (!d) continue;
        auto facts = comparison_facts(*d->side);
        const auto app = choice(selection_[i].id).value("application").toString();
        facts.push_back({"application", app.toStdString(), "associated"});
        for (const auto& f : facts) {
            if (f.key == "protocol" || f.key == "vulkan" || f.key == "perflens") continue;
            static const QStringList declared{"game","api","proton","resolution","internal_resolution","preset",
                "upscaler","quality","fg","fg_mul","optiscaler","optiscaler_ver","rt","vsync","fps_limit","scenario"};
            const bool isDeclared = declared.contains(qs(f.key));
            auto& cells = fields[{qs(f.key),isDeclared}];
            while (cells.size() < qsizetype(selection_.size())) cells.append(QVariant());
            if (!f.value.empty()) {
                auto value = safe(qs(f.value));
                if (f.key == "cpu" || f.key == "gpu") value = displayedHardware(value);
                cells[i] = value;
            }
        }
    }
    QVariantList rows;
    for (const auto& [field, values] : fields) {
        const auto ref = values.value(reference_).toString();
        bool known = false, same = true;
        QVariantList statuses;
        for (const auto& value : values) {
            const auto s = value.toString();
            known |= !s.isEmpty();
            same &= !s.isEmpty() && s == ref;
            statuses.append(s.isEmpty() || ref.isEmpty() ? "unknown" : s == ref ? "corresponding" : "different");
        }
        const auto source = field.first == "application" ? "associated" : field.second ? "declared" : "detected";
        rows.append(QVariantMap{{"id",field.first},{"declared",field.second},{"source",source},{"values",values},
                                 {"statuses",statuses},{"known",known},{"same",same}});
    }
    return rows;
}

QVariantList PerformanceComparisonModel::chart(const QString& kind, bool normalized, int width,
                                              double viewStart, double viewEnd) const {
    auto window_lo = viewStart;
    auto window_hi = viewEnd;
    QVariantList series;
    const auto plot_id = kind == "cpu.power" ? QStringLiteral("cpu.energy.package_watts")
        : kind == "fps.windowed" ? QStringLiteral("frametime.ms") : kind;
    const bool fps = kind == "fps.windowed";
    auto push = [&](QVariantList& points, double t, QVariant v, QVariant lo = {}, QVariant hi = {},
                    QVariant mn = {}, QVariant mx = {}) {
        QVariantMap p{{"t", t}};
        if (v.isValid()) p.insert("v", v);
        if (lo.isValid()) p.insert("lo", lo);
        if (hi.isValid()) p.insert("hi", hi);
        if (mn.isValid()) p.insert("min", mn);
        if (mx.isValid()) p.insert("max", mx);
        points.append(p);
    };
    auto invert = [](double ms) { return ms > 0 && std::isfinite(ms) ? 1000.0 / ms : QVariant(); };
    auto maybe = [&](std::optional<double> v) { return num(v); };
    auto bucket_series = [&](const std::vector<double>& ts, const std::vector<double>& vs,
                            const std::vector<double>& counts, QVariantList& points, double wall_s) {
        if (ts.empty() || ts.size() != vs.size()) return;
        double lo = window_lo, hi = window_hi;
        if (!(hi > lo)) {
            lo = ts.front();
            hi = ts.back();
            if (!(hi > lo)) hi = lo + 1;
        }
        const int bins = std::clamp(width > 0 ? width : 320, 48, 1600);
        const double span = hi - lo;
        const double bin_s = span > 0 ? span / bins : (wall_s > 0 ? wall_s / bins : 0);
        std::size_t in_view = 0;
        for (std::size_t k = 0; k < ts.size(); ++k)
            if (ts[k] >= lo && ts[k] <= hi && std::isfinite(vs[k])) ++in_view;
        const bool detail = in_view <= std::size_t(bins) * 2;
        if (detail) {
            bool gap = false;
            for (std::size_t k = 0; k < ts.size(); ++k) {
                if (ts[k] < lo || ts[k] > hi) continue;
                if (!std::isfinite(vs[k])) { if (!gap) { push(points, ts[k], {}); gap = true; } continue; }
                gap = false;
                push(points, ts[k], fps ? invert(vs[k]) : vs[k]);
            }
            return;
        }
        struct Bin {
            std::vector<double> v;
            double t_last{};
            double n{};
            VisualBucket<double> peaks;
        };
        std::vector<Bin> bins_v;
        bins_v.resize(static_cast<std::size_t>(bins));
        for (std::size_t k = 0; k < ts.size(); ++k) {
            if (!std::isfinite(ts[k]) || ts[k] < lo || ts[k] > hi) continue;
            auto i = std::min(bins - 1, int((ts[k] - lo) / span * bins));
            if (i < 0) i = 0;
            auto& b = bins_v[std::size_t(i)];
            b.peaks.add(ts[k], vs[k]);
            if (!std::isfinite(vs[k])) continue;
            b.v.push_back(vs[k]);
            b.t_last = ts[k];
            b.n += k < counts.size() && counts[k] > 0 ? counts[k] : 1.0;
        }
        bool connected = false;
        for (auto& b : bins_v) {
            if (b.peaks.has_gap()) {
                // A partial FPS window has no reliable presentation count.
                b.peaks.visit([&](double t, std::optional<double> v) {
                    if (fps && v) return;
                    if (v || connected) push(points, t, num(v));
                    connected = v.has_value();
                });
                continue;
            }
            if (b.v.empty()) {
                if (connected) { push(points, lo, {}); connected = false; }
                continue;
            }
            std::sort(b.v.begin(), b.v.end());
            const auto mid = b.v[(b.v.size() - 1) / 2];
            const auto p10 = b.v[(b.v.size() * 10) / 100];
            const auto p90 = b.v[std::min(b.v.size() - 1, (b.v.size() * 90) / 100)];
            if (fps) {
                const auto rate = bin_s > 0 ? b.n / bin_s : QVariant();
                push(points, b.t_last, rate);
            } else {
                const auto vmin = *std::min_element(b.v.begin(), b.v.end());
                const auto vmax = *std::max_element(b.v.begin(), b.v.end());
                push(points, b.t_last, mid, p10, p90, vmin, vmax);
            }
            connected = true;
        }
    };
    for (int i = 0; valid(i); ++i) {
        QVariantList points;
        const auto* d = data(i);
        if (d) {
            const auto& s = *d->side;
            if (kind == "histogram" && s.frametime.n) {
                for (std::size_t k = 0; k < s.frametime.histogram.size(); ++k)
                    push(points, k, 100.0 * s.frametime.histogram[k] / s.frametime.n);
            } else if ((kind == "cdf" || kind == "deviations") && s.distribution) {
                const auto axis = frametime_cdf_axis();
                const double offset = kind == "deviations" ? 1000 / target_ : 0;
                for (std::size_t k = 0; k < s.distribution->cdf.size() && axis[k] < s.frametime.max; ++k)
                    push(points, axis[k] - offset, 100 * s.distribution->cdf[k]);
                if (s.frametime.n) push(points, s.frametime.max - offset, 100.0);
            } else if (kind == "percentiles") {
                const std::optional<double> vs[]{s.frametime.n ? std::optional(s.frametime.median) : std::nullopt,
                    s.frametime.p95, s.frametime.p99, s.frametime.p999};
                for (int k = 0; k < 4; ++k) if (vs[k]) push(points, k, *vs[k]);
            } else if (kind == "events" && s.observed_ns) push(points, 0, s.events_per_min);
            else if (kind == "efficiency" && s.gpu_power.presents_per_j && s.gpu_power.matched_ns > 0) {
                push(points, s.gpu_power.matched_presentations * 1e9 / s.gpu_power.matched_ns, *s.gpu_power.presents_per_j);
            }             else if ((kind == "frametime.ms" || fps) && (!s.series_t_s.empty() || !s.fps_t_s.empty())) {
                const bool rate = fps && !s.fps_t_s.empty();
                const auto& src_t = rate ? s.fps_t_s : s.series_t_s;
                const auto src_v = rate ? std::vector<double>(s.fps_t_s.size(), 1.0) : s.series_ft_ms;
                const auto& src_n = rate ? s.fps_n : s.series_n;
                if (normalized) {
                    std::vector<double> scaled;
                    scaled.reserve(src_t.size());
                    const auto origin = s.range_begin_ns / 1e9;
                    const auto span = (s.range_end_ns - s.range_begin_ns) / 1e9;
                    for (auto t : src_t) scaled.push_back(span > 0 ? 100.0 * (t - origin) / span : 0);
                    const auto saved_lo = window_lo, saved_hi = window_hi;
                    if (!(window_hi > window_lo)) { window_lo = 0; window_hi = 100; }
                    const auto wall = (s.range_end_ns - s.range_begin_ns) / 1e9;
                    bucket_series(scaled, src_v, src_n, points, wall);
                    window_lo = saved_lo; window_hi = saved_hi;
                } else {
                    std::vector<double> shifted;
                    shifted.reserve(src_t.size());
                    const auto origin = s.range_begin_ns / 1e9;
                    for (auto t : src_t) shifted.push_back(t - origin);
                    bucket_series(shifted, src_v, src_n, points,
                                  window_hi > window_lo ? window_hi - window_lo
                                                        : (s.range_end_ns - s.range_begin_ns) / 1e9);
                }
            } else if (auto it = s.plots.find(plot_id.toStdString()); it != s.plots.end()) {
                const auto span = s.range_end_ns - s.range_begin_ns;
                if (!(normalized && s.relative_to_stream && plot_id != "frametime.ms"))
                    for (const auto& p : it->second)
                        push(points, normalized && span > 0 ? 100.0 * (p.time_ns - s.range_begin_ns) / span
                                                            : (p.time_ns - s.range_begin_ns) / 1e9,
                             maybe(p.value), maybe(p.lo), maybe(p.hi), maybe(p.min), maybe(p.max));
            }
        }
        series.append(QVariantMap{{"label",label(i)},{"points",points}});
    }
    return series;
}

bool PerformanceComparisonModel::exportTo(const QUrl& file, bool csv) {
    if (selection_.size() < 2 || busy() || !file.isLocalFile()) return false;
    auto sessions = entries();
    for (auto& v : sessions) {
        auto row = v.toMap();
        if (!row.value("ready").toBool()) {
            notice_ = tr("Conclua a análise antes de exportar."); emit changed(); return false;
        }
        row.remove("streams");
        row.remove("streamIndex");
        row.remove("ready");
        row.remove("choice");
        v = clean(row);
    }
    const auto table = metrics(), env = environment();
    QVariantList limitations{QStringLiteral("Observacional; não estabelece causalidade ou significância."),
        QStringLiteral("Cobertura e exatidão são independentes; consulte a qualidade de cada entrada."),
        QStringLiteral("Potência da GPU e do pacote CPU não são somadas; eficiência usa apenas intervalos comuns válidos."),
        QStringLiteral("Cada observação é um Present. A captura não distingue frames gerados dos renderizados.")};
    auto fg_on = [](QString v) {
        v = v.trimmed().toLower();
        return !v.isEmpty() && v != "off" && v != "0" && v != "no" && v != "false" && v != "desligado";
    };
    bool fg = false, mixed = false;
    QString previous;
    for (const auto& v : sessions) {
        const auto value = v.toMap().value(QStringLiteral("fg")).toString();
        if (fg_on(value)) fg = true;
        if (!previous.isEmpty() && value != previous) mixed = true;
        if (!value.isEmpty()) previous = value;
    }
    if (fg || mixed)
        limitations.append(QStringLiteral("Com Frame Generation declarado, a origem das apresentações é indeterminada. Não dividir o FPS pelo multiplicador."));
    QVariantMap payload{{"methodology",kFrameCompareMethod},{"reference",label(reference_)},{"targetFps",target_},
                        {"sessions",sessions},{"metrics",table},{"environment",env},{"limitations",limitations}};
    QByteArray bytes;
    auto json = [](const QVariant& x) { return QString::fromUtf8(QJsonDocument::fromVariant(x).toJson(QJsonDocument::Compact)); };
    if (csv) {
        bytes = "type,session,reference,key,unit,value,delta,relative_percent,details\n";
        const auto add = [&](const QStringList& row) {
            QStringList result;
            for (const auto& cell : row) result.append(csvCell(cell));
            bytes += (result.join(u',') + u'\n').toUtf8();
        };
        for (auto it = payload.cbegin(); it != payload.cend(); ++it) {
            if (it.key() != "sessions" && it.key() != "metrics" && it.key() != "environment")
                add({"comparison",{},label(reference_),it.key(),{},it.value().toString(),{},{},
                     it.value().typeId() == QMetaType::QVariantList ? json(it.value()) : QString()});
        }
        for (int i = 0; i < sessions.size(); ++i) {
            add({"session",label(i),label(reference_),{},{},{},{},{},json(sessions[i])});
            for (const auto& v : table) {
                const auto row = v.toMap(), cell = row.value("cells").toList().value(i).toMap();
                add({"metric",label(i),label(reference_),row.value("id").toString(),row.value("unit").toString(),
                     cell.value("value").toString(),cell.value("delta").toString(),cell.value("relative").toString(),{}});
            }
            for (const auto& v : env) {
                const auto row = v.toMap();
                add({row.value("source").toString(),label(i),label(reference_),
                     row.value("id").toString(),{},row.value("values").toList().value(i).toString(),{},{},
                     row.value("statuses").toList().value(i).toString()});
            }
        }
    } else bytes = QJsonDocument::fromVariant(payload).toJson();
    const auto path = file.toLocalFile();
    // A exportação nunca deve sobrescrever o banco ou seus arquivos auxiliares.
    const auto name = path.toLower();
    if (!name.endsWith(csv ? ".csv" : ".json")) {
        notice_ = tr("Use a extensão do formato selecionado."); emit changed(); return false;
    }
    if (QFileInfo(path).isSymLink()) {
        notice_ = tr("Escolha um arquivo que não seja um link."); emit changed(); return false;
    }
    QSaveFile out(path);
    const auto ok = out.open(QIODevice::WriteOnly) && out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && out.write(bytes) == bytes.size() && out.commit();
    notice_ = ok ? tr("Comparação exportada.") : tr("Não foi possível exportar.");
    emit changed();
    return ok;
}
