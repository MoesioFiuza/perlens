#include "PerformanceComparisonModel.hpp"

#include "sessions/Sqlite.hpp"

#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <limits>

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
        selection_.push_back({id, stream, 0, 0});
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

void PerformanceComparisonModel::setRange(int i, int stream, double from, double to) {
    const auto* d = data(i);
    if (!d || !std::isfinite(from) || !std::isfinite(to) || from < 0 || to < 0 || from > 1e8 || to > 1e8
        || (to != 0 && to <= from)) {
        notice_ = tr("Intervalo inválido.");
        emit changed();
        return;
    }
    auto value = selection_[i];
    if (stream >= 0 && std::size_t(stream) < d->streams->size()) {
        const auto base = qs((*d->streams)[stream].identity);
        if (value.stream.section(u'/', 0, 4) != base) value.stream = base;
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
                const auto* stream = streams->empty() ? nullptr : &streams->front();
                std::uint64_t swapchain = 0;
                if (!key.stream.isEmpty()) {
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
            for (const auto& stream : *d->streams) {
                if (qs(stream.identity) == qs(s.stream.identity).section(u'/',0,4)) current = streams.size();
                streams.push_back(tr("Fluxo %1").arg(streams.size() + 1));
            }
            row.insert("streams", streams);
            row.insert("streamIndex", current);
            row.insert("stream", qs(s.stream.identity));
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

QVariantList PerformanceComparisonModel::chart(const QString& kind, bool normalized) const {
    QVariantList series;
    for (int i = 0; valid(i); ++i) {
        QVariantList points;
        const auto* d = data(i);
        auto point = [&](double x, QVariant y) {
            QVariantMap p{{"t", x}};
            if (y.isValid()) p.insert("v", y);
            points.append(p);
        };
        if (d) {
            const auto& s = *d->side;
            if (kind == "histogram" && s.frametime.n) {
                for (std::size_t k = 0; k < s.frametime.histogram.size(); ++k)
                    point(k, 100.0 * s.frametime.histogram[k] / s.frametime.n);
            } else if ((kind == "cdf" || kind == "deviations") && s.distribution) {
                const auto axis = frametime_cdf_axis();
                const double offset = kind == "deviations" ? 1000 / target_ : 0;
                for (std::size_t k = 0; k < s.distribution->cdf.size() && axis[k] < s.frametime.max; ++k)
                    point(axis[k] - offset, 100 * s.distribution->cdf[k]);
                if (s.frametime.n) point(s.frametime.max - offset, 100.0);
            } else if (kind == "percentiles") {
                const std::optional<double> vs[]{s.frametime.n ? std::optional(s.frametime.median) : std::nullopt,
                    s.frametime.p95, s.frametime.p99, s.frametime.p999};
                for (int k = 0; k < 4; ++k) if (vs[k]) point(k, *vs[k]);
            } else if (kind == "events" && s.observed_ns) point(0, s.events_per_min);
            else if (kind == "efficiency" && s.gpu_power.presents_per_j && s.gpu_power.matched_ns > 0) {
                point(s.gpu_power.matched_presentations * 1e9 / s.gpu_power.matched_ns, *s.gpu_power.presents_per_j);
            } else if (auto it = s.plots.find(kind.toStdString()); it != s.plots.end()) {
                const auto span = s.range_end_ns - s.range_begin_ns;
                if (!(normalized && s.relative_to_stream && kind != "frametime.ms"))
                    for (const auto& p : it->second)
                        point(normalized && span > 0 ? 100.0 * (p.time_ns - s.range_begin_ns) / span
                                                    : (p.time_ns - s.range_begin_ns) / 1e9, num(p.value));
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
    const QVariantList limitations{QStringLiteral("Observacional; não estabelece causalidade ou significância."),
        QStringLiteral("Cobertura e exatidão são independentes; consulte a qualidade de cada entrada."),
        QStringLiteral("Potência da GPU e do pacote CPU não são somadas; eficiência usa apenas intervalos comuns válidos.")};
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
