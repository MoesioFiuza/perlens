#include "ui/models/PerformanceComparisonModel.hpp"
#include "sessions/Sqlite.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <iostream>
#include <limits>
#include <sys/resource.h>
#include <thread>

namespace {
using namespace perflens::sessions;
constexpr std::int64_t ms = 1'000'000;
constexpr std::int64_t origin = 10'000 * ms;
int fails{};

void check(bool valid, const char* text) {
    std::cout << (valid ? "ok " : "FAIL ") << text << '\n';
    fails += !valid;
}

bool near(std::optional<double> x, double expected) {
    return x && std::abs(*x - expected) < 1e-8;
}

bool add(SessionStore& store, std::string id, std::string& error) {
    SessionSummary meta;
    meta.id = id;
    meta.name = id;
    meta.state = "recording";
    meta.origin = "live";
    meta.started_unix = 1'700'000'000;
    return store.insert_session(meta, R"({"distribution":"Fedora","device.cpu.0":"AMD AMD Ryzen ",)"
                           R"("device.gpu.0":"AMD Radeon amdgpu","declared.preset":"Alto","workload.notes":"/home/private/note"})", error);
}

FrameObservation frame(unsigned i, std::int64_t time, unsigned queue = 1) {
    FrameObservation f;
    auto& p = f.call;
    p.pid = 14; p.process_start = 15; p.instance = 16; p.device = 17; p.queue = queue;
    p.sequence = i + 1;
    p.enter_ns = p.return_ns = origin + time;
    p.target_count = 1;
    p.targets[0].swapchain = 42;
    f.recording_epoch = 1;
    f.received_ns = p.return_ns;
    return f;
}

bool series(SessionStore& store, const std::string& id, int frames, int step, unsigned queue, std::string& error) {
    PersistenceStats stats;
    for (int i = 0; i < frames;) {
        PersistSnapshot snapshot;
        snapshot.frame_only = true;
        snapshot.producers.push_back({14,15,"game.exe",{}});
        for (int j = 0; j < 1024 && i < frames; ++i, ++j)
            snapshot.frames.push_back(frame(i, i * step * ms, queue));
        snapshot.rel_ns = (i - 1) * step * ms;
        if (!store.write_snapshot(id,snapshot,origin,stats,error)) return false;
    }
    return true;
}

bool settled(PerformanceComparisonModel& model) {
    if (!model.busy()) return true;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout,&QTimer::timeout,&loop,&QEventLoop::quit);
    QObject::connect(&model,&PerformanceComparisonModel::changed,&loop,[&] { if (!model.busy()) loop.quit(); });
    timeout.start(60'000);
    loop.exec();
    return !model.busy();
}

bool ready(PerformanceComparisonModel& model, int entries) {
    if (!settled(model) || model.entries().size() != entries) return false;
    for (const auto& entry : model.entries()) if (!entry.toMap().value("ready").toBool()) return false;
    return true;
}

void formulas(SessionStore& store, std::string& error) {
    check(add(store,"formulas",error), "sessão para fórmulas");
    PersistenceStats stats;
    PersistSnapshot calls;
    calls.frame_only = true;
    calls.producers.push_back({14,15,"game.exe",{}});
    for (unsigned i = 0; i <= 20; ++i) calls.frames.push_back(frame(i,i * 50 * ms));
    calls.rel_ns = 1000 * ms;
    check(store.write_snapshot("formulas",calls,origin,stats,error),"frames na origem conhecida");
    check(store.write_marker("formulas",{"pause","Pausa",{},850*ms},error),"marcador de pausa");
    for (auto [t,w] : {std::pair{0,10},{100,30},{400,50},{450,999},{500,-1},{625,20},{825,40},{900,100},{950,100},{6100,200}}) {
        PersistSnapshot snapshot;
        snapshot.rel_ns = t * ms;
        PersistSample sample;
        sample.metric_id = "gpu.power";
        sample.unit = "W";
        sample.rel_ns = snapshot.rel_ns;
        sample.status = w < 0 ? "unavailable" : "available";
        sample.freshness = t == 450 ? "reused" : "fresh";
        if (w >= 0) sample.value = w;
        snapshot.samples.push_back(sample);
        check(store.write_snapshot("formulas",snapshot,origin,stats,error),"telemetria com timestamp irregular");
    }
    check(store.update_state("formulas",RecorderState::Completed,1'700'000'007,6200*ms,{},error),"encerra fixture");
    SqliteDb db;
    check(db.open(store.db_path(),SQLITE_OPEN_READONLY,error),"conexão de análise em leitura");
    const auto meta = store.get("formulas");
    if (!meta || !db.get()) return;
    const auto side = load_frame_side(store,db.get(),*meta,{},0,0,0,error);
    check(error.empty() && side.frametime.n == 20 && near(side.frametime.fps,20), "FPS recíproco e origem registrada");
    check(near(side.gpu_power.energy_j,25) && near(side.gpu_power.mean_w,25/.65)
          && side.gpu_power.valid_ns == 650*ms, "trapézios em timestamps reais; pausa, indisponibilidade, reused e lacuna");
    check(side.gpu_power.matched_presentations == 12 && side.gpu_power.matched_ns == 600*ms
          && near(side.gpu_power.matched_energy_j,23.5) && near(side.gpu_power.presents_per_j,12.0/23.5),
          "eficiência usa o mesmo suporte para energia e apresentações");
    check(near(side.energy_coverage,.65/6.2) && near(side.temporal_coverage,1/6.2)
          && near(side.capture_coverage,1) && !side.truncated, "três coberturas independentes da exatidão");
    const auto recorte = load_frame_side(store,db.get(),*meta,{},0,100*ms,350*ms,error);
    check(recorte.frametime.n == 4 && !recorte.gpu_power.mean_w,
          "recorte independente e sem extrapolação de potência");
    check(side.distribution && side.distribution->within(50*ms) == 20
          && side.distribution->sum_above(49*ms) == 1000*ms, "orçamento usa amostra integral");
    const auto against = compare_frame_metrics(side, side, 60);
    auto pick = [&](const char* id) {
        return std::ranges::find(against, id, &MetricPair::id);
    };
    const auto intervals = pick("target.within"), time_share = pick("target.time_within"), conventional = pick("time.above_16ms");
    check(intervals != against.end() && time_share != against.end() && intervals->id != time_share->id,
          "intervalos na meta e tempo na meta são métricas distintas");
    check(conventional != against.end() && std::abs(16'670'000.0 - 1e9 / 60.0) > 1,
          "16,67 ms permanece distinto de 1000/60 ms");
    const auto storage = pick("storage.read_bytes_per_s"), share = pick("time.above_16ms.ratio");
    check(storage != against.end() && !storage->a && !storage->b, "armazenamento ausente permanece vazio");
    check(share != against.end() && share->a && share->b, "duração acumulada com fração do tempo observado");
    auto zero = side;
    zero.gpu_power.mean_w = 0;
    zero.capture_coverage = 0.9;
    auto metrics = compare_frame_metrics(zero,side);
    auto delta = [&](const char* id) {
        return std::ranges::find(metrics,id,&MetricPair::id);
    };
    const auto power = delta("gpu.power.mean"), capture = delta("coverage.capture");
    check(power != metrics.end() && power->abs_diff && !power->pct_diff, "referência zero sem delta relativo");
    check(capture != metrics.end() && near(capture->abs_diff,10) && near(capture->pct_diff,100.0/9),
          "pontos percentuais e diferença relativa permanecem distintos");
    const auto missing = load_frame_side(store,db.get(),*meta,{88,1,1,1,1},0,0,0,error);
    check(missing.stream_required && missing.frametime.n == 0, "fluxo inexistente não lê outro fluxo");
}
}

int main(int argc, char** argv) {
    QCoreApplication app(argc,argv);
    const int count = argc > 1 ? std::max(400,QString::fromLocal8Bit(argv[1]).toInt()) : 600;
    QTemporaryDir temp;
    const auto root = temp.path().toStdString();
    SessionStore store;
    std::string error;
    check(temp.isValid() && store.open({root,root+"/scratch.sqlite",root+"/scratch.lock"},true,error),
          "schema 4 sintético isolado");
    if (fails) return 1;
    formulas(store,error);
    QVariantList catalog;
    QStringList ids;
    for (int i = 0; i < 6; ++i) {
        const auto id = "test-" + std::to_string(i);
        check(add(store,id,error),"adicionar sessão sintética");
        check(series(store,id,count,10+i,1,error),"persistir frames");
        if (i == 1) check(series(store,id,count/2,27,2,error),"persistir segundo fluxo");
        check(store.update_state(id,RecorderState::Completed,1'700'001'000,30'000*ms,{},error),"finalizar");
        const auto qid = QString::fromStdString(id);
        ids.append(qid);
        catalog.append(QVariantMap{{"id",qid},{"name",i == 0 ? "/home/private/session" : qid},
                                   {"application",i < 3 ? "Aplicação 1" : "Aplicação 2"},{"choice",qid}});
    }
    SqliteDb historical;
    check(historical.open(store.db_path(),SQLITE_OPEN_READWRITE,error)
          && historical.exec("DELETE FROM frame_origins WHERE session_id='test-2'",error),
          "relógio histórico sem origem registrada");
    historical.close();
    PerformanceComparisonModel model(store);
    model.open({ids[0],ids[0]},ids[0],catalog);
    check(ready(model,2) && model.entries().last().toMap().value("duplicate").toString() == "A", "A/B idênticas");
    model.setRange(1,0,0.250,1.250);
    check(ready(model,2) && !model.entries().last().toMap().contains("duplicate"),"dois intervalos da mesma sessão");
    model.add(ids[1]);
    check(ready(model,3) && model.entries().last().toMap().value("streams").toList().size() == 2, "três sessões, múltiplos fluxos");
    model.setRange(2,1,0,0);
    check(ready(model,3) && model.entries().last().toMap().value("streamIndex").toInt() == 1,"seleção de fluxo independente");
    check(add(store,"sem-frames",error),"sessão sem frames");
    model.open({ids[2],"sem-frames"},ids[2],catalog);
    check(ready(model,2) && model.entries()[0].toMap().value("streamTime").toBool()
          && model.entries()[1].toMap().value("quality").toString() == "unavailable","histórico sem origem e dados indisponíveis");
    check(add(store,"gravacao",error),"gravação concorrente");
    double checkpointMax{};
    int checkpointBacklog{};
    bool writerOk = true;
    std::jthread writer([&] {
        for (int i = 0; i < 20; ++i) {
            std::string e;
            PersistenceStats stats;
            PersistSnapshot snap;
            snap.rel_ns = i * 100 * ms;
            if (!store.write_snapshot("gravacao",snap,origin,stats,e) || !store.checkpoint(false,stats,e)) writerOk = false;
            checkpointMax = std::max(checkpointMax,stats.checkpoint_ms);
            checkpointBacklog = std::max(checkpointBacklog, stats.wal_frames - stats.wal_checkpointed);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    QElapsedTimer elapsed;
    elapsed.start();
    const auto cpu = std::clock();
    model.open(ids,ids[0],catalog);
    check(ready(model,6),"seis sessões, durações e aplicações distintas");
    rusage usage{};
    getrusage(RUSAGE_SELF,&usage);
    std::cout << "seis: " << elapsed.elapsed() << " ms parede, " << (std::clock()-cpu)*1000.0/CLOCKS_PER_SEC
              << " ms CPU processo, RSS pico " << usage.ru_maxrss << " KiB; " << count*6 << " frames lidos\n";
    writer.join();
    check(writerOk,"escrita e checkpoint durante análise");
    std::cout << "checkpoint concorrente máximo " << checkpointMax << " ms; saldo WAL máximo "
              << checkpointBacklog << " páginas\n";
    model.move(0,1);
    model.setReference(5);
    model.setTarget(72);
    const auto chart = model.chart("histogram",false);
    const auto ft = model.chart("frametime.ms",false);
    const auto pts = ft.isEmpty() ? QVariantList{} : ft[0].toMap().value("points").toList();
    check(!model.busy() && model.reference() == 5 && chart.size() == 6, "reordenação, referência, meta e gráficos sem reagendar");
    check(!pts.isEmpty() && pts[0].toMap().contains("t") && pts[0].toMap().contains("v"),
          "série de frametime com pontos t/v");
    const auto jsonPath = temp.filePath("comparison.json");
    const auto csvPath = temp.filePath("comparison.csv");
    check(model.exportTo(QUrl::fromLocalFile(jsonPath),false) && model.exportTo(QUrl::fromLocalFile(csvPath),true), "exportações JSON e CSV");
    QFile json(jsonPath), csv(csvPath);
    check(json.open(QIODevice::ReadOnly) && csv.open(QIODevice::ReadOnly),"abrir exportações");
    const auto body = json.readAll();
    const auto obj = QJsonDocument::fromJson(body).toVariant().toMap();
    const auto csvBody = csv.readAll();
    check(obj.value("reference").toString() == "F" && obj.value("sessions").toList().size() == 6
          && !body.contains("/home/private") && !csvBody.contains("/home/private") && csvBody.contains("fps.mean"),
          "exportações com referência, métricas e sem caminho privado");
    check(!model.exportTo(QUrl::fromLocalFile(QString::fromStdString(store.db_path())),false),"não sobrescreve armazenamento");
    const auto alias = temp.filePath("atalho.json");
    check(QFile::link(QString::fromStdString(store.db_path()),alias)
          && !model.exportTo(QUrl::fromLocalFile(alias),false) && store.get("formulas").has_value(),
          "exportação não sobrescreve armazenamento por link");
    model.reload();
    bool cancelled = false;
    QTimer::singleShot(1,&model,[&] { cancelled = model.busy(); model.cancel(); });
    check(settled(model) && cancelled,"cancelamento com trabalho pendente");
    model.reload();
    model.close();
    check(!model.busy() && model.entries().empty() && model.chart("cdf",false).empty(), "fechamento libera resultados");
    return fails ? 1 : 0;
}
