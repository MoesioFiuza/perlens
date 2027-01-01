#include "SessionLibraryModel.hpp"
#include "apps/AppId.hpp"
#include <QRegularExpression>

#include <QDateTime>
#include <QSettings>
#include <QUrl>

#include <algorithm>

using perflens::sessions::GroupKind;
using perflens::sessions::LibraryEntry;
using perflens::sessions::PerformanceSummary;
using perflens::sessions::SessionApplication;

namespace {

constexpr int kVisible = 1;
constexpr int kSelected = 0;
constexpr int kRequested = 2;

QString qs(const std::string& s) { return QString::fromStdString(s); }

QSettings settings() {
    return QSettings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("perflens"),
                     QStringLiteral("library"));
}

bool active(const std::string& state) {
    return state == "recording" || state == "paused" || state == "finalizing";
}

QString stateLabel(const std::string& s) {
    if (s == "completed") return QObject::tr("Concluída");
    if (s == "interrupted") return QObject::tr("Interrompida");
    if (s == "failed") return QObject::tr("Falhou");
    if (s == "recording") return QObject::tr("Gravando");
    if (s == "paused") return QObject::tr("Pausada");
    if (s == "finalizing") return QObject::tr("Finalizando");
    return QObject::tr("Desconhecido");
}

struct DeclaredField {
    const char* key;
    const char* label;
    std::string perflens::sessions::DeclaredGraphics::* member;
};
using DG = perflens::sessions::DeclaredGraphics;
const DeclaredField kDeclared[] = {
    {"scenario", QT_TR_NOOP("Cenário"), &DG::scenario},
    {"output_res", QT_TR_NOOP("Resolução de saída"), &DG::output_res},
    {"internal_res", QT_TR_NOOP("Resolução interna"), &DG::internal_res},
    {"preset", QT_TR_NOOP("Preset gráfico"), &DG::preset},
    {"api", QT_TR_NOOP("API gráfica"), &DG::api},
    {"upscaler", QT_TR_NOOP("Upscaler"), &DG::upscaler},
    {"quality", QT_TR_NOOP("Qualidade do upscaler"), &DG::quality},
    {"optiscaler", QT_TR_NOOP("OptiScaler"), &DG::optiscaler},
    {"optiscaler_ver", QT_TR_NOOP("Versão do OptiScaler"), &DG::optiscaler_ver},
    {"fg", QT_TR_NOOP("Frame Generation"), &DG::fg},
    {"fg_mul", QT_TR_NOOP("Multiplicador"), &DG::fg_mul},
    {"rt", QT_TR_NOOP("Ray tracing"), &DG::rt},
    {"vsync", QT_TR_NOOP("VSync"), &DG::vsync},
    {"fps_limit", QT_TR_NOOP("Limite de FPS"), &DG::fps_limit},
    {"notes", QT_TR_NOOP("Observações"), &DG::notes},
};

QString environmentLabel(const std::string& key) {
    if (key == "os") return QObject::tr("Sistema");
    if (key == "kernel") return QStringLiteral("Kernel");
    if (key == "cpu") return QStringLiteral("CPU");
    if (key == "gpu") return QStringLiteral("GPU");
    if (key == "driver") return QObject::tr("Driver");
    if (key == "mesa") return QStringLiteral("Mesa");
    if (key == "proton") return QStringLiteral("Proton");
    if (key == "profile") return QObject::tr("Perfil de coleta");
    if (key == "gamemode") return QObject::tr("GameMode disponível");
    if (key == "tuned") return QStringLiteral("tuned");
    if (key == "governor") return QStringLiteral("Governor");
    if (key == "epp") return QStringLiteral("EPP");
    if (key == "perflens") return QStringLiteral("PerfLens");
    return QObject::tr("Protocolo de captura");
}

QString simplified(const QString& s) {
    QString out;
    for (const QChar c : s.toLower()) {
        if (c.isLetterOrNumber()) out.append(c);
    }
    return out;
}

QString hardwareName(const std::string& value) {
    static const QRegularExpression duplicate(QStringLiteral(R"(^\s*(AMD|Intel|NVIDIA)\s+\1\b)"),
                                              QRegularExpression::CaseInsensitiveOption);
    auto text = qs(value).trimmed();
    const auto match = duplicate.match(text);
    if (match.hasMatch()) text.replace(match.capturedStart(), match.capturedLength(), match.captured(1));
    return text;
}

} // namespace

SessionLibraryModel::SessionLibraryModel(SessionController& sessions, CaptureHubModel& hub, QObject* parent)
    : QAbstractListModel(parent)
    , sessions_(sessions)
    , hub_(hub) {
    if (locale_.language() == QLocale::C) {
        locale_ = QLocale(QLocale::Portuguese, QLocale::Brazil);
    }
    const auto saved = settings().value(QStringLiteral("collapsed")).toStringList();
    collapsed_ = QSet<QString>(saved.begin(), saved.end());
    poll_.setInterval(2000);
    connect(&poll_, &QTimer::timeout, this, &SessionLibraryModel::refresh);
    connect(&sessions_, &SessionController::overlayChanged, this, [this] {
        if (sessions_.overlay() == QLatin1String("library")) {
            refresh();
            poll_.start();
        } else if (sessions_.overlay() == QLatin1String("hub")) {
            poll_.stop();
            refresh();
        } else {
            poll_.stop();
            cancelSummaries();
        }
    });
    connect(&hub_, &CaptureHubModel::applicationsChanged, this, [this] {
        if (loaded_) rebuild();
    });
    thread_ = std::thread([this] { worker(); });
    refresh();
}

SessionLibraryModel::~SessionLibraryModel() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
        jobs_.clear();
    }
    cancel_ = true;
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

int SessionLibraryModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QHash<int, QByteArray> SessionLibraryModel::roleNames() const {
    return {{TypeRole, "type"}, {KeyRole, "key"}, {RowRole, "row"}};
}

QVariant SessionLibraryModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(rows_.size())) return {};
    const auto& row = rows_[static_cast<std::size_t>(index.row())];
    switch (role) {
    case TypeRole:
        return row.group ? QStringLiteral("group") : QStringLiteral("session");
    case KeyRole:
        return row.key;
    case RowRole:
        return row.group ? groupRow(row) : sessionRow(items_[static_cast<std::size_t>(row.item)]);
    }
    return {};
}

QString SessionLibraryModel::number(double v, int decimals) const { return locale_.toString(v, 'f', decimals); }

QString SessionLibraryModel::dateText(qint64 unix, bool year) const {
    if (unix <= 0) return QStringLiteral("—");
    const auto dt = QDateTime::fromSecsSinceEpoch(unix);
    auto day = locale_.toString(dt.date(), year ? QStringLiteral("d MMM yyyy") : QStringLiteral("d MMM"));
    day.remove(QLatin1Char('.'));
    return day + QStringLiteral(", ") + dt.time().toString(QStringLiteral("HH:mm"));
}

QString SessionLibraryModel::durationText(qint64 ns) {
    if (ns <= 0) return QStringLiteral("—");
    const qint64 s = ns / 1'000'000'000;
    const auto two = [](qint64 v) { return QStringLiteral("%1").arg(v, 2, 10, QLatin1Char('0')); };
    if (s >= 3600) return QStringLiteral("%1 h %2 min").arg(s / 3600).arg(two((s % 3600) / 60));
    if (s >= 60) return QStringLiteral("%1 min %2 s").arg(s / 60).arg(two(s % 60));
    return QStringLiteral("%1 s").arg(s);
}

QString SessionLibraryModel::appName(const std::string& app_id) const {
    for (const auto& a : hub_.catalog()) {
        if (a.id == app_id) return qs(a.name);
    }
    return {};
}

QString SessionLibraryModel::signature(const LibraryEntry& e) const {
    return QStringLiteral("%1|%2|%3|%4|%5")
        .arg(qs(e.summary.state))
        .arg(e.summary.sample_count)
        .arg(e.summary.last_sample_ns)
        .arg(e.queues.size())
        .arg(qs(e.meta("summary.stream")));
}

const SessionLibraryModel::Item* SessionLibraryModel::find(const QString& id) const {
    for (const auto& item : items_) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

bool SessionLibraryModel::filtered() const {
    return !query_.trimmed().isEmpty() || scope_ != QLatin1String("all") || period_ != QLatin1String("all")
        || !application_.isEmpty();
}

// --- carga ---------------------------------------------------------------

void SessionLibraryModel::refresh() {
    {
        std::lock_guard lock(mutex_);
        catalog_names_.clear();
        for (const auto& a : hub_.catalog()) catalog_names_.emplace(a.id, a.name);
        reload_ = true;
    }
    if (!loaded_ && !loading_) {
        loading_ = true;
        emit stateChanged();
    }
    wake_.notify_all();
}

void SessionLibraryModel::applyEntries(std::vector<LibraryEntry> entries, bool ready, bool writable) {
    // Sem alterações desde a última leitura, a lista não é tocada.
    QString stamp = QStringLiteral("%1|%2|").arg(ready).arg(writable);
    for (const auto& e : entries) {
        const auto& s = e.summary;
        stamp += qs(s.id) + qs(s.name) + qs(s.state)
            + QStringLiteral("%1.%2.%3.%4.%5;").arg(s.duration_ns).arg(s.sample_count).arg(s.ended_unix)
                  .arg(e.queues.size()).arg(e.producers.size());
        for (const auto& a : e.applications) stamp += qs(a.app_id) + qs(a.role) + qs(a.app_name);
        for (const auto& [k, v] : e.metadata) stamp += qs(k) + QLatin1Char('=') + qs(v);
    }
    if (loaded_ && stamp == stamp_) return;
    stamp_ = stamp;
    ready_ = ready;
    writable_ = writable;
    loading_ = false;
    loaded_ = true;
    notice_ = writable_ ? QString{} : tr("Somente leitura");
    const auto resolve = [this](const std::string& id) { return appName(id).toStdString(); };
    std::vector<Item> items;
    items.reserve(entries.size());
    for (auto& e : entries) {
        Item item;
        item.id = qs(e.summary.id);
        item.apps = perflens::sessions::effective_applications(e, resolve);
        item.group = perflens::sessions::group_of(e, item.apps);
        item.entry = std::move(e);
        const auto sig = signature(item.entry);
        if (summary_signature_.value(item.id) != sig) {
            summaries_.remove(item.id);
            summary_signature_.remove(item.id);
        }
        items.push_back(std::move(item));
    }
    items_ = std::move(items);
    // Marcações de sessões que deixaram de existir saem da seleção.
    const auto before = marks_.size();
    marks_.erase(std::remove_if(marks_.begin(), marks_.end(), [this](const QString& id) { return !find(id); }),
                 marks_.end());
    if (!marks_.contains(reference_)) reference_ = marks_.value(0);
    if (!current_.isEmpty() && !find(current_)) current_.clear();
    rebuild();
    if (before != marks_.size()) emit marksChanged();
}

bool SessionLibraryModel::matches(const Item& item) const {
    const auto& s = item.entry.summary;
    if (scope_ == QLatin1String("frames") && item.entry.queues.empty()) return false;
    if (scope_ == QLatin1String("noframes") && !item.entry.queues.empty()) return false;
    if (scope_ == QLatin1String("completed") && s.state != "completed") return false;
    if (scope_ == QLatin1String("interrupted") && s.state != "interrupted" && s.state != "failed") return false;
    if (scope_ == QLatin1String("unassociated") && item.group.kind != GroupKind::Unassociated) return false;
    if (scope_ == QLatin1String("system") && item.group.kind != GroupKind::System) return false;
    if (period_ != QLatin1String("all")) {
        const auto now = QDateTime::currentDateTime();
        qint64 from = 0;
        if (period_ == QLatin1String("today")) from = now.date().startOfDay().toSecsSinceEpoch();
        if (period_ == QLatin1String("week")) from = now.addDays(-7).toSecsSinceEpoch();
        if (period_ == QLatin1String("month")) from = now.addDays(-30).toSecsSinceEpoch();
        if (s.started_unix < from) return false;
    }
    if (!application_.isEmpty()) {
        const auto want = application_.toStdString();
        if (std::ranges::none_of(item.apps.apps, [&](const auto& a) { return a.app_id == want; })) return false;
    }
    for (const auto& token : query_.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (!item.haystack.contains(token)) return false;
    }
    return true;
}

void SessionLibraryModel::rebuild() {
    struct Bucket {
        QString key, name;
        int order{0};
        qint64 latest{0};
        std::vector<int> members;
    };
    std::vector<Bucket> buckets;
    QHash<QString, int> lookup;
    QHash<QString, QString> apps; // id -> nome, incluindo associações secundárias
    shown_ = 0;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        auto& item = items_[i];
        const auto& s = item.entry.summary;
        int order = 0;
        switch (item.group.kind) {
        case GroupKind::Application: {
            // O catálogo actual dá o nome; sem ele vale o nome registado na sessão.
            const auto live = appName(item.group.app_id);
            item.groupKey = QStringLiteral("app:") + qs(item.group.app_id);
            item.groupName = live.isEmpty() ? qs(item.group.name) : live;
            break;
        }
        case GroupKind::Multiple:
            item.groupKey = QStringLiteral("multi");
            item.groupName = tr("Múltiplas aplicações");
            order = 1;
            break;
        case GroupKind::Unassociated:
            item.groupKey = QStringLiteral("none");
            item.groupName = tr("Não associadas");
            order = 2;
            break;
        case GroupKind::System:
            item.groupKey = QStringLiteral("system");
            item.groupName = tr("Sessões de sistema");
            order = 3;
            break;
        }
        item.custom_name = !s.name.empty() && s.name != "Sessão";
        if (item.custom_name) {
            item.title = qs(s.name);
        } else {
            const auto prefix = item.group.kind == GroupKind::Application ? item.groupName
                              : item.group.kind == GroupKind::Multiple   ? tr("Múltiplas aplicações")
                              : item.group.kind == GroupKind::System     ? tr("Sistema")
                                                                         : tr("Sessão");
            item.title = prefix + QStringLiteral(" — ") + dateText(s.started_unix, false);
        }
        QStringList hay{item.title, qs(s.name), qs(s.description), item.groupName, qs(s.hardware_summary),
                        qs(item.entry.meta("notes")), qs(item.entry.meta("tags"))};
        for (const auto& a : item.apps.apps) {
            const auto id = qs(a.app_id);
            if (!apps.contains(id)) {
                const auto live = appName(a.app_id);
                apps.insert(id, live.isEmpty() ? qs(a.app_name) : live);
            }
            hay << apps.value(id);
        }
        for (const auto& f : perflens::sessions::library_environment(item.entry)) {
            if (f.key == "cpu" || f.key == "gpu") hay << qs(f.value);
        }
        item.haystack = hay.join(QLatin1Char('\n')).toLower();

        if (!matches(item)) continue;
        ++shown_;
        auto it = lookup.find(item.groupKey);
        if (it == lookup.end()) {
            it = lookup.insert(item.groupKey, static_cast<int>(buckets.size()));
            buckets.push_back({item.groupKey, item.groupName, order, 0, {}});
        }
        auto& bucket = buckets[static_cast<std::size_t>(*it)];
        bucket.latest = std::max<qint64>(bucket.latest, s.started_unix);
        bucket.members.push_back(static_cast<int>(i));
    }
    applications_ = static_cast<int>(apps.size());
    QVariantList filters;
    auto ids = apps.keys();
    std::ranges::sort(ids, [&](const QString& a, const QString& b) {
        const auto cmp = apps.value(a).localeAwareCompare(apps.value(b));
        return cmp == 0 ? a < b : cmp < 0;
    });
    for (const auto& id : ids)
        filters.push_back(QVariantMap{{QStringLiteral("id"),id},{QStringLiteral("name"),apps.value(id)}});
    application_filters_ = filters;

    const bool by_name = sort_ == QLatin1String("name");
    std::ranges::stable_sort(buckets, [&](const Bucket& a, const Bucket& b) {
        if (a.order != b.order) return a.order < b.order;
        if (by_name) return a.name.localeAwareCompare(b.name) < 0;
        return sort_ == QLatin1String("oldest") ? a.latest < b.latest : a.latest > b.latest;
    });
    // Ordenar por desempenho só faz sentido dentro de uma aplicação.
    const bool by_fps = sort_ == QLatin1String("fps") && !application_.isEmpty();
    const auto fps = [this](int i) {
        const auto it = summaries_.constFind(items_[static_cast<std::size_t>(i)].id);
        return it != summaries_.constEnd() && it->fps ? *it->fps : -1.0;
    };
    std::vector<Row> rows;
    for (auto& bucket : buckets) {
        std::ranges::stable_sort(bucket.members, [&](int ia, int ib) {
            const auto& a = items_[static_cast<std::size_t>(ia)];
            const auto& b = items_[static_cast<std::size_t>(ib)];
            if (by_fps && fps(ia) != fps(ib)) return fps(ia) > fps(ib);
            if (by_name) return a.title.localeAwareCompare(b.title) < 0;
            if (sort_ == QLatin1String("duration"))
                return a.entry.summary.duration_ns > b.entry.summary.duration_ns;
            if (sort_ == QLatin1String("oldest")) return a.entry.summary.started_unix < b.entry.summary.started_unix;
            return a.entry.summary.started_unix > b.entry.summary.started_unix;
        });
        Row head;
        head.group = true;
        head.key = bucket.key;
        head.item = bucket.members.front();
        head.count = static_cast<int>(bucket.members.size());
        head.latest = bucket.latest;
        rows.push_back(head);
        if (collapsed_.contains(bucket.key)) continue;
        for (int i : bucket.members) {
            Row r;
            r.key = items_[static_cast<std::size_t>(i)].id;
            r.item = i;
            rows.push_back(r);
        }
    }
    const bool same = rows.size() == rows_.size()
        && std::equal(rows.begin(), rows.end(), rows_.begin(),
                      [](const Row& a, const Row& b) { return a.group == b.group && a.key == b.key; });
    if (same) {
        rows_ = std::move(rows);
        if (!rows_.empty()) emit dataChanged(index(0), index(static_cast<int>(rows_.size()) - 1));
    } else {
        beginResetModel();
        rows_ = std::move(rows);
        endResetModel();
    }
    if (by_fps) {
        for (const auto& row : rows_) {
            if (!row.group) enqueue(row.key, kRequested, false);
        }
    }
    rebuildDetail();
    emit stateChanged();
    emit marksChanged();
}

// --- linhas --------------------------------------------------------------

QVariantMap SessionLibraryModel::groupRow(const Row& row) const {
    const auto& item = items_[static_cast<std::size_t>(row.item)];
    QVariantMap m;
    m.insert(QStringLiteral("key"), row.key);
    m.insert(QStringLiteral("name"), item.groupName);
    m.insert(QStringLiteral("count"), row.count);
    m.insert(QStringLiteral("latest"), dateText(row.latest, true));
    m.insert(QStringLiteral("expanded"), !collapsed_.contains(row.key));
    QString origin;
    QUrl artwork;
    bool installed = false;
    if (item.group.kind == GroupKind::Application) {
        origin = QString::fromUtf8(perflens::apps::origin_store(item.group.app_id));
        if (origin.isEmpty()) origin = tr("Nativa");
        for (const auto& a : hub_.catalog()) {
            if (a.id == item.group.app_id) {
                installed = true;
                const auto& art = a.header.empty() ? a.artwork : a.header;
                if (!art.empty()) artwork = QUrl::fromLocalFile(qs(art));
                break;
            }
        }
        if (!installed) origin += tr(" · não instalada");
    }
    m.insert(QStringLiteral("appId"), item.group.kind == GroupKind::Application ? qs(item.group.app_id) : QString());
    m.insert(QStringLiteral("origin"), origin);
    m.insert(QStringLiteral("artwork"), artwork);
    m.insert(QStringLiteral("installed"), installed);
    return m;
}

QVariantMap SessionLibraryModel::summaryMap(const Item& item, bool full) const {
    QVariantMap m;
    const auto it = summaries_.constFind(item.id);
    const bool have = it != summaries_.constEnd();
    QString status = have ? qs(it->status)
                   : computing_.contains(item.id) ? QStringLiteral("processing")
                   : item.entry.queues.empty()    ? QStringLiteral("unavailable")
                                                  : QStringLiteral("pending");
    QString label;
    if (status == QLatin1String("exact")) label = tr("Exato");
    else if (status == QLatin1String("limited")) label = tr("Limitado");
    else if (status == QLatin1String("partial")) label = tr("Parcial");
    else if (status == QLatin1String("needs_stream")) label = tr("Escolha o stream");
    else if (status == QLatin1String("unavailable")) label = item.entry.queues.empty() ? tr("Sem frames") : tr("Indisponível");
    else label = tr("Processando");
    m.insert(QStringLiteral("status"), status);
    m.insert(QStringLiteral("label"), label);
    const auto value = [&](const std::optional<double>& v, int decimals) {
        return v ? number(*v, decimals) : QStringLiteral("—");
    };
    const PerformanceSummary empty;
    const auto& s = have ? *it : empty;
    m.insert(QStringLiteral("fps"), value(s.fps, 1));
    m.insert(QStringLiteral("low1"), value(s.low1, 1));
    m.insert(QStringLiteral("p99"), value(s.p99_ms, 2));
    if (!full) return m;

    m.insert(QStringLiteral("reason"), qs(s.reason));
    m.insert(QStringLiteral("method"), qs(s.method));
    m.insert(QStringLiteral("stream"), qs(s.stream));
    m.insert(QStringLiteral("cached"), s.cached);
    const auto card = [](const QString& l, const QString& v, const QString& u) {
        return QVariantMap{{QStringLiteral("label"), l}, {QStringLiteral("value"), v}, {QStringLiteral("unit"), u}};
    };
    const auto percent = [&](const std::optional<double>& v) {
        return v ? number(*v * 100.0, 1) : QStringLiteral("—");
    };
    m.insert(QStringLiteral("cards"),
             QVariantList{card(tr("FPS médio"), value(s.fps, 1), QStringLiteral("FPS")),
                          card(tr("1% Low"), value(s.low1, 1), QStringLiteral("FPS")),
                          card(tr("Frametime P99"), value(s.p99_ms, 2), QStringLiteral("ms")),
                          card(tr("Eventos/min"), value(s.events_per_min, 1), QString{}),
                          card(tr("Duração analisada"), s.observed_ns > 0 ? durationText(s.observed_ns) : QStringLiteral("—"), QString()),
                          card(tr("Cobertura"), percent(s.coverage), QStringLiteral("%"))});
    QVariantList rows;
    const auto row = [&](const QString& l, const QString& v) {
        rows.push_back(QVariantMap{{QStringLiteral("label"), l}, {QStringLiteral("value"), v}});
    };
    const auto unit = [&](const std::optional<double>& v, int decimals, const QString& u) {
        return v ? number(*v, decimals) + QLatin1Char(' ') + u : QStringLiteral("—");
    };
    const auto pair = [&](const char* metric, int decimals, const QString& u) {
        const auto mean = s.hw(std::string(metric) + ".mean");
        const auto max = s.hw(std::string(metric) + ".max");
        if (!mean) return QStringLiteral("—");
        return tr("%1 %3 média · %2 %3 máx.").arg(number(*mean, decimals), number(max.value_or(*mean), decimals), u);
    };
    row(tr("0,1% Low"), unit(s.low01, 1, QStringLiteral("FPS")));
    row(tr("Frametime P95"), unit(s.p95_ms, 2, QStringLiteral("ms")));
    row(tr("Frametime P99,9"), unit(s.p999_ms, 2, QStringLiteral("ms")));
    row(tr("Temperatura da CPU"), pair("cpu.temperature.package", 0, QStringLiteral("°C")));
    row(tr("Temperatura da GPU"), pair("gpu.temperature", 0, QStringLiteral("°C")));
    row(tr("Utilização da CPU"), pair("cpu.utilization", 0, QStringLiteral("%")));
    row(tr("Utilização da GPU"), pair("gpu.utilization", 0, QStringLiteral("%")));
    row(tr("Potência da GPU"), pair("gpu.power", 0, QStringLiteral("W")));
    row(tr("RAM"), pair("memory.used_ratio", 0, QStringLiteral("%")));
    row(tr("VRAM"), pair("vram.used_ratio", 0, QStringLiteral("%")));
    const bool counted = have && !item.entry.queues.empty() && s.status != "needs_stream";
    row(tr("Apresentações"), counted ? locale_.toString(qlonglong(s.frames)) : QStringLiteral("—"));
    row(tr("Descontinuidades"), counted ? locale_.toString(qlonglong(s.gaps)) : QStringLiteral("—"));
    row(tr("Perdas"), counted ? locale_.toString(qlonglong(s.losses)) : QStringLiteral("—"));
    m.insert(QStringLiteral("rows"), rows);
    return m;
}

QVariantMap SessionLibraryModel::sessionRow(const Item& item) const {
    const auto& s = item.entry.summary;
    QVariantMap m;
    m.insert(QStringLiteral("id"), item.id);
    m.insert(QStringLiteral("title"), item.custom_name ? item.title : dateText(s.started_unix, true));
    m.insert(QStringLiteral("date"), item.custom_name ? dateText(s.started_unix, true) : QString());
    m.insert(QStringLiteral("duration"), durationText(s.duration_ns));
    m.insert(QStringLiteral("state"), stateLabel(s.state));
    m.insert(QStringLiteral("stateKind"), qs(s.state));
    m.insert(QStringLiteral("frames"), !item.entry.queues.empty());
    m.insert(QStringLiteral("marked"), marks_.contains(item.id));
    m.insert(QStringLiteral("reference"), reference_ == item.id && marks_.size() > 1);
    m.insert(QStringLiteral("current"), current_ == item.id);
    QStringList names;
    if (item.group.kind == GroupKind::Multiple) {
        for (const auto& a : item.apps.apps) names << qs(a.app_name);
    }
    m.insert(QStringLiteral("apps"), names.join(QStringLiteral(" · ")));
    m.insert(QStringLiteral("summary"), summaryMap(item, false));
    return m;
}

void SessionLibraryModel::notifySession(const QString& id) {
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (!rows_[i].group && rows_[i].key == id) {
            const auto at = index(static_cast<int>(i));
            emit dataChanged(at, at);
            break;
        }
    }
    if (id == current_) rebuildDetail();
}

// --- painel contextual ---------------------------------------------------

void SessionLibraryModel::rebuildDetail() {
    QVariantMap d;
    const auto* item = find(current_);
    if (!item) {
        if (!detail_.isEmpty()) {
            detail_.clear();
            emit detailChanged();
        }
        return;
    }
    const auto& e = item->entry;
    const auto& s = e.summary;
    const bool recording = active(s.state);
    d.insert(QStringLiteral("id"), item->id);
    d.insert(QStringLiteral("title"), item->custom_name ? item->title : tr("Sessão"));
    d.insert(QStringLiteral("name"), item->custom_name ? qs(s.name) : QString());
    d.insert(QStringLiteral("state"), stateLabel(s.state));
    d.insert(QStringLiteral("stateKind"), qs(s.state));
    d.insert(QStringLiteral("interrupt"), qs(s.interrupt_reason));
    d.insert(QStringLiteral("recording"), recording);
    d.insert(QStringLiteral("frames"), !e.queues.empty());
    d.insert(QStringLiteral("started"), dateText(s.started_unix, true));
    d.insert(QStringLiteral("total"), s.ended_unix > s.started_unix
                                          ? durationText((s.ended_unix - s.started_unix) * 1'000'000'000)
                                          : QStringLiteral("—"));
    d.insert(QStringLiteral("recorded"), durationText(s.duration_ns));
    d.insert(QStringLiteral("notes"), qs(e.meta("notes")));
    d.insert(QStringLiteral("tags"), qs(e.meta("tags")));
    d.insert(QStringLiteral("groupKind"), item->groupKey.startsWith(QLatin1String("app:")) ? QStringLiteral("app")
                                                                                            : item->groupKey);

    QString identity;
    const auto& state = item->apps.state;
    if (item->apps.derived || state == perflens::sessions::kAssocAuto) identity = tr("Declarada pelo launcher");
    else if (state == perflens::sessions::kAssocManual) identity = tr("Associação manual");
    else if (state == perflens::sessions::kAssocRejected) identity = tr("Associação automática removida");
    else if (state == perflens::sessions::kAssocNone) identity = tr("Mantida sem associação");
    else identity = tr("Desconhecida");
    d.insert(QStringLiteral("identity"), identity);
    d.insert(QStringLiteral("declaredIdentity"), item->apps.derived || state == perflens::sessions::kAssocAuto);
    QVariantList apps;
    QString primary;
    for (const auto& a : item->apps.apps) {
        const auto live = appName(a.app_id);
        const bool is_primary = a.role == "primary";
        if (is_primary) primary = qs(a.app_id);
        apps.push_back(QVariantMap{
            {QStringLiteral("id"), qs(a.app_id)},
            {QStringLiteral("name"), live.isEmpty() ? qs(a.app_name) : live},
            {QStringLiteral("primary"), is_primary},
            {QStringLiteral("role"), is_primary ? tr("Principal") : tr("Secundária")},
            {QStringLiteral("source"), a.source == "launcher" ? tr("launcher") : tr("manual")}});
    }
    d.insert(QStringLiteral("apps"), apps);
    d.insert(QStringLiteral("primaryApp"), primary);
    bool declared_any = false;
    QVariantList producers;
    for (const auto& p : e.producers) {
        declared_any |= !p.declared_app.empty();
        const auto name = appName(p.declared_app);
        producers.push_back(QVariantMap{
            {QStringLiteral("name"), p.comm.empty() ? tr("nome não registrado") : qs(p.comm)},
            {QStringLiteral("pid"), p.pid},
            {QStringLiteral("declared"), p.declared_app.empty() ? QString()
                                         : name.isEmpty()       ? qs(p.declared_app)
                                                                : name}});
    }
    if (e.producers.empty()) {
        // Sessões anteriores ao schema 4: só o PID ficou registrado na fila.
        QSet<quint32> seen;
        for (const auto& q : e.queues) {
            if (seen.contains(q.pid)) continue;
            seen.insert(q.pid);
            producers.push_back(QVariantMap{{QStringLiteral("name"), tr("nome não registrado")},
                                            {QStringLiteral("pid"), q.pid},
                                            {QStringLiteral("declared"), QString()}});
        }
    }
    d.insert(QStringLiteral("producers"), producers);
    d.insert(QStringLiteral("canRestore"), declared_any && !item->apps.derived
                                               && state != perflens::sessions::kAssocAuto);

    auto summary = summaryMap(*item, true);
    QVariantList streams;
    if (e.queues.size() > 1) {
        const auto chosen = e.meta("summary.stream");
        for (const auto& q : e.queues) {
            QString who = tr("PID %1").arg(q.pid);
            for (const auto& p : e.producers) {
                if (p.pid == q.pid && p.process_start == q.process_start && !p.comm.empty()) {
                    who = qs(p.comm) + QStringLiteral(" · ") + who;
                }
            }
            const auto identity_text = perflens::sessions::queue_identity(q);
            streams.push_back(QVariantMap{
                {QStringLiteral("identity"), qs(identity_text)},
                {QStringLiteral("label"), who + tr(" · fila %1").arg(QString::number(q.queue, 16))},
                {QStringLiteral("chosen"), identity_text == chosen}});
        }
    }
    summary.insert(QStringLiteral("streams"), streams);
    d.insert(QStringLiteral("summary"), summary);

    QVariantList env;
    for (const auto& f : perflens::sessions::library_environment(e)) {
        env.push_back(QVariantMap{{QStringLiteral("label"), environmentLabel(f.key)},
                                  {QStringLiteral("value"), f.value.empty() ? tr("Desconhecido")
                                      : f.key == "cpu" || f.key == "gpu" ? hardwareName(f.value) : qs(f.value)},
                                  {QStringLiteral("known"), !f.value.empty()}});
    }
    d.insert(QStringLiteral("environment"), env);

    // Precedência: metadado editável, declarado legado no registro, desconhecido.
    const auto legacy = perflens::sessions::declared_from_json(e.environment_json);
    QVariantList declared;
    for (const auto& f : kDeclared) {
        auto value = e.meta(std::string("declared.") + f.key);
        if (value.empty()) value = legacy.*(f.member);
        declared.push_back(QVariantMap{{QStringLiteral("key"), QString::fromLatin1(f.key)},
                                       {QStringLiteral("label"), tr(f.label)},
                                       {QStringLiteral("value"), qs(value)}});
    }
    d.insert(QStringLiteral("declared"), declared);
    d.insert(QStringLiteral("canEdit"), ready_ && writable_);
    d.insert(QStringLiteral("canDelete"), writable_ && !recording);
    detail_ = d;
    emit detailChanged();
}

void SessionLibraryModel::select(const QString& id) {
    if (current_ == id) return;
    const auto previous = current_;
    current_ = find(id) ? id : QString();
    rebuildDetail();
    if (current_.isEmpty()) emit detailChanged();
    notifySession(previous);
    notifySession(current_);
    if (!current_.isEmpty()) enqueue(current_, kSelected, false);
}

void SessionLibraryModel::showApplication(const QString& appId) {
    query_.clear();
    scope_ = QStringLiteral("all");
    period_ = QStringLiteral("all");
    application_ = appId;
    collapsed_.remove(QStringLiteral("app:") + appId);
    emit filterChanged();
    if (loaded_) rebuild();
}

int SessionLibraryModel::sessionsOf(const QString& appId) const {
    const auto want = appId.toStdString();
    int n = 0;
    for (const auto& item : items_) {
        n += std::ranges::any_of(item.apps.apps, [&](const auto& a) { return a.app_id == want; });
    }
    return n;
}

// --- filtros -------------------------------------------------------------

void SessionLibraryModel::setQuery(const QString& q) {
    if (query_ == q) return;
    query_ = q;
    emit filterChanged();
    rebuild();
}
void SessionLibraryModel::setScope(const QString& s) {
    if (scope_ == s) return;
    scope_ = s;
    emit filterChanged();
    rebuild();
}
void SessionLibraryModel::setPeriod(const QString& p) {
    if (period_ == p) return;
    period_ = p;
    emit filterChanged();
    rebuild();
}
void SessionLibraryModel::setApplication(const QString& id) {
    if (application_ == id) return;
    application_ = id;
    if (application_.isEmpty() && sort_ == QLatin1String("fps")) sort_ = QStringLiteral("recent");
    emit filterChanged();
    rebuild();
}
void SessionLibraryModel::setSort(const QString& s) {
    if (sort_ == s || (s == QLatin1String("fps") && application_.isEmpty())) return;
    sort_ = s;
    emit filterChanged();
    rebuild();
}
void SessionLibraryModel::clearFilters() {
    query_.clear();
    scope_ = QStringLiteral("all");
    period_ = QStringLiteral("all");
    application_.clear();
    if (sort_ == QLatin1String("fps")) sort_ = QStringLiteral("recent");
    emit filterChanged();
    rebuild();
}

void SessionLibraryModel::toggleGroup(const QString& key) {
    if (collapsed_.contains(key)) collapsed_.remove(key);
    else collapsed_.insert(key);
    settings().setValue(QStringLiteral("collapsed"), QStringList(collapsed_.begin(), collapsed_.end()));
    rebuild();
}

// --- resumos -------------------------------------------------------------

void SessionLibraryModel::enqueue(const QString& id, int priority, bool force) {
    const auto* item = find(id);
    if (!item) return;
    if (!force && (summaries_.contains(id) || (priority != kSelected && item->entry.queues.empty()))) return;
    bool added = false;
    {
        std::lock_guard lock(mutex_);
        if (running_ == id) return;
        auto it = std::ranges::find_if(jobs_, [&](const Job& j) { return j.id == id; });
        if (it != jobs_.end()) {
            it->priority = std::min(it->priority, priority);
        } else {
            jobs_.push_back({id, item->entry, priority});
            added = true;
        }
    }
    if (added) {
        computing_.insert(id);
        summary_signature_.insert(id, signature(item->entry));
        notifySession(id);
    }
    wake_.notify_all();
}

void SessionLibraryModel::requestSummary(const QString& id) { enqueue(id, kVisible, false); }

void SessionLibraryModel::releaseSummary(const QString& id) {
    if (id == current_) return;
    bool dropped = false;
    {
        std::lock_guard lock(mutex_);
        const auto before = jobs_.size();
        std::erase_if(jobs_, [&](const Job& j) { return j.id == id && j.priority == kVisible; });
        dropped = jobs_.size() != before;
        if (running_ == id) cancel_ = true;
    }
    if (dropped) computing_.remove(id);
}

void SessionLibraryModel::recomputeSummary(const QString& id) {
    summaries_.remove(id);
    enqueue(id, kSelected, true);
}

void SessionLibraryModel::cancelSummaries() {
    {
        std::lock_guard lock(mutex_);
        jobs_.clear();
        cancel_ = true;
    }
    computing_.clear();
}

void SessionLibraryModel::applySummary(const QString& id, PerformanceSummary summary, QString sig) {
    computing_.remove(id);
    const auto* item = find(id);
    if (item && summary.status != "cancelled" && signature(item->entry) == sig) {
        summaries_.insert(id, std::move(summary));
        summary_signature_.insert(id, sig);
    }
    notifySession(id);
    if (sort_ == QLatin1String("fps") && !application_.isEmpty()) {
        bool pending = false;
        {
            std::lock_guard lock(mutex_);
            pending = !jobs_.empty();
        }
        if (!pending) rebuild();
    }
}

bool SessionLibraryModel::chooseStream(const QString& id, const QString& identity) {
    if (!writeGuard()) return false;
    std::string error;
    const bool ok = sessions_.recorder()->store().set_metadata(
        id.toStdString(), {{"summary.stream", identity.toStdString()}}, error);
    summaries_.remove(id);
    afterWrite(ok, error);
    return ok;
}

void SessionLibraryModel::worker() {
    perflens::sessions::SqliteDb db;
    bool open = false;
    for (;;) {
        Job job;
        bool reload = false;
        std::map<std::string, std::string> names;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || reload_ || !jobs_.empty(); });
            if (stop_) return;
            if (reload_) {
                reload = true;
                reload_ = false;
                names = catalog_names_;
            } else {
                auto best = std::ranges::min_element(jobs_, {}, &Job::priority);
                job = std::move(*best);
                jobs_.erase(best);
                running_ = job.id;
                cancel_ = false;
            }
        }
        auto& store = sessions_.recorder()->store();
        if (reload) {
            auto entries = store.library();
            const bool ready = store.library_ready();
            const bool writable = store.exclusive();
            if (ready && writable) {
                const auto resolve = [&](const std::string& id) {
                    const auto it = names.find(id);
                    return it == names.end() ? std::string{} : it->second;
                };
                bool wrote = false;
                for (const auto& e : entries) {
                    std::string error;
                    wrote |= perflens::sessions::materialize_association(store, e, resolve, error);
                }
                if (wrote) entries = store.library();
            }
            QMetaObject::invokeMethod(
                this,
                [this, entries = std::move(entries), ready, writable]() mutable {
                    applyEntries(std::move(entries), ready, writable);
                },
                Qt::QueuedConnection);
            continue;
        }
        PerformanceSummary summary;
        std::string error;
        if (!open) open = db.open(store.db_path(), SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, error);
        if (open) {
            summary = perflens::sessions::summarize_session(store, db.get(), job.entry, &cancel_);
        } else {
            summary.reason = error;
        }
        {
            std::lock_guard lock(mutex_);
            running_.clear();
        }
        QMetaObject::invokeMethod(
            this,
            [this, id = job.id, summary = std::move(summary), sig = signature(job.entry)]() mutable {
                applySummary(id, std::move(summary), sig);
            },
            Qt::QueuedConnection);
    }
}

// --- seleção múltipla ----------------------------------------------------

QVariantList SessionLibraryModel::marked() const {
    QSet<QString> visible;
    for (const auto& row : rows_) {
        if (!row.group) visible.insert(row.key);
    }
    QVariantList out;
    for (const auto& id : marks_) {
        const auto* item = find(id);
        if (!item) continue;
        out.push_back(QVariantMap{{QStringLiteral("id"), id},
                                  {QStringLiteral("title"), item->title},
                                  {QStringLiteral("hidden"), !visible.contains(id)},
                                  {QStringLiteral("reference"), id == reference_}});
    }
    return out;
}

int SessionLibraryModel::hiddenMarked() const {
    QSet<QString> visible;
    for (const auto& row : rows_) {
        if (!row.group) visible.insert(row.key);
    }
    int n = 0;
    for (const auto& id : marks_) n += !visible.contains(id);
    return n;
}

bool SessionLibraryModel::toggleMark(const QString& id) {
    if (!find(id)) return false;
    if (marks_.contains(id)) {
        marks_.removeAll(id);
        if (reference_ == id) reference_ = marks_.value(0);
    } else {
        if (marks_.size() >= markLimit()) {
            error_ = tr("A seleção comporta até %1 sessões.").arg(markLimit());
            emit stateChanged();
            return false;
        }
        marks_.push_back(id);
        if (reference_.isEmpty()) reference_ = id;
    }
    emit marksChanged();
    for (const auto& mark : marks_) notifySession(mark);
    notifySession(id);
    return true;
}

void SessionLibraryModel::clearMarks() {
    const auto old = marks_;
    marks_.clear();
    reference_.clear();
    emit marksChanged();
    for (const auto& id : old) notifySession(id);
}

void SessionLibraryModel::setReference(const QString& id) {
    if (!marks_.contains(id) || reference_ == id) return;
    reference_ = id;
    emit marksChanged();
    for (const auto& mark : marks_) notifySession(mark);
}

bool SessionLibraryModel::compareMarked() {
    if (marks_.size() < 2 || marks_.size() > markLimit()) return false;
    cancelSummaries();
    emit comparisonRequested(marks_, reference_, comparisonCatalog(), {});
    return true;
}

bool SessionLibraryModel::compareSession(const QString& id, const QString& stream) {
    if (id.isEmpty()) return false;
    cancelSummaries();
    emit comparisonRequested({id,id}, id, comparisonCatalog(), stream);
    return true;
}

QVariantList SessionLibraryModel::comparisonCatalog() const {
    QVariantList catalog;
    for (const auto& item : items_) {
        const auto& s = item.entry.summary;
        QStringList names;
        if (item.group.kind == GroupKind::Application) names << item.groupName;
        else if (item.group.kind == GroupKind::Multiple) {
            for (const auto& app : item.apps.apps) {
                const auto live = appName(app.app_id);
                names << (live.isEmpty() ? qs(app.app_name) : live);
            }
            names.removeDuplicates();
            std::ranges::sort(names);
        }
        const auto app = names.join(QStringLiteral(" · "));
        const auto when = dateText(s.started_unix, true);
        const auto who = !app.isEmpty() ? app : item.groupName;
        QStringList choice{who};
        if (item.custom_name) choice << item.title;
        choice << when;
        catalog.append(QVariantMap{{"id",item.id},
                                   {"name", item.custom_name ? item.title : QString()},
                                   {"application", who},
                                   {"date", when},
                                   {"stream", qs(item.entry.meta("summary.stream"))},
                                   {"choice", choice.join(QStringLiteral(" · "))}});
    }
    return catalog;
}

// --- associação e metadados ----------------------------------------------

bool SessionLibraryModel::writeGuard() {
    if (ready_ && writable_) return true;
    error_ = notice_.isEmpty() ? tr("Biblioteca em leitura.") : notice_;
    emit stateChanged();
    return false;
}

void SessionLibraryModel::afterWrite(bool ok, const std::string& error) {
    if (!ok) qWarning("Biblioteca: %s", error.c_str());
    error_ = ok ? QString() : tr("Não foi possível salvar a alteração.");
    emit stateChanged();
    refresh();
}

QVariantList SessionLibraryModel::associationChoices(const QStringList& ids, const QString& filter) const {
    // Sugestões comparam o nome do processo registrado com o catálogo.
    // São apenas apresentadas: nada é associado sem escolha do usuário.
    QStringList processes;
    for (const auto& id : ids) {
        if (const auto* item = find(id)) {
            for (const auto& p : item->entry.producers) {
                const auto simple = simplified(qs(p.comm));
                if (simple.size() >= 4) processes << simple;
            }
        }
    }
    const auto needle = filter.trimmed().toLower();
    QVariantList suggested, rest;
    for (const auto& a : hub_.catalog()) {
        if (a.kind != perflens::apps::Kind::Game) continue;
        const auto name = qs(a.name);
        if (!needle.isEmpty() && !name.toLower().contains(needle)) continue;
        const auto simple = simplified(name);
        QString reason;
        for (const auto& p : processes) {
            if (simple.size() >= 4 && (simple.contains(p) || p.contains(simple))) {
                reason = tr("Sugestão: nome do processo parecido");
                break;
            }
        }
        QVariantMap m{{QStringLiteral("id"), qs(a.id)},
                      {QStringLiteral("name"), name},
                      {QStringLiteral("origin"), QString::fromUtf8(perflens::apps::origin_store(a.id)).isEmpty()
                                                     ? tr("Nativa")
                                                     : QString::fromUtf8(perflens::apps::origin_store(a.id))},
                      {QStringLiteral("reason"), reason}};
        (reason.isEmpty() ? rest : suggested).push_back(m);
    }
    return suggested + rest;
}

bool SessionLibraryModel::associate(const QStringList& ids, const QString& appId) {
    if (!writeGuard()) return false;
    const auto name = appName(appId.toStdString());
    if (name.isEmpty()) {
        error_ = tr("Aplicação fora do catálogo.");
        emit stateChanged();
        return false;
    }
    auto& store = sessions_.recorder()->store();
    const SessionApplication app{appId.toStdString(), name.toStdString(), "primary", "manual", 0};
    bool ok = !ids.isEmpty();
    std::string error;
    for (const auto& id : ids) {
        ok = store.associate(id.toStdString(), {app}, true, perflens::sessions::kAssocManual, error) && ok;
    }
    afterWrite(ok, error);
    return ok;
}

bool SessionLibraryModel::dissociate(const QStringList& ids) {
    if (!writeGuard()) return false;
    auto& store = sessions_.recorder()->store();
    bool ok = !ids.isEmpty();
    std::string error;
    for (const auto& id : ids) {
        const auto* item = find(id);
        if (!item) continue;
        // Uma associação vinda do launcher fica registrada como rejeitada,
        // para não reaparecer; as demais ficam mantidas sem associação.
        const bool automatic = item->apps.derived || item->apps.state == perflens::sessions::kAssocAuto;
        ok = store.dissociate(id.toStdString(), {},
                              automatic ? perflens::sessions::kAssocRejected : perflens::sessions::kAssocNone, error)
            && ok;
    }
    afterWrite(ok, error);
    return ok;
}

bool SessionLibraryModel::addSecondary(const QString& id, const QString& appId) {
    if (!writeGuard()) return false;
    const auto* item = find(id);
    const auto name = appName(appId.toStdString());
    if (!item || name.isEmpty()) return false;
    // As associações efetivas são gravadas junto: a decisão passa a ser manual.
    auto apps = item->apps.apps;
    if (std::ranges::none_of(apps, [&](const auto& a) { return a.app_id == appId.toStdString(); })) {
        apps.push_back({appId.toStdString(), name.toStdString(), "secondary", "manual", 0});
    }
    std::string error;
    const bool ok = sessions_.recorder()->store().associate(id.toStdString(), apps, true,
                                                            perflens::sessions::kAssocManual, error);
    afterWrite(ok, error);
    return ok;
}

bool SessionLibraryModel::removeApplication(const QString& id, const QString& appId) {
    if (!writeGuard()) return false;
    const auto* item = find(id);
    if (!item) return false;
    auto apps = item->apps.apps;
    std::erase_if(apps, [&](const auto& a) { return a.app_id == appId.toStdString(); });
    if (apps.empty()) return dissociate({id});
    std::string error;
    const bool ok = sessions_.recorder()->store().associate(id.toStdString(), apps, true,
                                                            perflens::sessions::kAssocManual, error);
    afterWrite(ok, error);
    return ok;
}

bool SessionLibraryModel::promote(const QString& id, const QString& appId) {
    if (!writeGuard()) return false;
    const auto* item = find(id);
    if (!item) return false;
    auto apps = item->apps.apps;
    for (auto& a : apps) a.role = a.app_id == appId.toStdString() ? "primary" : "secondary";
    std::string error;
    const bool ok = sessions_.recorder()->store().associate(id.toStdString(), apps, true,
                                                            perflens::sessions::kAssocManual, error);
    afterWrite(ok, error);
    return ok;
}

bool SessionLibraryModel::restoreDeclared(const QString& id) {
    if (!writeGuard()) return false;
    auto& store = sessions_.recorder()->store();
    std::string error;
    // Sem associações e sem estado, volta a valer o que o launcher declarou.
    const bool ok = store.dissociate(id.toStdString(), {}, {}, error)
        && store.set_metadata(id.toStdString(), {{perflens::sessions::kAssocKey, ""}}, error);
    afterWrite(ok, error);
    return ok;
}

bool SessionLibraryModel::saveMetadata(const QString& id, const QVariantMap& fields) {
    if (!writeGuard()) return false;
    const auto* item = find(id);
    if (!item) return false;
    auto& store = sessions_.recorder()->store();
    std::vector<std::pair<std::string, std::string>> out;
    const auto legacy = perflens::sessions::declared_from_json(item->entry.environment_json);
    for (auto it = fields.begin(); it != fields.end(); ++it) {
        if (it.key() == QLatin1String("name")) continue;
        auto key = it.key().toStdString();
        auto value = it.value().toString().trimmed().toStdString();
        if (key != "notes" && key != "tags") {
            // Igual ao declarado legado: nada a gravar por cima.
            for (const auto& f : kDeclared) {
                if (key == f.key && value == legacy.*(f.member) && item->entry.meta("declared." + key).empty()) {
                    key.clear();
                }
            }
            if (key.empty()) continue;
            key = "declared." + key;
        }
        if (value == item->entry.meta(key)) continue;
        out.emplace_back(std::move(key), std::move(value));
    }
    std::string error;
    bool ok = out.empty() || store.set_metadata(id.toStdString(), out, error);
    if (ok && fields.contains(QStringLiteral("name"))) {
        const auto name = fields.value(QStringLiteral("name")).toString().trimmed();
        const auto current = item->custom_name ? qs(item->entry.summary.name) : QString();
        if (name != current) {
            // Nome vazio devolve a sessão ao título legível padrão.
            ok = store.rename(id.toStdString(), name.isEmpty() ? std::string("Sessão") : name.toStdString(), error);
        }
    }
    afterWrite(ok, error);
    return ok;
}

bool SessionLibraryModel::remove(const QString& id) {
    const auto* item = find(id);
    if (!item) return false;
    if (active(item->entry.summary.state)) {
        error_ = tr("Uma sessão em gravação não pode ser excluída.");
        emit stateChanged();
        return false;
    }
    const bool ok = sessions_.deleteSession(id, true);
    if (ok) {
        marks_.removeAll(id);
        if (reference_ == id) reference_ = marks_.value(0);
        summaries_.remove(id);
        if (current_ == id) current_.clear();
    }
    error_ = ok ? QString() : tr("Não foi possível excluir a sessão.");
    emit marksChanged();
    emit stateChanged();
    refresh();
    return ok;
}
