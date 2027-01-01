#include "CaptureHubModel.hpp"

#include "apps/AppId.hpp"
#include "apps/CaptureStatus.hpp"
#include "core/Version.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QStringList>
#include <QUrl>

#include <algorithm>
#include <chrono>
#include <iterator>

#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
#include "frames/Capture.hpp"
#endif

namespace {
// Use only the bundle belonging to the running executable, not a launcher on PATH.
std::pair<std::string, std::string> heroicSource() {
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    const auto dir = QCoreApplication::applicationDirPath();
    const auto run = dir + QStringLiteral("/perflens-run");
    if (!QFileInfo(run).isExecutable()) return {};
    const QStringList candidates{dir + QStringLiteral("/native-capture"),
                                 dir + QStringLiteral("/../lib64/perflens/native-capture"),
                                 dir + QStringLiteral("/../lib/perflens/native-capture")};
    for (const auto& path : candidates) {
        if (QFileInfo(path).isDir()) return {run.toStdString(), QDir::cleanPath(path).toStdString()};
    }
#endif
    return {};
}
}

CaptureHubModel::CaptureHubModel(SessionController& sessions, QObject* parent)
    : QObject(parent)
    , sessions_(sessions) {
    const auto found = QStandardPaths::findExecutable(QStringLiteral("perflens-run"));
    const auto local = QDir::homePath() + QStringLiteral("/.local/bin/perflens-run");
    if (!found.isEmpty()) {
        launcher_ = found;
        launcher_stable_ = true;
    } else if (QFileInfo::exists(local) && QFileInfo(local).isExecutable()) {
        launcher_ = local;
        launcher_stable_ = true;
    } else {
        launcher_ = QCoreApplication::applicationDirPath() + QStringLiteral("/perflens-run");
        launcher_stable_ = false;
    }
    poll_.setInterval(400);
    QObject::connect(&poll_, &QTimer::timeout, this, [this] {
        if (!task_.valid()) {
            poll_.stop();
            return;
        }
        if (task_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        auto [apps, integration] = task_.get();
        applyHeroic(integration);
        apply(std::move(apps));
        busy_ = false;
        updateStatus();
        emit busyChanged();
        emit receiverChanged();
        poll_.stop();
    });
    QObject::connect(&sessions_, &SessionController::recordingChanged, this, [this] { emit receiverChanged(); });
    live_.setInterval(2000);
    QObject::connect(&live_, &QTimer::timeout, this, [this] { refreshLive(); });
    live_.start();
    applyHeroic({});
    refresh();
}

CaptureHubModel::~CaptureHubModel() {
    if (task_.valid()) {
        task_.wait();
    }
}

QVariantMap CaptureHubModel::receiver() const {
    QVariantMap m;
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    m.insert(QStringLiteral("supported"), true);
    auto* cap = sessions_.frameCapture();
    m.insert(QStringLiteral("listening"), cap != nullptr);
    if (cap) {
        m.insert(QStringLiteral("socket"), QString::fromStdString(cap->socket_path()));
    }
    m.insert(QStringLiteral("error"), sessions_.frameCaptureError());
#else
    m.insert(QStringLiteral("supported"), false);
#endif
    m.insert(QStringLiteral("demo"), sessions_.demonstration());
    m.insert(QStringLiteral("version"), QString::fromUtf8(perflens::core::kAppVersion));
    const auto home = QDir::homePath();
    const auto lib64 = home + QStringLiteral("/.local/lib64/perflens/native-capture/libperflens_frame_layer.so");
    const auto lib = home + QStringLiteral("/.local/lib/perflens/native-capture/libperflens_frame_layer.so");
    const auto layer = QFileInfo::exists(lib64) ? lib64 : (QFileInfo::exists(lib) ? lib : QString());
    m.insert(QStringLiteral("conventionalLayer"), layer);
    m.insert(QStringLiteral("conventionalLib64"), QFileInfo::exists(lib64));
    m.insert(QStringLiteral("conventionalLib"), QFileInfo::exists(lib));
    const auto [src_run, src_layer] = heroicSource();
    const auto installed_run = launcher_stable_ ? launcher_.toStdString() : std::string{};
    const auto installed_layer = layer.isEmpty() ? std::string{} : QFileInfo(layer).absolutePath().toStdString();
    const auto bundle = perflens::apps::inspect_capture_bundle(installed_run, installed_layer, src_run, src_layer);
    m.insert(QStringLiteral("bundlePresent"), bundle.present);
    m.insert(QStringLiteral("bundleCurrent"), bundle.current);
    m.insert(QStringLiteral("bundleStale"), bundle.update_available);
    m.insert(QStringLiteral("bundleDetail"), QString::fromStdString(bundle.detail));
    return m;
}

void CaptureHubModel::refresh() {
    if (busy_) {
        return;
    }
    busy_ = true;
    status_ = QStringLiteral("A descobrir");
    emit busyChanged();
    task_ = std::async(std::launch::async, [source = heroicSource()] {
        auto steam = perflens::apps::discover_steam();
        auto heroic = perflens::apps::discover_heroic();
        steam.insert(steam.end(), std::make_move_iterator(heroic.begin()),
                     std::make_move_iterator(heroic.end()));
        auto reg = perflens::apps::load_registry();
        return Catalog{perflens::apps::merge_catalog(std::move(steam), reg),
                       perflens::apps::inspect_heroic_integration(perflens::core::kAppVersion,
                                                                  source.first, source.second)};
    });
    poll_.start();
}

void CaptureHubModel::apply(std::vector<perflens::apps::Application> apps) {
    apps_ = std::move(apps);
    filter();
}

void CaptureHubModel::filter() {
    visible_.clear();
    components_ = 0;
    const auto q = query_.toLower();
    for (const auto& a : apps_) {
        if (a.kind != perflens::apps::Kind::Game) {
            ++components_;
            if (!show_components_) {
                continue;
            }
        }
        if (!q.isEmpty() && !QString::fromStdString(a.name).toLower().contains(q)
            && !QString::fromStdString(a.id).toLower().contains(q)) {
            continue;
        }
        visible_.push_back(toVariant(a));
    }
    emit applicationsChanged();
    if (!busy_) {
        updateStatus();
        emit busyChanged();
    }
    if (!selected_.isEmpty()) {
        select(selected_.value(QStringLiteral("id")).toString());
    }
}

void CaptureHubModel::updateStatus() {
    const auto n = visible_.size();
    status_ = QString::number(n) + (n == 1 ? QStringLiteral(" aplicação") : QStringLiteral(" aplicações"));
    if (components_ > 0 && !show_components_) {
        status_ += QStringLiteral("  ·  ") + QString::number(components_)
                   + (components_ == 1 ? QStringLiteral(" componente oculto")
                                       : QStringLiteral(" componentes ocultos"));
    }
}

void CaptureHubModel::setShowComponents(bool on) {
    if (show_components_ == on) {
        return;
    }
    show_components_ = on;
    emit showComponentsChanged();
    filter();
}

QVariantMap CaptureHubModel::toVariant(const perflens::apps::Application& a) const {
    QVariantMap m;
    m.insert(QStringLiteral("id"), QString::fromStdString(a.id));
    m.insert(QStringLiteral("name"), QString::fromStdString(a.name));
    const auto origin = QString::fromUtf8(perflens::apps::origin_store(a.id));
    m.insert(QStringLiteral("origin"), origin.isEmpty() ? QStringLiteral("Nativa") : origin);
    using perflens::apps::Kind;
    const bool native = a.origin == perflens::apps::Origin::Native;
    const bool epic = a.origin == perflens::apps::Origin::Epic;
    m.insert(QStringLiteral("kind"), a.kind == Kind::Runtime     ? QStringLiteral("Runtime")
                                     : a.kind == Kind::Component ? QStringLiteral("Componente")
                                     : native                    ? QStringLiteral("Aplicação")
                                                                 : QStringLiteral("Jogo"));
    m.insert(QStringLiteral("component"), a.kind != Kind::Game);
    // URL local construído pelo Qt: espaços, '#' e '%' no caminho ficam codificados.
    m.insert(QStringLiteral("artwork"),
             a.artwork.empty() ? QUrl() : QUrl::fromLocalFile(QString::fromStdString(a.artwork)));
    m.insert(QStringLiteral("header"),
             a.header.empty() ? QUrl() : QUrl::fromLocalFile(QString::fromStdString(a.header)));
    m.insert(QStringLiteral("portrait"), a.portrait);
    m.insert(QStringLiteral("appid"), a.steam_appid ? QString::number(a.steam_appid) : QString());
    m.insert(QStringLiteral("profile"), QString::fromStdString(a.profile.empty() ? "default" : a.profile));
    m.insert(QStringLiteral("gamemode"), a.gamemode);
    m.insert(QStringLiteral("launch"), QString::fromStdString(a.launch_options));
    m.insert(QStringLiteral("notes"), QString::fromStdString(a.notes));
    m.insert(QStringLiteral("path"), QString::fromStdString(a.native_path));
    m.insert(QStringLiteral("epic"), epic);
    m.insert(QStringLiteral("originKind"), epic      ? QStringLiteral("epic")
                                           : native  ? QStringLiteral("native")
                                                     : QStringLiteral("steam"));
    m.insert(QStringLiteral("store"), QString::fromStdString(a.store));
    m.insert(QStringLiteral("launcher"), QString::fromStdString(a.launcher));
    m.insert(QStringLiteral("runtime"), QString::fromStdString(a.runtime));
    m.insert(QStringLiteral("wrapper"), QString::fromStdString(a.wrapper));
    QString wrapperLabel;
    if (!a.wrapper.empty()) {
        const auto wrap = QString::fromStdString(a.wrapper);
        wrapperLabel = wrap.contains(QStringLiteral("bgmod"), Qt::CaseInsensitive)
                           ? QStringLiteral("BGMod")
                           : QFileInfo(wrap).fileName();
    }
    m.insert(QStringLiteral("wrapperLabel"), wrapperLabel);
    const auto ev = evidence(a);
    m.insert(QStringLiteral("state"), QString::fromUtf8(perflens::apps::capture_status_label(ev)));
    m.insert(QStringLiteral("capture"), QString::fromUtf8(perflens::apps::capture_status_label(ev)));
    m.insert(QStringLiteral("capturing"), ev.layer_evidenced);
    m.insert(QStringLiteral("recording"), ev.recording);
    m.insert(QStringLiteral("identityConfirmed"), ev.identity_confirmed);
    return m;
}

perflens::apps::CaptureEvidence CaptureHubModel::evidence(const perflens::apps::Application& a) const {
    perflens::apps::CaptureEvidence e;
    e.discovered = true;
    const bool epic = a.origin == perflens::apps::Origin::Epic;
    const bool native = a.origin == perflens::apps::Origin::Native;
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    e.receiver_available = sessions_.frameCapture() != nullptr;
#else
    e.receiver_available = false;
#endif
    e.recording = sessions_.recorderState() == QLatin1String("recording");
    e.layer_evidenced = live_ids_.contains(a.id);
    e.process_observed = e.layer_evidenced;
    e.frames_accepted = e.layer_evidenced;
    e.identity_confirmed = e.layer_evidenced;
    e.requires_integration = epic;
    if (epic) {
        e.components_installed = heroic_.value(QStringLiteral("present")).toBool();
        e.components_current = heroic_.value(QStringLiteral("current")).toBool();
        e.update_available = heroic_.value(QStringLiteral("updateAvailable")).toBool();
        e.integration_configured = e.components_current;
    } else {
        e.components_installed = launcher_stable_;
        e.components_current = launcher_stable_;
        e.integration_configured = a.launch_options.find("perflens-run") != std::string::npos;
    }
    return e;
}

void CaptureHubModel::select(const QString& id) {
    selected_.clear();
    for (const auto& a : apps_) {
        if (QString::fromStdString(a.id) == id) {
            selected_ = toVariant(a);
            describeSelected();
            publishLive();
            break;
        }
    }
    emit selectedChanged();
}

void CaptureHubModel::setQuery(const QString& q) {
    if (query_ == q) {
        return;
    }
    query_ = q;
    emit queryChanged();
    filter();
}

void CaptureHubModel::persistSelected() {
    const auto id = selected_.value(QStringLiteral("id")).toString().toStdString();
    bool state_changed = false;
    for (auto& a : apps_) {
        if (a.id != id) {
            continue;
        }
        const bool before = a.gamemode || !a.launch_options.empty();
        a.launch_options = selected_.value(QStringLiteral("launch")).toString().toStdString();
        a.gamemode = selected_.value(QStringLiteral("gamemode")).toBool();
        a.profile = selected_.value(QStringLiteral("profile")).toString().toStdString();
        state_changed = before != (a.gamemode || !a.launch_options.empty());
        break;
    }
    std::string error;
    perflens::apps::save_registry(apps_, error);
    if (state_changed) {
        // Só reconstrói a grelha quando o estado mostrado no cartão muda.
        filter();
    } else {
        describeSelected();
        emit selectedChanged();
    }
}

void CaptureHubModel::describeSelected() {
    const auto id = selected_.value(QStringLiteral("id")).toString().toStdString();
    for (const auto& a : apps_) {
        if (a.id != id) {
            continue;
        }
        const auto plan = perflens::apps::compose_launch(a, launcher_.toStdString(), a.launch_options, a.gamemode);
        selected_.insert(QStringLiteral("command"), QString::fromStdString(plan.command));
        selected_.insert(QStringLiteral("warning"), QString::fromStdString(plan.warning));
        if (a.origin == perflens::apps::Origin::Epic) {
            selected_.insert(QStringLiteral("envId"),
                             QStringLiteral("PERFLENS_APP_ID=") + QString::fromStdString(a.id));
            selected_.insert(QStringLiteral("heroicRun"), heroic_.value(QStringLiteral("wrapper")));
        } else {
            selected_.remove(QStringLiteral("envId"));
            selected_.remove(QStringLiteral("heroicRun"));
        }
        return;
    }
}

void CaptureHubModel::setLaunchOptions(const QString& text) {
    if (selected_.isEmpty() || selected_.value(QStringLiteral("launch")).toString() == text) {
        return;
    }
    selected_.insert(QStringLiteral("launch"), text);
    persistSelected();
}

void CaptureHubModel::setGamemode(bool on) {
    if (selected_.isEmpty()) {
        return;
    }
    selected_.insert(QStringLiteral("gamemode"), on);
    persistSelected();
}

void CaptureHubModel::setProfile(const QString& profile) {
    if (selected_.isEmpty()) {
        return;
    }
    selected_.insert(QStringLiteral("profile"), profile);
    persistSelected();
}

QString CaptureHubModel::compose() const {
    const auto id = selected_.value(QStringLiteral("id")).toString().toStdString();
    for (const auto& a : apps_) {
        if (a.id != id) {
            continue;
        }
        auto copy = a;
        copy.launch_options = selected_.value(QStringLiteral("launch")).toString().toStdString();
        const auto plan = perflens::apps::compose_launch(
            copy, launcher_.toStdString(), copy.launch_options,
            selected_.value(QStringLiteral("gamemode")).toBool());
        return QString::fromStdString(plan.command);
    }
    return {};
}

bool CaptureHubModel::copyText(const QString& text) {
    if (text.isEmpty()) {
        return false;
    }
    QGuiApplication::clipboard()->setText(text);
    copied_ = QStringLiteral("Copiado");
    emit copiedChanged();
    QTimer::singleShot(1800, this, [this] {
        copied_.clear();
        emit copiedChanged();
    });
    return true;
}

bool CaptureHubModel::copyCommand() {
    return copyText(compose());
}

bool CaptureHubModel::addNative(const QString& name, const QString& path, const QString& notes) {
    auto n = perflens::apps::native_application(name.toStdString(), path.toStdString(), notes.toStdString());
    if (!n) {
        return false;
    }
    apps_.push_back(*n);
    std::string error;
    perflens::apps::save_registry(apps_, error);
    filter();
    select(QString::fromStdString(n->id));
    return true;
}

void CaptureHubModel::applyHeroic(const perflens::apps::HeroicIntegration& st) {
    QVariantMap m;
    m.insert(QStringLiteral("prefix"), QString::fromStdString(st.prefix));
    m.insert(QStringLiteral("wrapper"), QString::fromStdString(st.wrapper));
    m.insert(QStringLiteral("layer"), QString::fromStdString(st.layer_dir));
    m.insert(QStringLiteral("version"), QString::fromStdString(st.version));
    m.insert(QStringLiteral("present"), st.present);
    m.insert(QStringLiteral("current"), st.current);
    m.insert(QStringLiteral("updateAvailable"), st.update_available);
    m.insert(QStringLiteral("sourceAvailable"), st.source_available);
    m.insert(QStringLiteral("detail"), QString::fromStdString(st.detail));
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    m.insert(QStringLiteral("supported"), true);
#else
    m.insert(QStringLiteral("supported"), false);
#endif
    heroic_ = std::move(m);
    emit heroicChanged();
}

void CaptureHubModel::refreshLive() {
    std::set<std::string> next;
    std::map<std::string, QVariantMap> live;
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    if (auto* cap = sessions_.frameCapture()) {
        const auto data = cap->trace(std::nullopt);
        std::map<std::string, QVariantList> streams;
        auto keyText = [](const perflens::frames::StreamKey& key) {
            const auto& [process, instance, device, queue] = key.first;
            return QString::number(process.first) + u'/' + QString::number(qulonglong(process.second)) + u'/'
                + QString::number(qulonglong(instance)) + u'/' + QString::number(qulonglong(device)) + u'/'
                + QString::number(qulonglong(queue)) + u'/' + QString::number(qulonglong(key.second));
        };
        QVariantMap diagnosis;
        diagnosis.insert(QStringLiteral("datagrams"), qulonglong(data.datagrams));
        diagnosis.insert(QStringLiteral("accepted"), qulonglong(data.received));
        diagnosis.insert(QStringLiteral("rejected"), qulonglong(data.invalid));
        diagnosis.insert(QStringLiteral("losses"), qulonglong(data.missing + data.dropped));
        diagnosis.insert(QStringLiteral("socket"), QString::fromStdString(cap->socket_path()));
        diagnosis.insert(QStringLiteral("socketAccessible"),
                         QFileInfo::exists(QString::fromStdString(cap->socket_path())));
        diagnosis_ = diagnosis;
        for (const auto& s : data.streams) {
            if (s.count == 0 || s.inactive || s.ended) continue;
            const auto sep = s.name.find(" · ");
            const auto id = sep == std::string::npos ? std::string{} : s.name.substr(0, sep);
            if (!perflens::apps::valid_app_id(id)) continue;
            next.insert(id);
            const auto key = keyText(s.key);
            streams[id].append(QVariantMap{
                {QStringLiteral("key"), key},
                {QStringLiteral("label"), QString::fromStdString(s.name.substr(sep + 3))},
                {QStringLiteral("fps"), s.mean_ms > 0 ? QVariant(s.fps) : QVariant()},
                {QStringLiteral("frametime"), s.mean_ms > 0 ? QVariant(s.mean_ms) : QVariant()},
                {QStringLiteral("duration"), s.last > s.first ? QVariant((s.last - s.first) / 1e9) : QVariant()},
                {QStringLiteral("losses"), qulonglong(s.missing + s.dropped)},
                {QStringLiteral("count"), qulonglong(s.count)}});
        }
        for (auto& [id, list] : streams) {
            QVariantMap row{{QStringLiteral("streams"), list}};
            auto chosen = stream_choice_.contains(id) ? stream_choice_[id] : QString();
            int index = 0;
            if (!chosen.isEmpty()) {
                for (int i = 0; i < list.size(); ++i)
                    if (list[i].toMap().value(QStringLiteral("key")).toString() == chosen) index = i;
            }
            const auto one = list.value(index).toMap();
            row.insert(QStringLiteral("stream"), one.value(QStringLiteral("key")));
            row.insert(QStringLiteral("streamIndex"), index);
            row.insert(QStringLiteral("ambiguous"), list.size() > 1);
            row.insert(QStringLiteral("fps"), one.value(QStringLiteral("fps")));
            row.insert(QStringLiteral("frametime"), one.value(QStringLiteral("frametime")));
            row.insert(QStringLiteral("duration"), one.value(QStringLiteral("duration")));
            row.insert(QStringLiteral("losses"), one.value(QStringLiteral("losses")));
            live[id] = std::move(row);
        }
    } else {
        diagnosis_.clear();
    }
#endif
    const bool ids_changed = next != live_ids_;
    live_ids_ = std::move(next);
    live_by_id_ = std::move(live);
    if (ids_changed) filter();
    publishLive();
}

void CaptureHubModel::publishLive() {
    const auto id = selected_.value(QStringLiteral("id")).toString().toStdString();
    capture_ = live_by_id_.contains(id) ? live_by_id_[id] : QVariantMap{};
    emit liveChanged();
}

void CaptureHubModel::selectStream(const QString& key) {
    const auto id = selected_.value(QStringLiteral("id")).toString().toStdString();
    if (id.empty()) return;
    stream_choice_[id] = key;
    publishLive();
}

bool CaptureHubModel::startCaptureRecording() {
    const auto id = selected_.value(QStringLiteral("id")).toString();
    const auto name = selected_.value(QStringLiteral("name")).toString();
    if (id.isEmpty()) return false;
    return sessions_.startRecording(name, {}, id, {});
}

bool CaptureHubModel::repairHeroic() {
    return installHeroic();
}

bool CaptureHubModel::installHeroic() {
    if (busy_) return false;
    std::string error;
    const auto [wrapper, layer] = heroicSource();
    const bool ok = perflens::apps::install_heroic_integration(wrapper, layer, perflens::core::kAppVersion, error);
    applyHeroic(perflens::apps::inspect_heroic_integration(perflens::core::kAppVersion, wrapper, layer));
    filter();
    if (!ok) { status_ = QString::fromStdString(error); emit busyChanged(); }
    return ok;
}

bool CaptureHubModel::removeHeroic() {
    if (busy_) return false;
    std::string error;
    const bool ok = perflens::apps::remove_heroic_integration(error);
    const auto [wrapper, layer] = heroicSource();
    applyHeroic(perflens::apps::inspect_heroic_integration(perflens::core::kAppVersion, wrapper, layer));
    filter();
    if (!ok) { status_ = QString::fromStdString(error); emit busyChanged(); }
    return ok;
}
