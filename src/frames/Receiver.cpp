#include "Transport.hpp"
#include "Endpoint.hpp"
#include "Capture.hpp"
#include "ExactAnalytics.hpp"
#include "Registry.hpp"
#include "core/time/MonotonicClock.hpp"
#include "platform/linux/ThreadName.hpp"
#include "sessions/Recorder.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
#include <poll.h>
#include <set>
#include <thread>
#include <tuple>
#include <vector>
#include <sys/resource.h>
#include <sys/wait.h>

namespace {
using namespace perflens::frames;
namespace sessions = perflens::sessions;
using namespace std::chrono_literals;
constexpr std::size_t window = 4096, limit = 128;
constexpr std::size_t raw_window = 256;
volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }

struct Runtime {
    CaptureBind bind;
    std::string path;
    int fd{-1};
    bool open() {
        std::string error;
        return open(error);
    }
    bool open(std::string& error) {
        if (!bind.open(error)) return false;
        path = bind.path();
        fd = bind.fd();
        return true;
    }
};

struct Distribution {
    std::deque<std::uint64_t> data;
    void add(std::uint64_t n) {
        if (data.size() == window) data.pop_front();
        data.push_back(n);
    }
    std::vector<std::uint64_t> sorted() const {
        std::vector<std::uint64_t> v(data.begin(), data.end());
        std::ranges::sort(v);
        return v;
    }
};
double mean(const std::vector<std::uint64_t>& v) {
    return std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
}
std::uint64_t percentile(const std::vector<std::uint64_t>& v, unsigned p) {
    return v[(v.size() * p + 99) / 100 - 1];
}
void timing(const char* label, const Distribution& d) {
    const auto v = d.sorted();
    if (!v.empty()) std::cout << ' ' << label << "_media_us=" << mean(v) / 1000
                              << ' ' << label << "_p99_us=" << percentile(v, 99) / 1000.;
}

struct Producer {
    std::string application;
    std::string app_id;
    bool ended{};
    unsigned resolve_tries{1};
    unsigned packets{};
};
struct Queue {
    std::uint64_t seq{}, last_ns{}, missing{}, duplicate{}, late{}, dropped{}, epoch{};
    std::deque<sessions::FrameObservation> recent;
};
void print_stats(const Statistics& a) {
    std::cout << " intervalos=" << a.n;
    if (!a.n) return;
    std::cout << " FPS=" << a.fps << " média_ms=" << a.mean << " mín_ms=" << a.min
              << " máx_ms=" << a.max << " mediana_ms=" << a.median << " P50_ms=" << a.p50
              << " variância_ms2=" << a.variance << " desvio_ms=" << a.deviation << " MAD_ms=" << a.mad
              << " histograma=";
    for (auto n : a.histogram) std::cout << n << ',';
    const auto field = [](const char* key, std::optional<double> x) {
        std::cout << ' ' << key << '=';
        if (x) std::cout << *x; else std::cout << "NA";
    };
    field("P95_ms", a.p95); field("P99_ms", a.p99); field("P99.9_ms", a.p999);
    field("1%_low", a.low1); field("0.1%_low", a.low01);
    if (a.low1) std::cout << " amostras_1%=" << (a.n + 99) / 100;
    if (a.low01) std::cout << " amostras_0.1%=" << (a.n + 999) / 1000;
}
void print_key(const StreamKey& key) {
    const auto& [qk, target] = key;
    const auto& [process, instance, device, queue] = qk;
    std::cout << "PID=" << process.first << " início=" << process.second
              << " instância=" << instance << " dispositivo=" << device << " fila=" << queue
              << " swapchain=" << target;
}
void print_registry(const Registry& r) {
    for (const auto& [key, s] : r.series) {
        print_key(key);
        std::cout << " chamadas=" << s.count << " falhas_ou_ambíguas=" << s.failed
                  << " timestamps_inválidos=" << s.invalid_timestamps
                  << " descontinuidades=" << s.discontinuities << " intervalos_totais=" << s.total_intervals
                  << " amostra_limitada=" << (s.recent.size() != s.count);
        if (s.last > s.first) std::cout << " cobertura=" << std::min(1., double(s.covered) / double(s.last - s.first));
        if (s.session.n) std::cout << " FPS_sessão=" << 1000 / s.session.mean
                                  << " média_sessão_ms=" << s.session.mean
                                  << " mín_sessão_ms=" << s.session.min << " máx_sessão_ms=" << s.session.max;
        print_stats(s.stats());
        std::cout << '\n';
        for (auto sec : {1, 5, 10, 30, 60}) {
            const auto view = s.window(sec * 1'000'000'000ull);
            std::cout << "  janela_s=" << sec << " chamadas=" << view.observations << " cobertura=" << view.coverage
                      << " falhas_ou_ambíguas=" << view.failed << " timestamps_inválidos=" << view.invalid_times
                      << " descontinuidades=" << view.boundaries << " amostra_limitada=" << view.truncated;
            print_stats(view.statistics);
            std::cout << '\n';
        }
        std::cout << "  maiores_intervalos_ns@entrada_ns=";
        for (const auto& [ns, end] : s.peaks()) std::cout << ns << '@' << end << ',';
        std::cout << '\n';
    }
    std::cout << "projeções_excluídas=" << r.projections_excluded << " eventos_descartados=" << r.events_discarded
              << " alvos_desconhecidos=" << r.unknown_targets << " alvos_duplicados=" << r.duplicate_targets << '\n';
    for (const auto& [key, e] : r.events) {
        constexpr const char* names[]{"pico", "sequência_lenta", "degradação_sustentada",
            "descontinuidade", "perda", "início_stream", "inatividade", "retomada", "fim_produtor",
            "limite_gravação"};
        std::cout << "evento=" << names[e.kind] << ' ';
        print_key(key);
        std::cout << " início_ns=" << e.start << " fim_ns=" << e.end << " intervalos=" << e.intervals
                  << " pico_ms=" << e.peak_ms << " limiar_ms=" << e.threshold_ms
                  << " referência_ms=" << e.reference_ms << " MAD_ms=" << e.mad_ms
                  << " severidade_relativa=" << (e.threshold_ms ? e.peak_ms / e.threshold_ms : 0) << '\n';
    }
}
struct Receiver {
    std::map<ProcessKey, Producer> producers;
    std::map<QueueKey, Queue> queues;
    Registry registry;
    sessions::Recorder* recorder{};
    std::vector<sessions::FrameObservation> staging;
    std::vector<ProcessKey> staged_processes;
    std::optional<std::chrono::steady_clock::time_point> swept;
    std::set<pid_t> synthetic_pids;
    bool stage_frames{true};
    std::uint64_t stage_before_ns{std::numeric_limits<std::uint64_t>::max()};
    Distribution ingestion, publish_cost, hook_cost, clock_cost, receive_cost, analysis_cost, call_duration;
    std::uint64_t datagrams{}, received{}, invalid{}, excluded{}, truncated_calls{}, stage_rejected{};
    std::uint64_t bad_cred{}, identity_mismatch{}, protocol_error{}, identity_unverified{};
    std::uint64_t analysis_total_ns{}, peak_staging{};
    unsigned peak_drain{};

    void flush() {
        if (staging.empty()) return;
        const auto count = staging.size();
        std::vector<sessions::ProducerRecord> origin;
        for (const auto& key : std::exchange(staged_processes, {})) {
            const auto it = producers.find(key);
            if (it != producers.end())
                origin.push_back({key.first, key.second, it->second.application, it->second.app_id});
        }
        if (!recorder->ingest_frames(std::exchange(staging, {}), std::move(origin))) stage_rejected += count;
    }

    void reclaim_ended() {
        if (std::ranges::none_of(producers, [](const auto& entry) { return entry.second.ended; })) return;
        // Staged observations still need the identity stored in producers.
        flush();
        registry.reclaim_ended();
        std::erase_if(queues, [&](const auto& entry) {
            const auto it = producers.find(std::get<0>(entry.first));
            return it == producers.end() || it->second.ended;
        });
        std::erase_if(producers, [](const auto& entry) { return entry.second.ended; });
    }

    // Limpeza de claims: no arranque e, depois, no máximo a cada dez minutos.
    void sweep() {
        const auto now = std::chrono::steady_clock::now();
        if (swept && now - *swept < 10min) return;
        swept = now;
        sweep_claims();
    }

    void reject_protocol() { ++invalid; ++protocol_error; }
    void reject_cred() { ++invalid; ++bad_cred; }
    void reject_identity() { ++invalid; ++identity_mismatch; }

    void accept(Present p, const ucred& cred, std::uint64_t now) {
        if (p.tag != magic || p.version != 1 || p.size != sizeof(Present) || !p.process_start || !p.sequence
            || !p.instance || !p.device || !p.queue || !p.enter_ns || p.enter_ns > p.return_ns
            || p.return_ns > now || !p.target_count || p.target_count > max_targets
            || (p.flags & ~(truncated | individual_results | timings_sampled | reconnect))
            || p.dropped >= p.sequence) {
            reject_protocol();
            return;
        }
        if (cred.uid != ::geteuid() || cred.pid <= 0
            || (!synthetic_pids.empty() && !synthetic_pids.contains(cred.pid))) {
            reject_cred();
            return;
        }
        const auto host_start = process_start(cred.pid);
        if (host_start && host_start != p.process_start) {
            reject_identity();
            return;
        }
        if (!host_start) {
            const auto known = producers.find({unsigned(cred.pid), p.process_start});
            if (known == producers.end() || known->second.ended) {
                reject_identity();
                return;
            }
        }
        const auto ns = nspid_relation(cred.pid, p.pid);
        if (ns == NspidView::Mismatch) {
            reject_identity();
            return;
        }
        if (ns == NspidView::Unknown && p.pid != unsigned(cred.pid)) {
            ++identity_unverified;
        }
        p.pid = unsigned(cred.pid);
        const ProcessKey process{p.pid, p.process_start};
        auto producer = producers.find(process);
        if (producer == producers.end()) {
            if (producers.size() == limit) reclaim_ended();
            if (producers.size() == limit) { ++excluded; return; }
            struct stat peer_time{}, own_time{};
            const auto time_ns = "/proc/" + std::to_string(cred.pid) + "/ns/time";
            if (::stat(time_ns.c_str(), &peer_time) || ::stat("/proc/self/ns/time", &own_time)
                || peer_time.st_dev != own_time.st_dev || peer_time.st_ino != own_time.st_ino) {
                reject_identity();
                return;
            }
            char comm[64]{};
            const auto path = "/proc/" + std::to_string(cred.pid) + "/comm";
            if (auto* f = std::fopen(path.c_str(), "re")) {
                (void)std::fgets(comm, sizeof(comm), f);
                std::fclose(f);
            }
            if (auto* end = std::strchr(comm, '\n')) *end = 0;
            for (auto& c : comm) if (c && (c < 32 || c > 126)) c = '_';
            // Uma vez por produtor, nunca por frame.
            sweep();
            auto claim = resolve_app_claim(cred.pid);
            producer = producers.emplace(process, Producer{comm, std::move(claim)}).first;
        } else if (producer->second.app_id.empty() && producer->second.resolve_tries < 16
                   && ++producer->second.packets % 32u == 0) {
            ++producer->second.resolve_tries;
            if (auto claim = resolve_app_claim(cred.pid); !claim.empty())
                producer->second.app_id = std::move(claim);
        }
        if (producer->second.ended) { ++invalid; return; }
        const QueueKey qk{process, p.instance, p.device, p.queue};
        if (!queues.contains(qk) && queues.size() == limit) {
            reclaim_ended();
            if (queues.size() == limit) { ++excluded; return; }
        }
        // Multiple swapchains can exhaust the projection budget before the queue budget.
        if (registry.series.size() + p.target_count > Registry::max_series
            && std::any_of(p.targets.begin(), p.targets.begin() + p.target_count, [&](const Target& target) {
                return target.swapchain && !registry.series.contains({qk, target.swapchain});
            })) reclaim_ended();
        auto& q = queues[qk];
        if (p.sequence == q.seq) { ++q.duplicate; return; }
        if (p.sequence < q.seq) {
            if (std::ranges::any_of(q.recent, [&](const auto& old) { return old.call.sequence == p.sequence; }))
                ++q.duplicate;
            else ++q.late;
            return;
        }
        const bool first = q.seq == 0;
        const bool missing = (p.flags & reconnect) || (!first && p.sequence - q.seq > 1);
        const bool timing_valid = p.enter_ns > q.last_ns;
        if (missing || !timing_valid || (q.last_ns && p.enter_ns - q.last_ns > Registry::idle_ns)
            || (p.flags & truncated)) ++q.epoch;
        if (!first && p.sequence > q.seq) q.missing += p.sequence - q.seq - 1;
        q.seq = p.sequence;
        q.last_ns = std::max(q.last_ns, p.enter_ns);
        q.dropped = std::max(q.dropped, p.dropped);
        if (q.recent.size() == raw_window) q.recent.pop_front();
        std::uint32_t quality{};
        if (!timing_valid) quality |= sessions::FrameObservation::clock_regression;
        if (missing) quality |= sessions::FrameObservation::source_gap;
        q.recent.push_back({p, now, 0, quality});
        ++received;
        ingestion.add(now - p.return_ns);
        call_duration.add(p.return_ns - p.enter_ns);
        if (p.flags & timings_sampled) {
            clock_cost.add(p.clock_cost_ns);
            if (p.previous_send_ns) publish_cost.add(p.previous_send_ns);
            if (p.previous_intercept_ns) hook_cost.add(p.previous_intercept_ns);
        }
        if (p.flags & truncated) ++truncated_calls;
        const auto analysis_begin = monotonic_ns();
        registry.observe(p, q.epoch, 0, missing, timing_valid, 0, now);
        const auto analysis_ns = monotonic_ns() - analysis_begin;
        analysis_cost.add(analysis_ns);
        analysis_total_ns += analysis_ns;
        if (recorder && stage_frames && p.return_ns <= stage_before_ns) {
            staging.push_back({p, now, 0, quality});
            if (std::ranges::find(staged_processes, process) == staged_processes.end())
                staged_processes.push_back(process);
            peak_staging = std::max(peak_staging, std::uint64_t(staging.size()));
            if (staging.size() == 256) flush();
        }
    }

    bool read(int fd) {
        Present p{};
        alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(ucred))> ancillary{};
        iovec vec{&p, sizeof(p)};
        msghdr msg{};
        msg.msg_iov = &vec;
        msg.msg_iovlen = 1;
        msg.msg_control = ancillary.data();
        msg.msg_controllen = ancillary.size();
        const auto n = ::recvmsg(fd, &msg, MSG_DONTWAIT);
        if (n < 0) return false;
        ++datagrams;
        const auto now = monotonic_ns();
        const auto* c = CMSG_FIRSTHDR(&msg);
        if (n != sizeof(p) || (msg.msg_flags & (MSG_TRUNC | MSG_CTRUNC))
            || !c || c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_CREDENTIALS
            || c->cmsg_len != CMSG_LEN(sizeof(ucred))) {
            ++invalid;
            ++bad_cred;
            return true;
        }
        ucred cred{};
        std::memcpy(&cred, CMSG_DATA(c), sizeof(cred));
        accept(p, cred, now);
        receive_cost.add(monotonic_ns() - now);
        return true;
    }
    unsigned drain(int fd) {
        unsigned n{};
        while (n < 256 && read(fd)) ++n;
        peak_drain = std::max(peak_drain, n);
        return n;
    }
    void detect_exits(int fd) {
        std::vector<ProcessKey> candidates;
        for (const auto& [k, p] : producers) {
            if (p.ended) continue;
            const auto start = process_start(k.first);
            // A transient /proc failure alone does not prove the producer exited.
            if (start ? start != k.second : (::kill(k.first, 0) < 0 && errno == ESRCH))
                candidates.push_back(k);
        }
        // Every datagram is identity-checked in accept(). Other live producers
        // keeping the socket busy must not postpone exit indefinitely.
        if (!candidates.empty()) drain(fd);
        const auto now = monotonic_ns();
        for (const auto& k : candidates) {
            const auto it = producers.find(k);
            if (it != producers.end() && !it->second.ended) {
                it->second.ended = true;
                registry.producer_exited(k, now);
            }
        }
        registry.expire(now);
    }
    void report(std::uint64_t elapsed) const {
        rusage usage{}, receiver_usage{};
        ::getrusage(RUSAGE_SELF, &usage);
        ::getrusage(RUSAGE_THREAD, &receiver_usage);
        const auto cpu = [](timeval t) { return t.tv_sec + t.tv_usec / 1e6; };
        std::cout << "datagramas=" << datagrams << " recebidos=" << received << " inválidos=" << invalid
                  << " credenciais=" << bad_cred << " identidade=" << identity_mismatch
                  << " identidade_não_verificada=" << identity_unverified
                  << " protocolo=" << protocol_error << " excluídos=" << excluded
                  << " truncados=" << truncated_calls << " não_enfileirados=" << stage_rejected
                  << " estágio_pico=" << peak_staging
                  << " datagramas_pico_por_drenagem=" << peak_drain
                  << " CPU_processo_pct=" << 1e11 * (cpu(usage.ru_utime) + cpu(usage.ru_stime)) / std::max(elapsed, 1ul)
                  << " CPU_thread_receiver_pct=" << 1e11 * (cpu(receiver_usage.ru_utime)
                      + cpu(receiver_usage.ru_stime)) / std::max(elapsed, 1ul)
                  << " RSS_pico_KiB=" << usage.ru_maxrss;
        timing("ingestão", ingestion);
        timing("processamento_datagrama", receive_cost);
        timing("análise", analysis_cost);
        std::cout << " análise_tempo_pct=" << 100. * analysis_total_ns / std::max(elapsed, 1ul);
        timing("publicação", publish_cost);
        timing("interceptação", hook_cost);
        timing("relógio", clock_cost);
        timing("chamada_Vulkan", call_duration);
        std::cout << '\n';
        for (const auto& [qk, q] : queues) {
            const auto& [process, instance, device, queue] = qk;
            const auto it = producers.find(process);
            if (it == producers.end()) continue;
            const auto& producer = it->second;
            std::cout << "aplicação=" << producer.application << " PID=" << process.first << " início=" << process.second
                      << " instância=" << instance << " dispositivo=" << device << " fila=" << queue
                      << " encerrado=" << producer.ended
                      << " lacunas_fila=" << q.missing << " perdas_reportadas_fila=" << q.dropped
                      << " duplicados_fila=" << q.duplicate << " fora_de_ordem_fila=" << q.late << '\n';
        }
        print_registry(registry);
    }
};

bool self_test(const std::string& path, int fd) {
    Receiver r;
    Present p{};
    p.pid = ::getpid();
    p.process_start = process_start(p.pid);
    p.instance = p.device = p.queue = p.target_count = p.targets[0].swapchain = 1;
    const ucred cred{::getpid(), ::geteuid(), ::getegid()};
    p.enter_ns = p.return_ns = 2'000'000'000;
    for (p.sequence = 1; p.sequence <= 101; ++p.sequence) {
        r.accept(p, cred, p.return_ns);
        p.enter_ns = p.return_ns += 10'000'000;
    }
    const auto stats = r.registry.series.begin()->second.stats();
    if (stats.n != 100 || stats.mean != 10 || stats.p99 != 10 || stats.low1 != 100)
        return false;
    p.sequence = 103;
    r.accept(p, cred, p.return_ns);
    r.accept(p, cred, p.return_ns);
    p.sequence = 102;
    r.accept(p, cred, p.return_ns);
    p.version = 2;
    r.accept(p, cred, p.return_ns);
    const auto& q = r.queues.begin()->second;
    if (q.missing != 1 || q.duplicate != 1 || q.late != 1 || r.invalid != 1 || r.protocol_error != 1)
        return false;
    p.version = 1;
    const auto accepted = r.received;
    p.pid = 1;
    p.sequence = 104;
    p.enter_ns = p.return_ns += 10'000'000;
    r.accept(p, cred, p.return_ns);
    if (::getpid() != 1 && (r.received != accepted || r.identity_mismatch != 1)) return false;
    p.pid = unsigned(cred.pid);
    EventDetector detector;
    for (unsigned i = 1; i <= 30; ++i)
        if (detector.observe(i * 33'333'333ull, 33'333'333)) return false;
    detector.observe(1'070'000'000, 70'000'000);
    auto spike = detector.observe(1'103'333'333, 33'333'333);
    if (!spike || spike->kind != FrameEvent::spike || spike->intervals != 1) return false;
    for (int i = 1; i <= 8; ++i) detector.observe(1'103'333'333 + i * 70'000'000ull, 70'000'000);
    const auto sustained = detector.discontinuity();
    if (!sustained || sustained->kind != FrameEvent::sustained) return false;
    std::vector<std::uint64_t> samples(235, 6'470'000);
    samples.back() = 24'000'000;
    const auto a = summarize(samples);
    if (a.p99 != 6.47 || !a.low1 || std::abs(*a.low1 - 3000 / 36.94) > .001 || a.low01) return false;
    std::vector<std::uint64_t> exact_input;
    for (unsigned i = 0; i < 1202; ++i) exact_input.push_back(1'000'000 + 1000001ull * (i % 97));
    const auto exact = exact_statistics([&](auto emit) {
        for (auto x : exact_input) emit(x);
        return true;
    });
    const auto sorted = summarize(exact_input);
    if (!exact || exact->n != sorted.n || exact->p99 != sorted.p99 || exact->p999 != sorted.p999
        || exact->median != sorted.median || std::abs(exact->mad - sorted.mad) > 1e-8
        || std::abs(exact->low1.value_or(0) - sorted.low1.value_or(0)) > 1e-8
        || std::abs(exact->low01.value_or(0) - sorted.low01.value_or(0)) > 1e-8) return false;
    for (const auto fps : {30, 60, 144, 240}) {
        std::vector<std::uint64_t> exact(1000, std::uint64_t(1'000'000'000 / fps));
        const auto stable = summarize(exact);
        if (std::abs(stable.fps - fps) > .001 || stable.mad > .00001 || stable.variance > .00001
            || !stable.p999 || !stable.low01 || std::abs(*stable.low01 - fps) > .001) return false;
    }
    const auto variable = summarize({10'000'000, 20'000'000, 30'000'000});
    if (variable.mean != 20 || variable.fps != 50 || variable.median != 20 || variable.mad != 10
        || variable.p95 || std::abs(variable.variance - 200. / 3) > .001) return false;
    for (int repeat = 0; repeat < 3; ++repeat) {
        auto t = std::uint64_t(repeat) * 1'000'000'000;
        detector.observe(t += 10'000'000, 10'000'000);
        for (int i = 0; i < 16; ++i) detector.observe(t += 10'000'000, 10'000'000);
        detector.observe(t += 30'000'000, 30'000'000);
        detector.observe(t += 30'000'000, 30'000'000);
        const auto sequence = detector.observe(t += 10'000'000, 10'000'000);
        if (!sequence || sequence->kind != FrameEvent::slow_sequence || sequence->intervals != 2) return false;
    }
    Registry projections;
    p.version = 1;
    p.flags = individual_results;
    p.targets[1].swapchain = 2;
    p.target_count = 2;
    projections.observe(p, 0, 1, false);
    ++p.sequence;
    p.enter_ns += 10'000'000;
    projections.observe(p, 0, 2, false);
    ++p.sequence;
    p.enter_ns += 10'000'000;
    projections.observe(p, 0, 2, false);
    for (const auto& [key, s] : projections.series)
        if (s.count != 3 || s.total_intervals != 1 || s.discontinuities != 1) return false;
    p.sequence += 2;
    p.enter_ns += 500'000'000;
    projections.observe(p, 1, 2, true);
    if (projections.events.back().details.kind != FrameEvent::loss) return false;
    if (projections.series.size() != 2) return false;
    Registry delayed;
    const auto entry = p.enter_ns;
    delayed.observe(p, 0, 1, false);
    delayed.expire(entry + 1'100'000'000);
    ++p.sequence;
    p.enter_ns += 16'000'000;
    const auto return_ns = entry + 1'200'000'000;
    if (delayed.observe(p, 0, 1, false, true, 1, return_ns) != 16'000'000
        || delayed.events.back().details.kind != FrameEvent::resumed
        || delayed.events.back().details.start != return_ns) return false;

    const int sender = connect_producer(path.c_str());
    if (sender < 0) return false;
    unsigned losses = 0;
    for (unsigned i = 0; i < 2048; ++i) if (!publish(sender, p)) ++losses;
    while (r.read(fd)) {}
    ::close(sender);
    std::cout << "Saturação: " << losses << " rejeições não bloqueantes em 2048 tentativas\n";
    return losses > 0;
}

template<class T>
bool parse(std::string_view s, T& out) {
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && end == s.data() + s.size();
}

int replay(int argc, char** argv, bool exact) {
    std::int64_t from{}, to = std::numeric_limits<std::int64_t>::max(), cursor{};
    const bool page = !exact && argc == 7;
    sessions::FrameReplayScope scope;
    std::uint64_t target{};
    if (exact) {
        if ((argc != 10 && argc != 12)
            || !parse(argv[4], scope.pid) || !parse(argv[5], scope.process_start)
            || !parse(argv[6], scope.instance) || !parse(argv[7], scope.device)
            || !parse(argv[8], scope.queue) || !parse(argv[9], target)
            || !scope.pid || !scope.process_start || !scope.instance || !scope.device || !scope.queue || !target
            || (argc == 12 && (!parse(argv[10], from) || !parse(argv[11], to) || from < 0 || from >= to))) return 2;
    } else if ((argc != 4 && argc != 6 && !page)
        || (argc >= 6 && (!parse(argv[4], from) || !parse(argv[5], to) || from < 0 || from >= to))
        || (page && (!parse(argv[6], cursor) || cursor < 0))) return 2;
    sessions::SqliteDb db;
    std::string error;
    if (!db.open(argv[2], SQLITE_OPEN_READONLY, error)) { std::cerr << error << '\n'; return 1; }
    {
        sessions::SqliteStmt st;
        if (!st.prepare(db.get(), "SELECT origin,state,COALESCE(interrupt_reason,'') FROM sessions WHERE id=?", error)) {
            std::cerr << error << '\n'; return 1;
        }
        st.bind_text(1, argv[3]);
        if (st.step() != SQLITE_ROW) { std::cerr << "Sessão não encontrada\n"; return 1; }
        const auto state = st.column_text(1);
        const auto reason = st.column_text(2);
        std::cout << "origem=" << st.column_text(0) << " estado=" << state
                  << " gravação_possivelmente_incompleta=" << (state != "completed" || !reason.empty())
                  << " motivo=" << reason << '\n';
    }
    {
        sessions::SqliteStmt schema;
        if (!schema.prepare(db.get(), "SELECT value FROM schema_metadata WHERE key='schema_version'", error)
            || schema.step() != SQLITE_ROW) { std::cerr << "Schema não reconhecido: " << error << '\n'; return 1; }
        if (schema.column_int64(0) < 3) { std::cout << "observações=0 (schema anterior a frames)\n"; return 0; }
        if (schema.column_int64(0) > sessions::kSchemaVersion) { std::cerr << "Schema mais recente\n"; return 1; }
    }
    std::int64_t last_cursor{};
    {
        sessions::SqliteStmt last;
        if (!last.prepare(db.get(), "SELECT COALESCE(MAX(id),0) FROM frame_calls WHERE session_id=?", error)) {
            std::cerr << error << '\n'; return 1;
        }
        last.bind_text(1, argv[3]);
        if (last.step() != SQLITE_ROW) return 1;
        last_cursor = last.column_int64(0);
    }
    {
        sessions::SqliteStmt origin;
        std::string optional_error;
        if (origin.prepare(db.get(), "SELECT monotonic_origin_ns FROM frame_origins WHERE session_id=?", optional_error)) {
            origin.bind_text(1, argv[3]);
            if (origin.step() == SQLITE_ROW) std::cout << "origem_monotônica_ns=" << origin.column_int64(0) << '\n';
        }
    }
    constexpr unsigned size = 1024;
    if (exact) {
        const auto start = monotonic_ns();
        const auto output = exact_statistics([&](auto emit) {
            std::int64_t pos{};
            std::uint64_t prev{};
            Registry series(false);
            while (pos < last_cursor) {
                const auto rows = sessions::SessionStore::read_frames(db.get(), argv[3], pos, last_cursor,
                    from, to, size, error, scope);
                if (!error.empty()) return false;
                for (const auto& row : rows) {
                    pos = row.cursor;
                    const auto& f = row.observation;
                    const auto& p = f.call;
                    const bool missing = (f.quality & sessions::FrameObservation::source_gap)
                        || (!from && to == std::numeric_limits<std::int64_t>::max() && prev && p.sequence > prev
                            && p.sequence - prev > 1);
                    const auto ns = series.observe(p, 0, f.recording_epoch, missing,
                                                   !(f.quality & sessions::FrameObservation::clock_regression), target);
                    if (ns) emit(ns);
                    prev = p.sequence;
                }
                if (rows.size() < size) break;
            }
            return true;
        });
        if (!output) { std::cerr << "Replay exato não concluído: " << error << '\n'; return 1; }
        std::cout << "replay_exato=1 limite_snapshot=" << last_cursor << " replay_ms="
                  << (monotonic_ns() - start) / 1e6 << ' ';
        print_key({{{scope.pid, scope.process_start}, scope.instance, scope.device, scope.queue}, target});
        print_stats(*output);
        std::cout << '\n';
        return 0;
    }
    Registry registry;
    std::map<QueueKey, std::uint64_t> last_seq;
    std::uint64_t total{}, excluded{};
    for (;;) {
        const auto rows = sessions::SessionStore::read_frames(db.get(), argv[3], cursor, last_cursor, from, to, size, error);
        if (!error.empty()) { std::cerr << error << '\n'; return 1; }
        for (const auto& row : rows) {
            const auto& f = row.observation;
            const auto& p = f.call;
            ++total;
            cursor = row.cursor;
            const auto key = queue_key(p);
            if (page) {
                std::cout << "id=" << cursor << " época=" << f.recording_epoch << ' ';
                print_key({key, 0});
                std::cout << " seq=" << p.sequence << " entrada_ns=" << p.enter_ns << " retorno_ns=" << p.return_ns
                          << " ingestão_ns=" << f.received_ns << " resultado=" << p.result << " flags=" << p.flags
                          << " qualidade=" << f.quality
                          << " perdas_produtor=" << p.dropped << " alvos=";
                for (unsigned i = 0; i < p.target_count; ++i)
                    std::cout << p.targets[i].swapchain << ':' << p.targets[i].image << ':' << p.targets[i].result << ',';
                std::cout << '\n';
            }
            if (!last_seq.contains(key) && last_seq.size() == limit) { ++excluded; continue; }
            auto& prev = last_seq[key];
            const bool missing = (f.quality & sessions::FrameObservation::source_gap)
                || (!from && to == std::numeric_limits<std::int64_t>::max() && prev && p.sequence > prev
                    && p.sequence - prev > 1);
            registry.observe(p, 0, f.recording_epoch, missing, !(f.quality & sessions::FrameObservation::clock_regression));
            prev = p.sequence;
        }
        if (page || rows.size() < size) {
            std::cout << "observações=" << total << " cursor=" << cursor << " limite_snapshot=" << last_cursor
                      << " excluídas=" << excluded
                      << " página_cheia=" << (rows.size() == size) << '\n';
            break;
        }
    }
    registry.finish();
    print_registry(registry);
    return 0;
}

void report_persistence(const sessions::PersistenceStats& s, std::uint64_t elapsed, std::uint64_t count) {
    std::cout << "persistidos=" << s.frames_persisted << " não_persistidos=" << count - std::min(count, s.frames_persisted)
              << " perdas_fila_writer=" << s.frames_dropped << " pico_fila=" << s.queue_peak
              << " pico_fila_bytes=" << s.queue_bytes_peak << " espera_lote_ms=" << s.queue_wait_ms
              << " escrita_lote_ms=" << s.write_batch_ms << " commit_ms=" << s.commit_ms
              << " ingestão_até_commit_ms=" << s.frame_ingest_to_commit_ms
              << " transações=" << s.txns << " transações_s=" << 1e9 * s.txns / std::max(elapsed, 1ul)
              << " observações_transação=" << (s.txns ? double(s.frames_persisted) / s.txns : 0)
              << " CPU_writer_pct=" << 1e8 * s.writer_cpu_ms / std::max(elapsed, 1ul)
              << " bytes_úteis=" << s.useful_bytes
              << " DB=" << s.db_bytes << " WAL=" << s.wal_bytes << " SHM=" << s.shm_bytes
              << " WAL_pico_amostrado=" << s.wal_bytes_peak << " bytes_escritos_processo=" << s.io_write_bytes
              << " amplificação_bruta=" << (s.useful_bytes ? double(s.io_write_bytes) / s.useful_bytes : 0.)
              << " checkpoints=" << s.checkpoints << " pnLog=" << s.wal_frames << " pnCkpt=" << s.wal_checkpointed
              << " checkpoint_rc=" << s.checkpoint_rc << " reset_wal_rc=" << s.checkpoint_reset_rc
              << " erro=" << s.last_error << '\n';
}
}

struct perflens::frames::Capture::Impl {
    explicit Impl(sessions::Recorder& r) : recorder(r) { receiver.recorder = &r; }
    sessions::Recorder& recorder;
    Runtime runtime;
    Receiver receiver;
    std::mutex mutex;
    std::jthread worker;
    std::atomic<double> threshold{25};
    clockid_t cpu_clock{};
    bool cpu_clock_valid{};
    void flush_boundary() {
        receiver.stage_frames = recorder.state() == sessions::RecorderState::Recording;
        receiver.stage_before_ns = monotonic_ns();
        receiver.drain(runtime.fd);
        receiver.flush();
        receiver.stage_before_ns = std::numeric_limits<std::uint64_t>::max();
    }
};

perflens::frames::Capture::Capture(sessions::Recorder& recorder) : impl_(std::make_unique<Impl>(recorder)) {}

perflens::frames::Capture::~Capture() {
    if (impl_->worker.joinable()) {
        impl_->worker.request_stop();
        impl_->worker.join();
        impl_->flush_boundary();
    }
}

bool perflens::frames::Capture::start(std::string& error) {
    if (impl_->worker.joinable()) return true;
    if (::geteuid() == 0) {
        error = "Captura recusada como root";
        return false;
    }
    if (!impl_->runtime.open(error)) {
        if (error.empty()) error = "Captura de frames indisponível: XDG_RUNTIME_DIR privado é necessário";
        return false;
    }
    impl_->worker = std::jthread([state = impl_.get()](std::stop_token stop) {
        perflens::platform::linuxos::set_thread_name("pl-frame-rx");
        auto next = std::chrono::steady_clock::now() + 1s;
        auto flush_at = std::chrono::steady_clock::now() + 250ms;
        double threshold = 25;
        while (!stop.stop_requested()) {
            pollfd p{state->runtime.fd, POLLIN, 0};
            const auto ready = ::poll(&p, 1, 100);
            const auto now = std::chrono::steady_clock::now();
            const auto update = state->threshold.load(std::memory_order_relaxed);
            if (ready <= 0 && now < next && now < flush_at && update == threshold) continue;
            std::lock_guard lock(state->mutex);
            if (update != threshold) {
                state->receiver.registry.set_threshold(update);
                threshold = update;
            }
            if (ready > 0) {
                state->receiver.stage_frames = state->recorder.state() == sessions::RecorderState::Recording;
                state->receiver.drain(state->runtime.fd);
            }
            if (now >= flush_at) { state->receiver.flush(); flush_at = now + 250ms; }
            if (now >= next) { state->receiver.detect_exits(state->runtime.fd); next = now + 1s; }
        }
    });
    impl_->cpu_clock_valid = ::pthread_getcpuclockid(impl_->worker.native_handle(), &impl_->cpu_clock) == 0;
    return true;
}

const std::string& perflens::frames::Capture::socket_path() const { return impl_->runtime.path; }

void perflens::frames::Capture::pause_recording() {
    std::lock_guard lock(impl_->mutex);
    impl_->flush_boundary();
    impl_->recorder.pause();
}

void perflens::frames::Capture::stop_recording() {
    std::lock_guard lock(impl_->mutex);
    impl_->flush_boundary();
    impl_->recorder.stop();
}

std::vector<std::pair<std::uint32_t, std::uint64_t>> perflens::frames::Capture::monitored_processes() const {
    std::array<ProcessKey, limit> keys;
    std::size_t count{};
    {
        std::unique_lock lock(impl_->mutex, std::try_to_lock);
        if (!lock) return {};
        for (const auto& [key, producer] : impl_->receiver.producers) {
            if (count == keys.size()) break;
            if (!producer.ended) keys[count++] = key;
        }
    }
    return {keys.begin(), keys.begin() + count};
}

perflens::frames::TraceData perflens::frames::Capture::trace(const std::optional<StreamKey>& selection) {
    std::lock_guard lock(impl_->mutex);
    auto& r = impl_->receiver;
    TraceData data;
    data.datagrams = r.datagrams;
    data.received = r.received;
    data.bad_cred = r.bad_cred;
    data.identity_mismatch = r.identity_mismatch;
    data.identity_unverified = r.identity_unverified;
    data.protocol_error = r.protocol_error;
    data.analysis_ns = r.analysis_total_ns;
    data.peak_stage = r.peak_staging;
    timespec cpu{};
    if (impl_->cpu_clock_valid && ::clock_gettime(impl_->cpu_clock, &cpu) == 0)
        data.receiver_cpu_ns = std::uint64_t(cpu.tv_sec) * 1'000'000'000 + cpu.tv_nsec;
    data.invalid = r.invalid;
    data.excluded = r.excluded + r.registry.projections_excluded;
    data.limited = r.registry.events_discarded != 0;
    for (const auto& [key, s] : r.registry.series) {
        const auto producer = r.producers.find(std::get<0>(key.first));
        const auto queue = r.queues.find(key.first);
        if (producer == r.producers.end() || queue == r.queues.end()) {
            data.limited = true;
            continue;
        }
        const auto& p = producer->second;
        data.streams.push_back({key, p.app_id.empty() ? p.application : p.app_id + " · " + p.application,
            s.first, s.last, s.count, s.covered,
            s.session.n && s.session.mean > 0 ? 1000.0 / s.session.mean : 0.0, s.session.mean,
            queue->second.missing, queue->second.dropped, s.inactive, s.ended});
        if (!selection || key != *selection) continue;
        data.series = s;
        data.origin = s.first;
        for (const auto& e : r.registry.events) if (e.stream == key) data.events.push_back(e.details);
        data.missing = queue->second.missing;
        data.dropped = queue->second.dropped;
        data.observations.assign(queue->second.recent.begin(), queue->second.recent.end());
    }
    return data;
}

void perflens::frames::Capture::set_threshold(double ms) {
    impl_->threshold.store(ms, std::memory_order_relaxed);
}

int perflens::frames::receiver_cli(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--replay") return replay(argc, argv, false);
    if (argc > 1 && std::string_view(argv[1]) == "--replay-exact") return replay(argc, argv, true);
    const bool test = argc == 2 && std::string_view(argv[1]) == "--self-test";
    const bool produce = argc >= 3 && std::string_view(argv[1]) == "--produce";
    const bool record = argc > 1 && std::string_view(argv[argc - 1]) == "--record";
    const int args = argc - record;
    int rate = 0, seconds = 3, nproducers = 1;
    if (produce) {
        if (!parse(argv[2], rate) || (argc >= 4 && !parse(argv[3], seconds)) || rate < 1 || rate > 360
            || seconds < 1 || seconds > 1800) {
            return 2;
        }
        const char* socket = std::getenv("PERFLENS_FRAME_SOCKET");
        if (!socket || !*socket) {
            std::cerr << "--produce requer PERFLENS_FRAME_SOCKET (ingestão já em execução).\n";
            return 2;
        }
        if (::geteuid() == 0) {
            return 2;
        }
        const auto clocks = perflens::core::check_clock_domain();
        if (!clocks.same_domain) {
            std::cerr << "CLOCK_MONOTONIC não coincide com steady_clock\n";
            return 1;
        }
        const int fd = connect_producer(socket);
        if (fd < 0) {
            std::cerr << "Socket de ingestão recusado.\n";
            return 1;
        }
        std::signal(SIGINT, stop);
        std::signal(SIGTERM, stop);
        std::signal(SIGPIPE, SIG_IGN);
        unsigned sent_losses{};
        const auto epoch = std::chrono::steady_clock::now();
        Present p{};
        p.pid = ::getpid();
        p.process_start = process_start(p.pid);
        p.instance = p.device = p.queue = p.targets[0].swapchain = 1;
        p.target_count = 1;
        p.flags = timings_sampled | individual_results;
        for (int i = 0; i < rate * seconds && !stopping; ++i) {
            std::this_thread::sleep_until(epoch + std::chrono::nanoseconds(i * 1'000'000'000ll / rate));
            p.sequence = i + 1;
            const auto c = monotonic_ns();
            p.enter_ns = p.return_ns = monotonic_ns();
            p.clock_cost_ns = p.enter_ns - c;
            p.dropped = sent_losses;
            const auto start = monotonic_ns();
            if (!publish(fd, p)) {
                ++sent_losses;
            }
            p.previous_send_ns = monotonic_ns() - start;
        }
        ::close(fd);
        std::cout << "produce_sent=" << (rate * seconds) << " losses=" << sent_losses << "\n";
        return sent_losses ? 1 : 0;
    }
    if (args >= 3 && args <= 5 && std::string_view(argv[1]) == "--synthetic") {
        if (!parse(argv[2], rate) || (args >= 4 && !parse(argv[3], seconds))
            || (args == 5 && !parse(argv[4], nproducers)) || rate < 1 || rate > 360
            || seconds < 1 || seconds > 1800 || nproducers < 1 || nproducers > 8) return 2;
    } else if (args != 1 && !test) {
        std::cerr << "Uso: perflens-frame-receiver [--self-test | [--synthetic FPS [SEGUNDOS [PRODUTORES]]] [--record]"
                     " | --produce FPS [SEGUNDOS]"
                     " | --replay DB SESSÃO [INÍCIO_NS FIM_NS [CURSOR]]\n"
                     " | --replay-exact DB SESSÃO PID STARTTIME INSTÂNCIA DISPOSITIVO FILA SWAPCHAIN [INÍCIO_NS FIM_NS]]\n";
        return 2;
    }
    if (::geteuid() == 0) return 2;
    Runtime runtime;
    if (!runtime.open()) {
        std::cerr << "Não foi possível criar o socket num XDG_RUNTIME_DIR privado e válido.\n";
        return 1;
    }
    if (test) {
        const bool result = self_test(runtime.path, runtime.fd);
        std::cout << (result ? "Protocolo e saturação: OK\n" : "Falha de autocheck\n");
        return result ? 0 : 1;
    }
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    std::signal(SIGPIPE, SIG_IGN);
    const auto clocks = perflens::core::check_clock_domain();
    if (!clocks.same_domain) {
        std::cerr << "CLOCK_MONOTONIC não coincide com steady_clock\n";
        return 1;
    }
    Receiver receiver;
    std::set<pid_t> children;
    int gate[2]{-1,-1};
    if (rate && ::pipe(gate) != 0) return 1;
    bool failed = false;
    for (int producer = 0; rate && producer < nproducers; ++producer) {
        const auto child = ::fork();
        if (child < 0) { failed = true; break; }
        if (child > 0) { children.insert(child); continue; }
        ::close(runtime.fd);
        ::close(gate[1]);
        char go{};
        if (::read(gate[0], &go, 1) != 1) ::_exit(1);
        ::close(gate[0]);
        const int fd = connect_producer(runtime.path.c_str());
        if (fd < 0) ::_exit(1);
        unsigned sent_losses{};
        const auto epoch = std::chrono::steady_clock::now();
        Present p{};
        p.pid = ::getpid();
        p.process_start = process_start(p.pid);
        p.instance = p.device = p.queue = p.targets[0].swapchain = 1;
        p.targets[1].swapchain = 2;
        p.target_count = producer % 2 ? 2 : 1;
        p.flags = timings_sampled | individual_results;
        for (int i = 0; i < rate * seconds && !stopping; ++i) {
            std::this_thread::sleep_until(epoch + std::chrono::nanoseconds(i * 1'000'000'000ll / rate));
            p.sequence = i + 1;
            const auto c = monotonic_ns();
            p.enter_ns = p.return_ns = monotonic_ns();
            p.clock_cost_ns = p.enter_ns - c;
            p.dropped = sent_losses;
            const auto start = monotonic_ns();
            if (!publish(fd, p)) ++sent_losses;
            p.previous_send_ns = monotonic_ns() - start;
        }
        ::close(fd);
        ::_exit(sent_losses ? 1 : 0);
    }
    receiver.synthetic_pids = children;
    sessions::Recorder recorder(rate != 0);
    if (record && !failed) {
        std::string error;
        perflens::core::TelemetrySnapshot snapshot{};
        snapshot.monotonic_ts = std::chrono::steady_clock::now();
        if (!recorder.open(error) || !recorder.exclusive()
            || !recorder.start("Frame Capture", "Entradas de vkQueuePresentKHR (Demo quando sintético)",
                {}, snapshot, {}, {}, {}, 0, error)) {
            failed = true;
            std::cerr << "Sessão não iniciada: " << error << '\n';
        } else {
            receiver.recorder = &recorder;
            std::cout << "sessão=" << recorder.current().id << " origem=" << (rate ? "demo" : "live") << '\n';
        }
    }
    const auto begin = monotonic_ns();
    if (!failed) std::cout << "PERFLENS_FRAME_SOCKET=" << runtime.path << '\n'
                           << "CLOCK_MONOTONIC corresponde a steady_clock\n" << std::flush;
    if (rate) {
        ::close(gate[0]);
        if (!failed && ::write(gate[1], "........", children.size()) != static_cast<ssize_t>(children.size()))
            failed = true;
        ::close(gate[1]);
    }
    auto next = std::chrono::steady_clock::now() + 1s;
    auto flush_at = std::chrono::steady_clock::now() + 250ms;
    while (!failed && !stopping && (!rate || !children.empty())) {
        pollfd p{runtime.fd, POLLIN, 0};
        if (::poll(&p, 1, 100) > 0) receiver.drain(runtime.fd);
        const auto now = std::chrono::steady_clock::now();
        if (now >= flush_at) { receiver.flush(); flush_at = now + 250ms; }
        if (now >= next) {
            receiver.detect_exits(runtime.fd);
            next = now + 1s;
        }
        for (auto it = children.begin(); it != children.end();) {
            int status{};
            if (::waitpid(*it, &status, WNOHANG) == *it) {
                failed |= !WIFEXITED(status) || WEXITSTATUS(status) != 0;
                it = children.erase(it);
            } else ++it;
        }
        if (record && recorder.state() == sessions::RecorderState::Failed) failed = true;
    }
    for (auto child : children) {
        ::kill(child, SIGTERM);
        int status{};
        while (::waitpid(child, &status, 0) == -1 && errno == EINTR) {}
    }
    receiver.drain(runtime.fd);
    receiver.detect_exits(runtime.fd);
    receiver.flush();
    const auto elapsed = monotonic_ns() - begin;
    if (receiver.recorder) {
        recorder.close();
        report_persistence(recorder.stats(), elapsed, receiver.received);
        failed |= recorder.state() != sessions::RecorderState::Completed
            || recorder.stats().frames_persisted != receiver.received;
    }
    if (rate) std::cout << "Origem sintética: " << rate << " apresentações/s\n";
    int buffer{};
    socklen_t bytes = sizeof(buffer);
    if (::getsockopt(runtime.fd, SOL_SOCKET, SO_RCVBUF, &buffer, &bytes) == 0)
        std::cout << "SO_RCVBUF_bytes=" << buffer << '\n';
    std::ifstream limit_file("/proc/sys/net/unix/max_dgram_qlen");
    unsigned qlen{};
    if (limit_file >> qlen) std::cout << "max_dgram_qlen_sistema=" << qlen << '\n';
    receiver.registry.finish();
    receiver.report(elapsed);
    if (std::ifstream status("/proc/self/status"); status) {
        for (std::string line; std::getline(status, line);)
            if (line.starts_with("VmHWM:") || line.starts_with("VmRSS:")) std::cout << line << '\n';
    }
    if (std::ifstream status("/proc/self/smaps_rollup"); status) {
        for (std::string line; std::getline(status, line);)
            if (line.starts_with("Pss:")) { std::cout << line << '\n'; break; }
    }
    return failed || (rate && !stopping && receiver.received != unsigned(rate * seconds * nproducers)) ? 1 : 0;
}
