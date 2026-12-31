#include "core/Version.hpp"
#include "FrameTraceSmoke.hpp"
#include "scripting/WorkerHost.hpp"
#include "ui/models/CommandController.hpp"
#include "ui/models/ScriptStudioController.hpp"
#include "ui/models/SessionController.hpp"
#include "ui/models/FrameTraceModel.hpp"
#include "ui/models/CaptureHubModel.hpp"
#include "ui/models/SessionLibraryModel.hpp"
#include "ui/models/PerformanceComparisonModel.hpp"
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
              << "  --capture-hub  Abre o Capture Hub.\n"
              << "  --session-library  Abre a Session Library.\n"
              << "  --migrate-sessions Migra o banco de sessões para o schema atual, com backup prévio.\n"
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
    bool open_trace = false, trace_smoke = false, open_hub = false, open_library = false;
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
        if (arg == "--capture-hub") {
            open_hub = true;
            continue;
        }
        if (arg == "--session-library") {
            open_library = true;
            continue;
        }
        if (arg == "--migrate-sessions") {
            // Pedido explícito: o armazenamento faz o backup antes de migrar.
            ::setenv("PERFLENS_MIGRATE_SESSIONS", "1", 1);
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

    if (QLocale().language() == QLocale::C)
        QLocale::setDefault(QLocale(QLocale::Portuguese, QLocale::Brazil));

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
    CaptureHubModel captureHub(sessions);
    SessionLibraryModel sessionLibrary(sessions, captureHub);
    PerformanceComparisonModel comparison(sessions.recorder()->store());
    QObject::connect(&sessionLibrary, &SessionLibraryModel::comparisonRequested, &comparison,
                     [&](const QStringList& ids, const QString& reference, const QVariantList& catalog,
                         const QString& stream) {
                         comparison.open(ids, reference, catalog, stream);
                         sessions.setOverlay(QStringLiteral("performance"));
                     });
    QObject::connect(&sessions, &SessionController::overlayChanged, &comparison, [&] {
        if (sessions.overlay() != QStringLiteral("performance")) comparison.close();
    });
    if (const auto& backup = sessions.recorder()->store().migration_backup(); !backup.empty()) {
        std::clog << "Banco de sessões migrado. Backup: " << backup << '\n';
    }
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
    telemetry.setGraphicProfile(settings.graphicProfile());
    telemetry.setSessions(&sessions);

    QObject::connect(&settings, &SettingsController::intervalMsChanged, &telemetry, [&] {
        telemetry.setIntervalMs(settings.collectionIntervalMs());
    });
    QObject::connect(&settings, &SettingsController::graphicProfileChanged, &telemetry, [&] {
        telemetry.setIntervalMs(settings.collectionIntervalMs());
        telemetry.setGraphicProfile(settings.graphicProfile());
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
    engine.rootContext()->setContextProperty(QStringLiteral("captureHub"), &captureHub);
    engine.rootContext()->setContextProperty(QStringLiteral("sessionLibrary"), &sessionLibrary);
    engine.rootContext()->setContextProperty(QStringLiteral("performanceComparison"), &comparison);
    engine.rootContext()->setContextProperty(QStringLiteral("luaStudio"), &lua_studio);
    engine.rootContext()->setContextProperty(QStringLiteral("commands"), &commands);
    engine.rootContext()->setContextProperty(QStringLiteral("processModel"), telemetry.processes());
    engine.rootContext()->setContextProperty(QStringLiteral("appVersion"),
                                             QString::fromUtf8(perflens::core::kAppVersion));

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
        if (mode.size() == 1 && QStringLiteral("ABCDEFGH").contains(mode)) {
            frameTraceProfile(*window, commands, sessions, settings, frameTrace, mode);
        } else {
            const auto id = qEnvironmentVariable("PERFLENS_FRAME_TRACE_TEST_SESSION");
            if (!id.isEmpty()) frameTrace.setSource(id);
            frameTraceSmoke(*window, commands, sessions, settings, frameTrace, demo,
                            qEnvironmentVariable("PERFLENS_FRAME_TRACE_SCREENSHOTS"));
        }
    } else if (open_trace) {
        commands.execute(QStringLiteral("frames.trace"));
    } else if (open_hub) {
        commands.execute(QStringLiteral("frames.hub"));
        // Verificação de layout: grava uma captura da janela e termina.
        const auto shot = qEnvironmentVariable("PERFLENS_CAPTURE_HUB_SCREENSHOT");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!shot.isEmpty() && window) {
            const auto pick = qEnvironmentVariable("PERFLENS_CAPTURE_HUB_SELECT");
            QTimer::singleShot(1500, window, [&captureHub, pick] {
                if (pick == QStringLiteral("components")) captureHub.setShowComponents(true);
                else if (!pick.isEmpty()) captureHub.select(pick);
            });
            QTimer::singleShot(3000, window, [window, shot] {
                const bool ok = window->grabWindow().save(shot);
                QCoreApplication::exit(ok ? 0 : 1);
            });
        }
    } else if (open_library) {
        commands.execute(QStringLiteral("session.library"));
        // Verificação de layout: grava uma captura da janela e termina.
        const auto shot = qEnvironmentVariable("PERFLENS_LIBRARY_SCREENSHOT");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        if (!shot.isEmpty() && window) {
            const auto size = qEnvironmentVariable("PERFLENS_LIBRARY_SIZE").split(QLatin1Char('x'));
            if (size.size() == 2) window->resize(size[0].toInt(), size[1].toInt());
            const auto steps = qEnvironmentVariable("PERFLENS_LIBRARY_SCRIPT").split(QLatin1Char(';'), Qt::SkipEmptyParts);
            QTimer::singleShot(1500, window, [&sessionLibrary, &settings, &commands, &sessions, window, steps] {
                for (const auto& step : steps) {
                    const auto arg = step.section(QLatin1Char('='), 1);
                    if (step.startsWith(QLatin1String("select="))) sessionLibrary.select(arg);
                    else if (step.startsWith(QLatin1String("mark="))) sessionLibrary.toggleMark(arg);
                    else if (step.startsWith(QLatin1String("query="))) sessionLibrary.setQuery(arg);
                    else if (step.startsWith(QLatin1String("scope="))) sessionLibrary.setScope(arg);
                    else if (step.startsWith(QLatin1String("app="))) sessionLibrary.setApplication(arg);
                    else if (step.startsWith(QLatin1String("toggle="))) sessionLibrary.toggleGroup(arg);
                    else if (step == QLatin1String("storage")) {
                        auto* status = window->findChild<QObject*>(QStringLiteral("sessionStorageStatus"));
                        auto* record = window->findChild<QObject*>(QStringLiteral("sessionRecord"));
                        const auto expected = qEnvironmentVariable("PERFLENS_EXPECT_STORAGE");
                        if (!status || !record || !status->property("visible").toBool()
                            || record->property("enabled").toBool() || sessions.exclusive()
                            || (!expected.isEmpty() && sessions.storageState() != expected)) {
                            std::cerr << "Indicador de sessões inesperado.\n";
                            QCoreApplication::exit(1);
                            return;
                        }
                        QMetaObject::invokeMethod(status, "activated");
                    } else if (step == QLatin1String("technical")) {
                        if (auto* toggle = window->findChild<QObject*>(QStringLiteral("sessionStorageTechnical")))
                            QMetaObject::invokeMethod(toggle, "activated");
                    } else if (step == QLatin1String("compare")) {
                        if (sessions.demonstration()) commands.execute(QStringLiteral("session.compare"));
                        else sessionLibrary.compareMarked();
                    } else if (step.startsWith(QLatin1String("comparisonTab="))) {
                        QTimer::singleShot(400, window, [window, arg] {
                            if (auto* page = window->findChild<QObject*>(QStringLiteral("performanceComparisonPage")))
                                page->setProperty("tab", arg.toInt());
                        });
                    } else if (step == QLatin1String("core")) {
                        commands.setCoreOpen(true);
                    } else if (step == QLatin1String("lua")) {
                        commands.execute(QStringLiteral("lua.open"));
                    } else if (step == QLatin1String("palette")) {
                        commands.execute(QStringLiteral("palette.open"));
                    } else if (step == QLatin1String("overview")) {
                        sessions.setOverlay(QString());
                    } else if (step.startsWith(QLatin1String("panel="))) {
                        const QStringList panels{QStringLiteral("cpu"), QStringLiteral("gpu"), QStringLiteral("memory"),
                            QStringLiteral("storage"), QStringLiteral("network"), QStringLiteral("processes"),
                            QStringLiteral("sensors"), QStringLiteral("system")};
                        if (panels.contains(arg)) {
                            sessions.setOverlay(QString());
                            commands.execute(QStringLiteral("view.") + arg);
                        }
                    }
                    else if (step.startsWith(QLatin1String("mode="))) {
                        // A seleção repõe o modo de detalhe; aplica depois de ela assentar.
                        QTimer::singleShot(700, window, [&sessionLibrary, window, arg] {
                            auto* page = window->findChild<QObject*>(QStringLiteral("sessionLibraryPage"));
                            if (!page) return;
                            if (arg == QLatin1String("associate")) {
                                // Mesmo caminho dos botões: seleção múltipla ou sessão aberta.
                                QStringList ids;
                                for (const auto& mark : sessionLibrary.marked())
                                    ids.push_back(mark.toMap().value(QStringLiteral("id")).toString());
                                if (ids.isEmpty()) ids.push_back(sessionLibrary.currentId());
                                QMetaObject::invokeMethod(page, "openAssociate",
                                                          Q_ARG(QVariant, QVariant::fromValue(ids)));
                            } else {
                                page->setProperty("mode", arg);
                            }
                        });
                    } else if (step.startsWith(QLatin1String("scroll="))) {
                        if (auto* panel = window->findChild<QObject*>(QStringLiteral("sessionLibraryDetail")))
                            panel->setProperty("contentY", arg.toInt());
                    } else if (step == QLatin1String("dark") || step == QLatin1String("light")) {
                        settings.setDark(step == QLatin1String("dark"));
                    }
                }
            });
            QTimer::singleShot(3500, window, [window, shot] {
                const bool ok = window->grabWindow().save(shot);
                QCoreApplication::exit(ok ? 0 : 1);
            });
        }
    }

    if (overhead_seconds > 0) {
        auto* ticker = new QTimer(&app);
        ticker->setInterval(overhead_seconds >= 60 ? 60000 : 10000);
        QObject::connect(ticker, &QTimer::timeout, &telemetry, [&] {
            const auto inst = telemetry.instrumentation();
            std::cerr << "overhead"
                      << " cpu=" << inst.value(QStringLiteral("selfCpu")).toDouble()
                      << " rss=" << inst.value(QStringLiteral("selfRss")).toDouble()
                      << " pss=" << inst.value(QStringLiteral("selfPss")).toDouble()
                      << " write=" << inst.value(QStringLiteral("selfWrite")).toDouble()
                      << " write_s=" << inst.value(QStringLiteral("selfWritePerS")).toDouble()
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
            const auto threads = inst.value(QStringLiteral("threads")).toList();
            for (const auto& t : threads) {
                const auto m = t.toMap();
                std::cerr << " thr=" << m.value(QStringLiteral("name")).toString().toStdString()
                          << ":" << m.value(QStringLiteral("cpu")).toDouble();
            }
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
