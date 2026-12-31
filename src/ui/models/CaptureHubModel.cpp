#include "CaptureHubModel.hpp"

#include "core/Version.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <chrono>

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
        apply(task_.get());
        busy_ = false;
        updateStatus();
        emit busyChanged();
        emit receiverChanged();
        poll_.stop();
    });
    QObject::connect(&sessions_, &SessionController::recordingChanged, this, [this] { emit receiverChanged(); });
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
    return m;
}

void CaptureHubModel::refresh() {
    if (busy_) {
        return;
    }
    busy_ = true;
    status_ = QStringLiteral("A descobrir");
    emit busyChanged();
    task_ = std::async(std::launch::async, [] {
        auto steam = perflens::apps::discover_steam();
        auto reg = perflens::apps::load_registry();
        return perflens::apps::merge_catalog(std::move(steam), reg);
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
    m.insert(QStringLiteral("origin"), a.origin == perflens::apps::Origin::Steam ? QStringLiteral("Steam")
                                                                                : QStringLiteral("Nativa"));
    using perflens::apps::Kind;
    const bool native = a.origin == perflens::apps::Origin::Native;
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
    const bool configured = a.gamemode || !a.launch_options.empty();
    m.insert(QStringLiteral("state"), configured ? QStringLiteral("Configurada")
                                      : native   ? QStringLiteral("Manual")
                                                 : QStringLiteral("Detectada"));
    return m;
}

void CaptureHubModel::select(const QString& id) {
    selected_.clear();
    for (const auto& a : apps_) {
        if (QString::fromStdString(a.id) == id) {
            selected_ = toVariant(a);
            describeSelected();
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

bool CaptureHubModel::copyCommand() {
    const auto cmd = compose();
    if (cmd.isEmpty()) {
        return false;
    }
    QGuiApplication::clipboard()->setText(cmd);
    copied_ = QStringLiteral("Copiado");
    emit copiedChanged();
    QTimer::singleShot(1800, this, [this] {
        copied_.clear();
        emit copiedChanged();
    });
    return true;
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
