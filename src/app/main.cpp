#include "core/Version.hpp"
#include "FrameTraceSmoke.hpp"
#include "scripting/WorkerHost.hpp"
#include "ui/models/CommandController.hpp"
#include "ui/models/ScriptStudioController.hpp"
#include "ui/models/SessionController.hpp"
#include "ui/models/FrameTraceModel.hpp"
#include "ui/models/SettingsController.hpp"
#include "ui/models/TelemetryController.hpp"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlError>
#include <QLocale>
#include <QQuickStyle>
#include <QTranslator>
#include <QUrl>

#include <QTimer>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <unistd.h>

namespace {

void print_usage() {
    std::cout << "perflens. — Linux Performance Instrumentation\n"
              << "Uso: perflens [--demo] [--overhead N] [--help]\n"
              << "  --demo         Provedor de demonstração (dados sintéticos, rotulados).\n"
              << "  --frame-trace  Abre a ferramenta Frame Trace.\n"
              << "  --overhead N   Corre N segundos e imprime instrumentação no stderr.\n"
              << "  --help         Mostra esta ajuda.\n";
}

} // namespace

int main(int argc, char* argv[]) {
    if (geteuid() == 0) {
        std::cerr << "PerfLens recusa execução como root.\n";
        return 2;
    }

    bool demo = false;
    bool open_trace = false, trace_smoke = false;
    int overhead_seconds = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage();
            return 0;
        }
        if (arg == "--demo") {
            demo = true;
            continue;
        }
        if (arg == "--frame-trace" || arg == "--frame-trace-smoke") {
            open_trace = true;
            trace_smoke = arg == "--frame-trace-smoke";
            continue;
        }
        if (arg == "--overhead") {
            if (i + 1 >= argc) {
                std::cerr << "--overhead requer um número de segundos.\n";
                return 1;
            }
            overhead_seconds = std::max(1, std::atoi(argv[++i]));
            continue;
        }
        std::cerr << "Argumento desconhecido: " << arg << "\n";
        print_usage();
        return 1;
    }

    if (const char* env_demo = std::getenv("PERFLENS_DEMO")) {
        const std::string value = env_demo;
        if (value == "1" || value == "true" || value == "yes") {
            demo = true;
        }
    }

    qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");

    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("perflens"));
    app.setOrganizationDomain(QStringLiteral("perflens.local"));
    app.setApplicationName(QStringLiteral("perflens"));
    app.setApplicationDisplayName(QStringLiteral("perflens."));
    app.setApplicationVersion(QString::fromUtf8(perflens::core::kAppVersion));
    app.setWindowIcon(QIcon(QStringLiteral(":/qt/qml/PerfLens/icons/perflens.svg")));
    if (app.windowIcon().isNull()) {
        app.setWindowIcon(QIcon(QStringLiteral(":/qt/qml/PerfLens/resources/icons/perflens.svg")));
    }

    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QTranslator translator;
    const QString i18n_dir = QStringLiteral(":/qt/qml/PerfLens/i18n");
    if (translator.load(QLocale(), QStringLiteral("perflens"), QStringLiteral("_"), i18n_dir)
        || translator.load(QLocale(), QStringLiteral("perflens"), QStringLiteral("_"),
                           QCoreApplication::applicationDirPath() + QStringLiteral("/translations"))) {
        app.installTranslator(&translator);
    }

    SettingsController settings;
    SessionController sessions(demo);
    FrameTraceModel frameTrace(sessions);
    TelemetryController telemetry(demo);
    ScriptStudioController lua_studio;
    CommandController commands;
    lua_studio.setTelemetry(&telemetry);
    lua_studio.setSessions(&sessions);
    commands.bind(&settings, &sessions, &telemetry, &lua_studio);
    const auto worker = perflens::scripting::resolve_worker_binary(
        QCoreApplication::applicationDirPath().toStdString(),
        QCoreApplication::applicationFilePath().toStdString());
    lua_studio.setWorkerBinary(QString::fromStdString(worker));
    settings.setDemonstration(demo);
    frameTrace.setTelemetry(&telemetry);
    telemetry.setIntervalMs(settings.collectionIntervalMs());
    telemetry.setSessions(&sessions);

    QObject::connect(&settings, &SettingsController::intervalMsChanged, &telemetry, [&] {
        telemetry.setIntervalMs(settings.collectionIntervalMs());
    });
    QObject::connect(&settings, &SettingsController::graphicProfileChanged, &telemetry, [&] {
        telemetry.setIntervalMs(settings.collectionIntervalMs());
    });
    telemetry.setBackgroundCollection(settings.backgroundCollection());
    QObject::connect(&settings, &SettingsController::backgroundCollectionChanged, &telemetry, [&] {
        telemetry.setBackgroundCollection(settings.backgroundCollection());
    });
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &telemetry,
                     [&](Qt::ApplicationState state) {
                         telemetry.setUiActive(state == Qt::ApplicationActive);
                     });

    telemetry.start();
    if (std::getenv("PERFLENS_BENCH_RECORD")) {
        QTimer::singleShot(2000, &sessions, [&] {
            sessions.startRecording(QStringLiteral("bench"), QString(), QString(), QString());
        });
    }

    QQmlApplicationEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/qt/qml"));
    engine.addImportPath(QCoreApplication::applicationDirPath());
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    engine.rootContext()->setContextProperty(QStringLiteral("telemetry"), &telemetry);
    engine.rootContext()->setContextProperty(QStringLiteral("session"), &sessions);
    engine.rootContext()->setContextProperty(QStringLiteral("frameTrace"), &frameTrace);
    engine.rootContext()->setContextProperty(QStringLiteral("luaStudio"), &lua_studio);
    engine.rootContext()->setContextProperty(QStringLiteral("commands"), &commands);
    engine.rootContext()->setContextProperty(QStringLiteral("processModel"), telemetry.processes());
    engine.rootContext()->setContextProperty(QStringLiteral("appVersion"),
                                             QString::fromUtf8(perflens::core::kAppVersion));
    engine.rootContext()->setContextProperty(QStringLiteral("appSubtitle"),
                                             QString::fromUtf8(perflens::core::kAppSubtitle));

    QObject::connect(&engine, &QQmlEngine::warnings, [](const QList<QQmlError>& warnings) {
        for (const auto& warning : warnings) {
            std::cerr << warning.toString().toStdString() << "\n";
        }
    });

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);

    engine.loadFromModule("PerfLens", "Main");
    if (engine.rootObjects().isEmpty()) {
        std::cerr << "Falha ao carregar a interface QML.\n";
        QQmlComponent probe(&engine);
        probe.loadFromModule("PerfLens", "Main");
        for (const auto& error : probe.errors()) {
            std::cerr << error.toString().toStdString() << "\n";
        }
        return 1;
    }

    if (trace_smoke) {
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!window) return 1;
        const auto mode = qEnvironmentVariable("PERFLENS_FRAME_TRACE_PROFILE");
        if (mode.size() == 1 && QStringLiteral("ABCDEFG").contains(mode)) {
            frameTraceProfile(*window, commands, sessions, frameTrace, mode);
        } else {
            const auto id = qEnvironmentVariable("PERFLENS_FRAME_TRACE_TEST_SESSION");
            if (!id.isEmpty()) frameTrace.setSource(id);
            frameTraceSmoke(*window, commands, sessions, settings, frameTrace, demo,
                            qEnvironmentVariable("PERFLENS_FRAME_TRACE_SCREENSHOTS"));
        }
    } else if (open_trace) {
        commands.execute(QStringLiteral("frames.trace"));
    }

    if (overhead_seconds > 0) {
        auto* ticker = new QTimer(&app);
        ticker->setInterval(10000);
        QObject::connect(ticker, &QTimer::timeout, &telemetry, [&] {
            const auto inst = telemetry.instrumentation();
            std::cerr << "overhead"
                      << " cpu=" << inst.value(QStringLiteral("selfCpu")).toDouble()
                      << " rss=" << inst.value(QStringLiteral("selfRss")).toDouble()
                      << " collect_ms=" << inst.value(QStringLiteral("totalMs")).toDouble()
                      << " engine_ms=" << inst.value(QStringLiteral("engineMs")).toDouble()
                      << " lua_ms=" << inst.value(QStringLiteral("luaMs")).toDouble()
                      << " qml_ms=" << inst.value(QStringLiteral("qmlApplyMs")).toDouble()
                      << " lag_ms=" << inst.value(QStringLiteral("lagMs")).toDouble()
                      << " dropped=" << inst.value(QStringLiteral("dropped")).toULongLong()
                      << " stored=" << inst.value(QStringLiteral("storedSamples")).toInt()
                      << " isolation=" << (lua_studio.isolationOk() ? 1 : 0)
                      << " isolation_detail=" << lua_studio.isolationDetail().toStdString()
                      << " wal=" << sessions.persistStats().value(QStringLiteral("walBytes")).toULongLong()
                      << " rec_dropped=" << sessions.persistStats().value(QStringLiteral("dropped")).toULongLong()
                      << " exclusive=" << (sessions.exclusive() ? 1 : 0)
                      << " rec_state=" << sessions.recorderState().toStdString()
                      << " rec_err=" << sessions.lastError().toStdString()
                      << " snaps_txn=" << sessions.persistStats().value(QStringLiteral("snapshotsPerTxn")).toInt()
                      << " txn_s=" << sessions.persistStats().value(QStringLiteral("txnPerS")).toDouble()
                      << " ckpt=" << sessions.persistStats().value(QStringLiteral("checkpointResult")).toString().toStdString()
                      << " wal_pend=" << sessions.persistStats().value(QStringLiteral("walPending")).toInt()
                      << " amp=" << sessions.persistStats().value(QStringLiteral("writeAmp")).toDouble();
            const auto cols = inst.value(QStringLiteral("collectors")).toList();
            for (const auto& c : cols) {
                const auto m = c.toMap();
                std::cerr << " " << m.value(QStringLiteral("id")).toString().toStdString()
                          << "=" << m.value(QStringLiteral("ms")).toDouble()
                          << (m.value(QStringLiteral("ran")).toBool() ? "" : "*");
            }
            std::cerr << "\n";
        });
        ticker->start();
        QTimer::singleShot(overhead_seconds * 1000, &app, &QGuiApplication::quit);
    }

    return app.exec();
}
