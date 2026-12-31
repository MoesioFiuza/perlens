#include "CommandController.hpp"

#include "ScriptStudioController.hpp"
#include "SessionController.hpp"
#include "SettingsController.hpp"
#include "TelemetryController.hpp"

#include <QStringList>

CommandController::CommandController(QObject* parent)
    : QObject(parent) {}

void CommandController::bind(SettingsController* settings, SessionController* sessions,
                             TelemetryController* telemetry, ScriptStudioController* lua) {
    settings_ = settings;
    sessions_ = sessions;
    telemetry_ = telemetry;
    lua_ = lua;
    if (settings_) {
        QObject::connect(settings_, &SettingsController::darkChanged, this, [this] { rebuild(); });
        QObject::connect(settings_, &SettingsController::reduceMotionChanged, this, [this] { rebuild(); });
        QObject::connect(settings_, &SettingsController::backgroundCollectionChanged, this, [this] { rebuild(); });
        QObject::connect(settings_, &SettingsController::graphicProfileChanged, this, [this] { rebuild(); });
    }
    if (sessions_) {
        QObject::connect(sessions_, &SessionController::recordingChanged, this, [this] { rebuild(); });
        QObject::connect(sessions_, &SessionController::overlayChanged, this, [this] { rebuild(); });
        QObject::connect(sessions_, &SessionController::replayChanged, this, [this] { rebuild(); });
    }
    if (lua_) {
        QObject::connect(lua_, &ScriptStudioController::openChanged, this, [this] { rebuild(); });
    }
    rebuild();
}

QVariantMap CommandController::make(const QString& id, const QString& title, const QString& category,
                                    const QString& shortcut, bool enabled) const {
    QVariantMap m;
    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("title"), title);
    m.insert(QStringLiteral("category"), category);
    m.insert(QStringLiteral("shortcut"), shortcut);
    m.insert(QStringLiteral("enabled"), enabled);
    return m;
}

void CommandController::rebuild() {
    const auto rec = sessions_ ? sessions_->recorderState() : QString();
    const bool recording = rec == QLatin1String("recording");
    const bool paused = rec == QLatin1String("paused");
    const bool idle = !recording && !paused && rec != QLatin1String("finalizing");
    catalog_.clear();
    catalog_.push_back(make(QStringLiteral("capture.record"), QObject::tr("Gravar"),
                            QObject::tr("Captura"), QStringLiteral("R"), idle && sessions_ && sessions_->exclusive()));
    catalog_.push_back(make(QStringLiteral("capture.pause"), QObject::tr("Pausar gravação"),
                            QObject::tr("Captura"), QString(), recording));
    catalog_.push_back(make(QStringLiteral("capture.resume"), QObject::tr("Retomar gravação"),
                            QObject::tr("Captura"), QString(), paused));
    catalog_.push_back(make(QStringLiteral("capture.stop"), QObject::tr("Parar"),
                            QObject::tr("Captura"), QString(), recording || paused));
    catalog_.push_back(make(QStringLiteral("capture.marker"), QObject::tr("Marcador"),
                            QObject::tr("Captura"), QString(), recording || paused));
    catalog_.push_back(make(QStringLiteral("session.library"), QObject::tr("Sessões"),
                            QObject::tr("Sessão"), QString(), true));
    catalog_.push_back(make(QStringLiteral("session.compare"), QObject::tr("Comparar sessões"),
                            QObject::tr("Sessão"), QString(), true));
    catalog_.push_back(make(QStringLiteral("lua.open"), QObject::tr("Lua Studio"),
                            QObject::tr("Ferramentas"), QString(), true));
    catalog_.push_back(make(QStringLiteral("frames.trace"), QObject::tr("Frame Trace"),
                            QObject::tr("Ferramentas"), QString(), sessions_ != nullptr));
    catalog_.push_back(make(QStringLiteral("frames.hub"), QObject::tr("Capture Hub"),
                            QObject::tr("Ferramentas"), QString(), sessions_ != nullptr));
    catalog_.push_back(make(QStringLiteral("collect.pause"),
                            telemetry_ && telemetry_->collectionPaused() ? QObject::tr("Retomar coleta")
                                                                        : QObject::tr("Pausar coleta"),
                            QObject::tr("Sistema"), QString(), telemetry_ != nullptr));
    catalog_.push_back(make(QStringLiteral("collect.background"), QObject::tr("Coleta em segundo plano"),
                            QObject::tr("Sistema"), QString(), settings_ != nullptr));
    catalog_.push_back(make(QStringLiteral("collect.graphic"),
                            settings_ && settings_->graphicProfile() ? QObject::tr("Perfil padrão")
                                                                     : QObject::tr("Perfil gráfico"),
                            QObject::tr("Sistema"), QString(), settings_ != nullptr));
    catalog_.push_back(make(QStringLiteral("view.theme"),
                            settings_ && settings_->dark() ? QObject::tr("Tema claro") : QObject::tr("Tema escuro"),
                            QObject::tr("Vista"), QStringLiteral("Ctrl+L"), settings_ != nullptr));
    catalog_.push_back(make(QStringLiteral("view.motion"),
                            settings_ && settings_->reduceMotion() ? QObject::tr("Animações")
                                                                  : QObject::tr("Movimento reduzido"),
                            QObject::tr("Vista"), QString(), settings_ != nullptr));
    catalog_.push_back(make(QStringLiteral("view.overview"), QObject::tr("Visão geral"),
                            QObject::tr("Vista"), QStringLiteral("1"), true));
    catalog_.push_back(make(QStringLiteral("view.cpu"), QObject::tr("Processador"),
                            QObject::tr("Vista"), QStringLiteral("2"), true));
    catalog_.push_back(make(QStringLiteral("view.gpu"), QObject::tr("GPU"),
                            QObject::tr("Vista"), QStringLiteral("3"), true));
    catalog_.push_back(make(QStringLiteral("view.memory"), QObject::tr("Memória"),
                            QObject::tr("Vista"), QStringLiteral("4"), true));
    catalog_.push_back(make(QStringLiteral("view.storage"), QObject::tr("Armazenamento"),
                            QObject::tr("Vista"), QStringLiteral("5"), true));
    catalog_.push_back(make(QStringLiteral("view.network"), QObject::tr("Rede"),
                            QObject::tr("Vista"), QStringLiteral("6"), true));
    catalog_.push_back(make(QStringLiteral("view.processes"), QObject::tr("Processos"),
                            QObject::tr("Vista"), QStringLiteral("7"), true));
    catalog_.push_back(make(QStringLiteral("view.sensors"), QObject::tr("Sensores"),
                            QObject::tr("Vista"), QStringLiteral("8"), true));
    catalog_.push_back(make(QStringLiteral("view.system"), QObject::tr("Sistema"),
                            QObject::tr("Vista"), QStringLiteral("9"), true));
    catalog_.push_back(make(QStringLiteral("palette.open"), QObject::tr("Paleta de comandos"),
                            QObject::tr("Ferramentas"), QStringLiteral("Ctrl+K"), true));
    refreshMatches();
}

void CommandController::refreshMatches() {
    matches_.clear();
    const auto q = query_.trimmed().toLower();
    for (const auto& row : catalog_) {
        const auto m = row.toMap();
        if (!m.value(QStringLiteral("enabled")).toBool()) {
            continue;
        }
        if (q.isEmpty()
            || m.value(QStringLiteral("title")).toString().toLower().contains(q)
            || m.value(QStringLiteral("id")).toString().toLower().contains(q)
            || m.value(QStringLiteral("category")).toString().toLower().contains(q)) {
            matches_.push_back(row);
        }
    }
    if (highlight_ >= matches_.size()) {
        highlight_ = matches_.isEmpty() ? 0 : matches_.size() - 1;
    }
    emit matchesChanged();
    emit highlightChanged();
}

void CommandController::setCoreOpen(bool on) {
    if (core_open_ == on) {
        return;
    }
    core_open_ = on;
    emit coreOpenChanged();
}

void CommandController::setPaletteOpen(bool on) {
    if (palette_open_ == on) {
        return;
    }
    palette_open_ = on;
    if (on) {
        query_.clear();
        highlight_ = 0;
        rebuild();
        emit queryChanged();
    }
    emit paletteOpenChanged();
}

void CommandController::setQuery(const QString& q) {
    if (query_ == q) {
        return;
    }
    query_ = q;
    highlight_ = 0;
    emit queryChanged();
    refreshMatches();
}

void CommandController::setHighlight(int i) {
    if (matches_.isEmpty()) {
        highlight_ = 0;
        emit highlightChanged();
        return;
    }
    const int n = static_cast<int>(matches_.size());
    int v = i % n;
    if (v < 0) {
        v += n;
    }
    if (highlight_ == v) {
        return;
    }
    highlight_ = v;
    emit highlightChanged();
}

void CommandController::moveHighlight(int delta) {
    setHighlight(highlight_ + delta);
}

void CommandController::executeHighlighted() {
    if (highlight_ < 0 || highlight_ >= matches_.size()) {
        return;
    }
    execute(matches_.at(highlight_).toMap().value(QStringLiteral("id")).toString());
}

void CommandController::execute(const QString& id) {
    if (id == QLatin1String("capture.record") && sessions_) {
        if (!sessions_->exclusive()) {
            setPaletteOpen(false);
            setCoreOpen(false);
            return;
        }
        sessions_->startRecording(telemetry_ && telemetry_->demonstration() ? QStringLiteral("Demo")
                                                                            : QStringLiteral("Sessão"),
                                  QString(), QString(), QString());
    } else if (id == QLatin1String("capture.pause") && sessions_) {
        sessions_->pauseRecording();
    } else if (id == QLatin1String("capture.resume") && sessions_) {
        sessions_->resumeRecording();
    } else if (id == QLatin1String("capture.stop") && sessions_) {
        sessions_->stopRecording();
    } else if (id == QLatin1String("capture.marker") && sessions_) {
        sessions_->addMarker(QStringLiteral("custom"), QStringLiteral("Marcador"), QString());
    } else if (id == QLatin1String("session.library") && sessions_) {
        sessions_->setOverlay(sessions_->overlay() == QLatin1String("library") ? QString()
                                                                               : QStringLiteral("library"));
    } else if (id == QLatin1String("frames.trace") && sessions_) {
        sessions_->setOverlay(sessions_->overlay() == QLatin1String("frames") ? QString()
                                                                             : QStringLiteral("frames"));
    } else if (id == QLatin1String("frames.hub") && sessions_) {
        sessions_->setOverlay(sessions_->overlay() == QLatin1String("hub") ? QString()
                                                                          : QStringLiteral("hub"));
    } else if (id == QLatin1String("session.compare") && sessions_) {
        if (sessions_->demonstration()) {
            sessions_->compareFrames(QStringLiteral("demo:fps_gain"), QStringLiteral("demo:fps_gain"),
                                     QString(), QString(), 0, 0, 0, 0);
        } else {
            sessions_->setOverlay(QStringLiteral("library"));
        }
    } else if (id == QLatin1String("lua.open") && lua_) {
        lua_->setOpen(!lua_->open());
    } else if (id == QLatin1String("collect.pause") && telemetry_) {
        telemetry_->setPaused(!telemetry_->collectionPaused());
    } else if (id == QLatin1String("collect.background") && settings_) {
        settings_->setBackgroundCollection(!settings_->backgroundCollection());
    } else if (id == QLatin1String("collect.graphic") && settings_) {
        settings_->setGraphicProfile(!settings_->graphicProfile());
    } else if (id == QLatin1String("view.theme") && settings_) {
        settings_->toggleTheme();
    } else if (id == QLatin1String("view.motion") && settings_) {
        settings_->setReduceMotion(!settings_->reduceMotion());
    } else if (id == QLatin1String("view.overview")) {
        emit requestPanel(0);
    } else if (id == QLatin1String("view.cpu")) {
        emit requestPanel(1);
    } else if (id == QLatin1String("view.gpu")) {
        emit requestPanel(2);
    } else if (id == QLatin1String("view.memory")) {
        emit requestPanel(3);
    } else if (id == QLatin1String("view.storage")) {
        emit requestPanel(4);
    } else if (id == QLatin1String("view.network")) {
        emit requestPanel(5);
    } else if (id == QLatin1String("view.processes")) {
        emit requestPanel(6);
    } else if (id == QLatin1String("view.sensors")) {
        emit requestPanel(7);
    } else if (id == QLatin1String("view.system")) {
        emit requestPanel(8);
    } else if (id == QLatin1String("palette.open")) {
        setPaletteOpen(true);
        return;
    }
    setPaletteOpen(false);
    setCoreOpen(false);
}
