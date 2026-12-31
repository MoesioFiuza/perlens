#pragma once

#include "ui/models/CommandController.hpp"
#include "ui/models/FrameTraceModel.hpp"
#include "ui/models/SessionController.hpp"
#include "ui/models/SettingsController.hpp"

#include <QDir>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickWindow>
#include <QTimer>
#include <chrono>
#include <iostream>

// Offscreen integration exercise. Does not launch a graphical workload or enable a layer.
inline void frameTraceSmoke(QQuickWindow& window, CommandController& commands, SessionController& session,
                           SettingsController& settings, FrameTraceModel& model, bool demo, QString output) {
    auto* timer = new QTimer(&window);
    auto stage = std::make_shared<unsigned>();
    auto retries = std::make_shared<unsigned>();
    QObject::connect(timer, &QTimer::timeout, &window, [&, timer, stage, retries, demo, output] {
        const auto fail = [&](const char* reason) {
            std::cerr << "frame-trace smoke: " << reason << " (etapa " << *stage << ")\n";
            timer->stop(); QCoreApplication::exit(1);
        };
        if (++*retries > 160) { fail("tempo limite"); return; }
        const auto next = [&] { *retries = 0; ++*stage; };
        const auto view = model.view();
        const bool draws = !view.value("plot").toList().isEmpty();
        const auto key = [&](int code) {
            QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, code, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &press);
            QCoreApplication::sendEvent(&window, &release);
        };
        switch (*stage) {
        case 0:
            commands.execute(QStringLiteral("frames.trace"));
            if (session.overlay() != "frames") { fail("registro de comandos"); return; }
            next(); return;
        case 1:
            if (view.isEmpty()) return;
            if (demo && model.source().isEmpty()) {
                if (model.streams().size() != 2 || model.selected().isEmpty() || !draws) return;
                next(); return;
            }
            if (!model.source().isEmpty() && !model.streams().isEmpty()) { next(); return; }
            if (!demo && model.source().isEmpty() && model.streams().isEmpty()) {
                *stage = 6; return; // unavailable state, no synthetic injection
            }
            return;
        case 2:
            if (!draws) return;
            model.follow(0);
            next(); return;
        case 3:
            if (!draws || view.value("to").toDouble() < 1) return;
            if (!model.source().isEmpty()) {
                model.exact();
                model.navigate(view.value("from").toDouble(), view.value("to").toDouble()/2);
            } else {
                model.navigate(0.1, 21.0);
            }
            next(); return;
        case 4:
            if (!draws || view.value("following").toBool()) return;
            if (view.value("exact").toBool()) { fail("resultado obsoleto"); return; }
            model.inspect((view.value("from").toDouble() + view.value("to").toDouble()) / 2);
            next(); return;
        case 5:
            if (view.value("inspect").toMap().isEmpty()) return;
            if (!model.source().isEmpty()) model.exact();
            {
                const auto events = view.value("events").toList();
                if (!events.isEmpty()) {
                    const auto ev = events.first().toMap();
                    model.investigate(ev.value("start").toDouble(), ev.value("duration").toDouble(),
                                      ev.value("kind").toInt(), 5);
                }
            }
            next(); return;
        case 6:
            if (!model.source().isEmpty() && !view.value("exact").toBool()) return;
            window.resize(960, 680);
            next(); return;
        case 7:
        case 8:
        case 9:
        case 10: {
            constexpr int sizes[][2]{{960,680},{1920,1080},{2560,1440},{3840,2160}};
            const auto idx = *stage-7;
            if (*retries == 1) {
                window.resize(sizes[idx][0],sizes[idx][1]);
                return;
            }
            if (*retries == 2) {
                settings.toggleTheme();
                return;
            }
            if (*retries == 3 && !output.isEmpty()) {
                QDir dir(output);
                if (!dir.exists() || !window.grabWindow().save(dir.filePath(
                    QStringLiteral("frame-trace-%1x%2-%3.png").arg(window.width()).arg(window.height())
                    .arg(settings.dark() ? "dark" : "light")))) { fail("captura offscreen"); return; }
            }
            next(); return;
        }
        case 11:
            key(Qt::Key_Escape);
            if (session.overlay() == "frames") { fail("Escape não fechou a ferramenta"); return; }
            next(); return;
        case 12:
            commands.execute(QStringLiteral("frames.trace"));
            next(); return;
        case 13:
            if (view.isEmpty()) return;
            commands.execute(QStringLiteral("frames.trace"));
            if (session.overlay() == "frames") { fail("reabertura/fechamento"); return; }
            if (demo && model.selected().isEmpty()) { fail("seleção perdida ao reabrir"); return; }
            std::cout << "frame-trace smoke: OK\n";
            timer->stop(); QCoreApplication::exit(0); return;
        }
    });
    timer->start(125);
}

inline void frameTraceProfile(QQuickWindow& window, CommandController& commands, SessionController& session,
                              SettingsController& settings, FrameTraceModel& model, const QString& mode) {
    const auto fixture = qEnvironmentVariable("PERFLENS_FRAME_TRACE_TEST_SESSION");
    const bool gate = mode == "H";
    const bool record = mode == "D" || mode == "E" || mode == "F" || mode == "G" || gate;
    const bool graphic = mode != "A";
    settings.setGraphicProfile(graphic);
    if (mode == "E" || mode == "G") model.setSource(fixture);
    if (mode != "A" && mode != "B") commands.execute(QStringLiteral("frames.trace"));
    if (mode == "F") window.showMinimized();
    if (mode == "E") QTimer::singleShot(2600, &window, [&model] {
        model.follow(0);
        model.exact();
        model.investigate(1.0, 40.0, 0, 5);
    });
    QTimer::singleShot(600, &window, [&, record] {
        if (record && !session.startRecording(gate ? "Gate 07.4" : "Frame Trace profile",
                                              "Synthetic isolated fixture", {}, {}))
            QCoreApplication::exit(1);
        else std::cout << "PROFILE_READY\n" << std::flush;
    });
    if (gate) {
        auto* inv = new QTimer(&window);
        inv->setInterval(60'000);
        QObject::connect(inv, &QTimer::timeout, &window, [&model] { model.investigate(1.0, 40.0, 0, 5); });
        inv->start();
        QTimer::singleShot(90'000, &window, [&model] { model.investigate(1.0, 40.0, 0, 5); });
        auto* replay = new QTimer(&window);
        replay->setInterval(300'000);
        QObject::connect(replay, &QTimer::timeout, &window, [&session, &window] {
            const auto id = QString::fromStdString(session.recorder()->current().id);
            if (id.isEmpty()) {
                return;
            }
            session.openReplay(id);
            session.setReplayPlaying(true);
            QTimer::singleShot(15'000, &window, [&session] { session.closeReplay(); });
        });
        replay->start();
        return;
    }
    if (mode == "D")
        QTimer::singleShot(2300, &window, [&session] { session.addMarker("workload_start", "Marco sintético", {}); });
    const auto elapsed = std::chrono::steady_clock::now();
    QTimer::singleShot(10'000, &window, [&, elapsed, record] {
        const auto writer = session.recorder()->stats();
        const auto view = model.view();
        auto* chart = window.findChild<QObject*>("frameTraceChart");
        const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - elapsed).count();
        std::cout << "profile_ms=" << ms << " prep_ms=" << view.value("publicationMs").toDouble()
                  << " paints=" << (chart ? chart->property("paintCount").toInt() : 0)
                  << " paint_ms=" << (chart ? chart->property("paintMs").toDouble() : 0)
                  << " writer_cpu_ms=" << writer.writer_cpu_ms
                  << " queue_peak=" << writer.queue_peak << " writer_dropped=" << writer.frames_dropped
                  << " db=" << writer.db_bytes << " wal=" << writer.wal_bytes_peak << " shm=" << writer.shm_bytes
                  << " projected=" << model.streams().size()
                  << " exact=" << view.value("exact").toBool()
                  << " ui_missing=" << view.value("missing").toULongLong()
                  << " ui_degraded=" << (view.value("state").toString() == QStringLiteral("Captura degradada"));
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
        if (auto* capture = session.frameCapture()) {
            const auto stats = capture->trace({});
            std::cout << " rx_cpu_ms=" << stats.receiver_cpu_ns / 1e6 << " analysis_wall_ms=" << stats.analysis_ns / 1e6
                      << " received=" << stats.received << " rejected=" << stats.invalid
                      << " excluded=" << stats.excluded << " stage_peak=" << stats.peak_stage;
        }
#endif
        std::cout << "\n" << std::flush;
        if (record) session.stopRecording();
    });
    QTimer::singleShot(10'500, &window, [] { QCoreApplication::quit(); });
}
