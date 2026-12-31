#include "Recorder.hpp"

#include "Fingerprint.hpp"
#include "core/Version.hpp"
#include "core/telemetry/MetricStatus.hpp"
#include "platform/linux/ThreadName.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <pthread.h>
#include <random>
#include <sstream>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace perflens::sessions {
namespace {

std::string make_id() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::ostringstream o;
    o << std::hex << gen() << gen();
    return o.str();
}

std::int64_t mono_ns(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
}

std::uint64_t persist_bytes(const PersistSnapshot& snap) {
    std::uint64_t n = 256 + snap.frames.capacity() * sizeof(FrameObservation);
    for (const auto& p : snap.producers) n += 64 + p.comm.size() + p.declared_app.size();
    for (const auto& s : snap.samples) {
        n += 80 + s.metric_id.size() + s.entity.size() + s.unit.size() + s.status.size()
            + s.freshness.size() + s.reason.size();
    }
    for (const auto& e : snap.events) {
        n += 96 + e.event_id.size() + e.type.size() + e.metric.size() + e.entity.size()
            + e.evidence.size();
    }
    for (const auto& d : snap.diagnostics) {
        n += 160 + d.rule_id.size() + d.entity.size() + d.title.size() + d.category.size()
            + d.observation.size() + d.hypothesis.size() + d.limitations.size()
            + d.investigate.size() + d.life.size();
        for (const auto& ev : d.evidence) {
            n += ev.size();
        }
    }
    return n;
}

} // namespace

Recorder::Recorder(bool demonstration)
    : demonstration_(demonstration) {
    if (const char* env = std::getenv("PERFLENS_PERSIST_MS"); env && *env) {
        const auto ms = std::max(200, std::atoi(env));
        persist_delay_ns_ = static_cast<std::int64_t>(ms) * 1'000'000ll;
    }
}

Recorder::~Recorder() { close(); }

bool Recorder::open(std::string& error) {
    const auto paths = demonstration_ ? demo_paths() : live_paths();
    // Migrar um banco existente exige pedido explícito (perflens --migrate-sessions).
    const char* consent = std::getenv("PERFLENS_MIGRATE_SESSIONS");
    // O banco de demonstração só contém dados sintéticos: migra sozinho, com backup.
    const bool migrate = demonstration_ || (consent && std::string_view(consent) == "1");
    if (!store_.open(paths, true, error, migrate)) {
        const std::string exclusive_error = error;
        std::string read_error;
        (void)store_.open(paths, false, read_error);
        stats_.exclusive = false;
        stats_.last_error = exclusive_error.empty() ? read_error : exclusive_error;
        error = stats_.last_error;
        return true;
    }
    (void)store_.recover_abandoned();
    stats_.exclusive = store_.exclusive();
    if (!stats_.exclusive && stats_.last_error.empty()) {
        stats_.last_error = error.empty() ? "sem escritor exclusivo" : error;
    }
    if (stats_.last_error.empty()) {
        stats_.last_error = error;
    }
    writer_ = std::jthread([this](std::stop_token stop) { writer_loop(stop); });
    return true;
}

void Recorder::close() {
    const auto current_state = state();
    if (current_state == RecorderState::Recording || current_state == RecorderState::Paused) {
        stop();
    }
    if (writer_.joinable()) {
        writer_.request_stop();
        cv_.notify_all();
        writer_.join();
    }
    store_.close();
}

bool Recorder::start(std::string name, std::string description, WorkloadMeta workload,
                     const core::TelemetrySnapshot& snapshot,
                     const platform::linuxos::SystemIdentity& identity, std::string_view qt_version,
                     std::string_view lua_manifest, int interval_ms, std::string& error) {
    std::lock_guard lock(mutex_);
    if (!store_.exclusive()) {
        error = "sem escritor exclusivo";
        return false;
    }
    if (state_ == RecorderState::Recording || state_ == RecorderState::Paused
        || state_ == RecorderState::Finalizing || !samples_.empty()) {
        error = "já existe uma gravação ativa nesta instância";
        return false;
    }
    SessionSummary row;
    row.id = make_id();
    row.name = name.empty() ? "Sessão" : std::move(name);
    row.description = std::move(description);
    row.origin = demonstration_ ? "demo" : "live";
    row.state = to_string(RecorderState::Recording);
    row.started_unix = static_cast<std::int64_t>(std::time(nullptr));
    row.perflens_version = core::kAppVersion;
    row.lua_rules_version = std::string(lua_manifest);
    row.interval_ms = interval_ms;
    row.hardware_summary = hardware_summary(snapshot);
    row.limitations = "Não persiste reused; ausências não são zero; processos detalhados desligados.";
    const auto fp = build_fingerprint(snapshot, identity, workload, qt_version, demonstration_);
    if (!store_.insert_session(row, fp, error)) {
        return false;
    }
    {
        current_ = row;
        origin_ns_ = mono_ns(snapshot.monotonic_ts);
        state_ = RecorderState::Recording;
        last_diag_life_.clear();
        last_diag_updated_.clear();
        last_event_end_.clear();
        stats_.dropped = 0;
        stats_.coverage_loss = false;
        stats_.persisted = 0;
        stats_.frames_persisted = stats_.frames_dropped = 0;
        frame_epoch_ = 1;
        frame_floor_ns_ = frames::monotonic_ns();
        frame_accepting_ = true;
        announced_producers_.clear();
        identified_producers_.clear();
        stats_.useful_bytes = 0;
        rec_origin_ = std::chrono::steady_clock::now();
        pause_accum_ns_ = 0;
        frozen_elapsed_ns_ = 0;
    }
    return true;
}

void Recorder::pause() {
    enqueue(Control{Control::Pause, {}}, false);
}

void Recorder::resume() {
    enqueue(Control{Control::Resume, {}}, false);
}

void Recorder::stop() {
    enqueue(Control{Control::Stop, {}}, false);
}

void Recorder::add_marker(PersistMarker marker) {
    enqueue(Control{Control::Marker, std::move(marker)}, false);
}

void Recorder::enqueue(Item item, bool droppable) {
    std::lock_guard lock(mutex_);
    std::uint64_t bytes = 64;
    if (const auto* snap = std::get_if<PersistSnapshot>(&item)) {
        bytes = persist_bytes(*snap);
    }
    if (droppable) {
        if (state_ != RecorderState::Recording) return;
        if (static_cast<int>(samples_.size()) >= kQueueLimit || queue_bytes_ + bytes > kQueueMemoryBytes) {
            ++stats_.dropped;
            stats_.coverage_loss = true;
            pending_dropped_ += 1;
            return;
        }
        queue_bytes_ += bytes;
        samples_.push_back(std::move(item));
    } else if (auto* c = std::get_if<Control>(&item)) {
        if (c->kind == Control::Pause || c->kind == Control::Stop) frame_accepting_ = false;
        controls_.push_back(*c);
    } else {
        queue_bytes_ += bytes;
        samples_.push_back(std::move(item));
    }
    stats_.queue_depth = static_cast<int>(samples_.size() + controls_.size());
    stats_.queue_peak = std::max(stats_.queue_peak, stats_.queue_depth);
    stats_.queue_bytes = queue_bytes_;
    stats_.queue_bytes_peak = std::max(stats_.queue_bytes_peak, queue_bytes_);
    cv_.notify_one();
}

bool Recorder::ingest_frames(std::vector<FrameObservation> observations, std::vector<ProducerRecord> producers) {
    if (observations.empty() || observations.size() > 256) return false;
    std::lock_guard lock(mutex_);
    if (!frame_accepting_ || state_ != RecorderState::Recording) return false;
    std::erase_if(observations, [&](const auto& f) { return f.call.enter_ns < frame_floor_ns_; });
    if (observations.empty()) return false;
    PersistSnapshot batch;
    batch.frame_only = true;
    batch.enqueued_ns = mono_ns(std::chrono::steady_clock::now());
    for (auto& f : observations) {
        f.recording_epoch = frame_epoch_;
        batch.rel_ns = std::max(batch.rel_ns, static_cast<std::int64_t>(f.call.enter_ns) - origin_ns_);
    }
    batch.frames = std::move(observations);
    // Identidade pode chegar depois da primeira observação: reenvia só se ainda
    // não havia declared_app ou se o produtor é novo.
    std::erase_if(producers, [&](const auto& p) {
        const auto key = std::pair{p.pid, p.process_start};
        return announced_producers_.contains(key)
            && (p.declared_app.empty() || identified_producers_.contains(key));
    });
    batch.producers = std::move(producers);
    const auto bytes = persist_bytes(batch);
    if (samples_.size() >= kQueueLimit || bytes > kQueueMemoryBytes - queue_bytes_) {
        stats_.frames_dropped += batch.frames.size();
        ++frame_epoch_;
        return false;
    }
    for (const auto& p : batch.producers) {
        const auto key = std::pair{p.pid, p.process_start};
        announced_producers_.insert(key);
        if (!p.declared_app.empty()) identified_producers_.insert(key);
    }
    queue_bytes_ += bytes;
    samples_.emplace_back(std::move(batch));
    stats_.queue_depth = static_cast<int>(samples_.size() + controls_.size());
    stats_.queue_peak = std::max(stats_.queue_peak, stats_.queue_depth);
    stats_.queue_bytes = queue_bytes_;
    stats_.queue_bytes_peak = std::max(stats_.queue_bytes_peak, queue_bytes_);
    cv_.notify_one();
    return true;
}

PersistSnapshot Recorder::compact(const core::TelemetrySnapshot& snapshot,
                                  const std::vector<diagnostics::DiagnosticRecord>& diagnostics,
                                  const std::vector<temporal::TemporalEvent>& events) {
    PersistSnapshot out;
    const auto rel = mono_ns(snapshot.monotonic_ts) - origin_ns_;
    out.rel_ns = rel < 0 ? 0 : rel;
    out.wall_unix = std::chrono::duration_cast<std::chrono::seconds>(snapshot.wall_ts.time_since_epoch()).count();
    out.stats = snapshot.stats;
    out.samples.reserve(snapshot.samples.size());
    for (const auto& [id, sample] : snapshot.samples) {
        if (sample.freshness == core::ObservationFreshness::Reused) {
            continue;
        }
        PersistSample s;
        s.metric_id = id;
        s.entity = sample.entity;
        s.unit = sample.unit;
        s.rel_ns = out.rel_ns;
        s.status = std::string(core::to_string(sample.status));
        s.freshness = std::string(core::to_string(sample.freshness));
        s.reason = sample.unavailable_reason;
        if (sample.ingestible()) {
            s.value = sample.value;
        }
        out.samples.push_back(std::move(s));
    }
    for (const auto& ev : events) {
        PersistEvent e;
        e.event_id = ev.id;
        e.type = temporal::to_string(ev.type);
        e.metric = ev.metric;
        e.entity = ev.entity;
        e.start_ns = ev.start_ns - origin_ns_;
        e.end_ns = ev.end_ns - origin_ns_;
        e.active = ev.active;
        e.observed = ev.observed;
        e.evidence = ev.evidence;
        out.events.push_back(std::move(e));
    }
    for (const auto& rec : diagnostics) {
        PersistDiagnostic d;
        d.rule_id = rec.rule_id;
        d.rule_version = rec.rule_version;
        d.entity = rec.entity;
        d.title = rec.title;
        d.category = rec.category;
        d.observation = rec.observation;
        d.hypothesis = rec.hypothesis;
        d.limitations = rec.limitations;
        d.investigate = rec.investigate;
        d.life = diagnostics::to_string(rec.life);
        d.start_ns = rec.start_ns - origin_ns_;
        d.updated_ns = rec.updated_ns - origin_ns_;
        d.window_seconds = rec.window_seconds;
        d.evidence = rec.evidence;
        out.diagnostics.push_back(std::move(d));
    }
    return out;
}

void Recorder::ingest(const core::TelemetrySnapshot& snapshot,
                      const std::vector<diagnostics::DiagnosticRecord>& diagnostics,
                      const std::vector<temporal::TemporalEvent>& events) {
    RecorderState st;
    {
        std::lock_guard lock(mutex_);
        st = state_;
    }
    if (st != RecorderState::Recording) {
        return;
    }
    auto packed = compact(snapshot, diagnostics, events);
    {
        std::lock_guard lock(mutex_);
        last_rel_ns_ = packed.rel_ns;
        filter_redundant(packed);
        packed.enqueued_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                 std::chrono::steady_clock::now().time_since_epoch())
                                 .count();
    }
    enqueue(std::move(packed), true);
}

void Recorder::ingest_derived(std::vector<PersistSample> samples) {
    if (samples.empty()) {
        return;
    }
    RecorderState st;
    std::int64_t rel = 0;
    {
        std::lock_guard lock(mutex_);
        st = state_;
        rel = last_rel_ns_;
    }
    if (st != RecorderState::Recording) {
        return;
    }
    PersistSnapshot snap;
    snap.rel_ns = rel;
    snap.wall_unix = std::chrono::duration_cast<std::chrono::seconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    for (auto& s : samples) {
        if (s.rel_ns <= 0) {
            s.rel_ns = rel;
        }
    }
    snap.samples = std::move(samples);
    enqueue(std::move(snap), true);
}

void Recorder::filter_redundant(PersistSnapshot& packed) {
    std::vector<PersistEvent> events;
    events.reserve(packed.events.size());
    for (auto& e : packed.events) {
        const auto it = last_event_end_.find(e.event_id);
        const auto sig = e.end_ns ^ (e.active ? 1 : 0) ^ (static_cast<std::int64_t>(e.observed * 1000.0) << 1);
        if (it == last_event_end_.end() || it->second != sig) {
            last_event_end_[e.event_id] = sig;
            events.push_back(std::move(e));
        }
    }
    packed.events = std::move(events);

    std::vector<PersistDiagnostic> diags;
    diags.reserve(packed.diagnostics.size());
    for (auto& d : packed.diagnostics) {
        const auto key = d.rule_id + '\n' + d.entity;
        const auto life_it = last_diag_life_.find(key);
        const auto upd_it = last_diag_updated_.find(key);
        if (life_it == last_diag_life_.end() || life_it->second != d.life || upd_it == last_diag_updated_.end()
            || upd_it->second != d.updated_ns) {
            last_diag_life_[key] = d.life;
            last_diag_updated_[key] = d.updated_ns;
            diags.push_back(std::move(d));
        }
    }
    packed.diagnostics = std::move(diags);
}

void Recorder::check_budgets() {
    std::uint64_t physical{}, useful{}, wal{};
    std::int64_t last_ns = 0;
    {
        std::lock_guard lock(mutex_);
        if (state_ != RecorderState::Recording && state_ != RecorderState::Paused) return;
        physical = stats_.db_bytes + stats_.wal_bytes + stats_.shm_bytes;
        useful = stats_.useful_bytes;
        wal = stats_.wal_bytes;
        last_ns = std::max(last_rel_ns_, current_.last_sample_ns);
    }
    const char* reason = nullptr;
    if (useful > kSessionBudgetBytes) {
        reason = "orçamento lógico da sessão excedido (256 MiB)";
    } else if (wal > kWalBudgetBytes) {
        reason = "orçamento físico do WAL excedido (64 MiB)";
    } else if (physical > kPhysicalBudgetBytes) {
        reason = "orçamento físico SQLite+WAL+SHM excedido (512 MiB)";
    } else if (physical > kGlobalBudgetBytes) {
        reason = "orçamento global de armazenamento excedido (1 GiB)";
    } else if (store_.free_bytes() < kMinFreeBytes) {
        reason = "espaço livre abaixo de 512 MiB";
    } else if (last_ns > kMaxDurationNs) {
        reason = "duração máxima da sessão atingida (2 h)";
    }
    if (reason == nullptr) {
        return;
    }
    std::lock_guard lock(mutex_);
    if (state_ == RecorderState::Recording || state_ == RecorderState::Paused) {
        stats_.last_error = reason;
        frame_accepting_ = false;
        controls_.push_back(Control{Control::Stop, {}, reason});
        cv_.notify_one();
    }
}

void Recorder::sample_writer_costs(PersistenceStats& st) {
    const auto now = std::chrono::steady_clock::now();
    std::ifstream io("/proc/self/io");
    std::string line;
    std::uint64_t write_bytes = st.io_write_bytes;
    while (std::getline(io, line)) {
        if (line.rfind("write_bytes:", 0) == 0) {
            write_bytes = static_cast<std::uint64_t>(std::strtoull(line.c_str() + 12, nullptr, 10));
        }
    }
    st.io_write_bytes = write_bytes;
    if (writer_tid_ > 0) {
        const auto path = "/proc/self/task/" + std::to_string(writer_tid_) + "/stat";
        std::ifstream in(path);
        std::string statline;
        if (std::getline(in, statline)) {
            const auto rp = statline.rfind(')');
            if (rp != std::string::npos) {
                std::istringstream rest(statline.substr(rp + 1));
                std::string tok;
                for (int i = 0; i < 11; ++i) {
                    rest >> tok;
                }
                std::uint64_t ut = 0;
                std::uint64_t stt = 0;
                rest >> ut >> stt;
                const auto ticks = ut + stt;
                if (writer_ticks_ > 0) {
                    const auto dt = std::chrono::duration<double>(now - writer_cpu_t_).count();
                    const long clk = ::sysconf(_SC_CLK_TCK);
                    if (dt > 0 && clk > 0 && ticks >= writer_ticks_) {
                        st.writer_cpu_percent =
                            100.0 * static_cast<double>(ticks - writer_ticks_) / (static_cast<double>(clk) * dt);
                    }
                }
                writer_ticks_ = ticks;
                writer_cpu_t_ = now;
            }
        }
    }
    if (rate_t_.time_since_epoch().count() != 0) {
        const auto dt = std::chrono::duration<double>(now - rate_t_).count();
        if (dt > 0.2) {
            st.persist_per_s = static_cast<double>(st.persisted - last_persisted_) / dt;
            st.useful_bytes_per_s = static_cast<double>(st.useful_bytes - last_useful_) / dt;
            st.io_write_bytes_per_s = static_cast<double>(write_bytes - last_io_write_) / dt;
            st.txn_per_s = static_cast<double>(st.txns - last_txns_) / dt;
            const auto du = st.useful_bytes - last_useful_;
            const auto dw = write_bytes - last_io_write_;
            st.write_amp = du > 0 ? static_cast<double>(dw) / static_cast<double>(du) : 0.0;
        }
    }
    last_persisted_ = st.persisted;
    last_useful_ = st.useful_bytes;
    last_io_write_ = write_bytes;
    last_txns_ = st.txns;
    rate_t_ = now;
    rusage usage{};
    if (::getrusage(RUSAGE_THREAD, &usage) == 0) {
        const auto ms = [](timeval t) { return 1000. * t.tv_sec + t.tv_usec / 1000.; };
        st.writer_cpu_ms = ms(usage.ru_utime) + ms(usage.ru_stime);
    }
}

void Recorder::drain_snapshots(std::deque<Item>& snaps, std::string& error) {
    std::vector<PersistSnapshot> batch;
    batch.reserve(snaps.size());
    for (auto& item : snaps) {
        if (auto* snap = std::get_if<PersistSnapshot>(&item)) {
            batch.push_back(std::move(*snap));
        }
    }
    snaps.clear();
    std::string id;
    std::int64_t origin = 0;
    PersistenceStats written;
    {
        std::lock_guard lock(mutex_);
        id = current_.id;
        origin = origin_ns_;
        if (state_ == RecorderState::Failed) {
            for (const auto& snap : batch) stats_.frames_dropped += snap.frames.size();
            return;
        }
        written = stats_;
    }
    if (id.empty() || batch.empty()) {
        return;
    }
    if (!store_.write_snapshots(id, batch, origin, written, error)) {
        std::lock_guard lock(mutex_);
        stats_.last_error = error;
        for (const auto& snap : batch) stats_.frames_dropped += snap.frames.size();
        frame_accepting_ = false;
        state_ = RecorderState::Failed;
        current_.state = to_string(state_);
        std::string state_error;
        (void)store_.update_state(id, RecorderState::Failed, static_cast<std::int64_t>(std::time(nullptr)),
                                  current_.last_sample_ns, error, state_error);
    } else {
        std::lock_guard lock(mutex_);
        stats_.persisted = written.persisted;
        stats_.frames_persisted = written.frames_persisted;
        stats_.useful_bytes = written.useful_bytes;
        stats_.txns = written.txns;
        stats_.txn_ms = written.txn_ms;
        stats_.commit_ms = written.commit_ms;
        stats_.write_batch_ms = written.write_batch_ms;
        stats_.snapshots_per_txn = written.snapshots_per_txn;
        stats_.queue_wait_ms = written.queue_wait_ms;
        stats_.frame_ingest_to_commit_ms = written.frame_ingest_to_commit_ms;
        for (const auto& snap : batch) current_.last_sample_ns = std::max(current_.last_sample_ns, snap.rel_ns);
    }
}

void Recorder::writer_loop(std::stop_token stop) {
    perflens::platform::linuxos::set_thread_name("pl-sess-wr");
    writer_tid_ = static_cast<long>(::syscall(SYS_gettid));
    last_heartbeat_ = std::chrono::steady_clock::now();
    last_sizes_ = last_heartbeat_;
    last_budget_ = last_heartbeat_;
    last_checkpoint_ = last_heartbeat_;
    rate_t_ = last_heartbeat_;

    for (;;) {
        std::deque<Control> ctrls;
        std::deque<Item> snaps;
        {
            std::unique_lock lock(mutex_);
            auto batch_ready = [&] {
                if (samples_.empty()) {
                    return false;
                }
                if (state_ != RecorderState::Recording) {
                    return true;
                }
                if (static_cast<int>(samples_.size()) >= std::min(kPersistMaxSnapshots, kQueueLimit - 2)) {
                    return true;
                }
                if (queue_bytes_ >= kPersistMaxBytes) {
                    return true;
                }
                if (const auto* snap = std::get_if<PersistSnapshot>(&samples_.front())) {
                    if (snap->enqueued_ns > 0) {
                        const auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                std::chrono::steady_clock::now().time_since_epoch())
                                                .count();
                        return now_ns - snap->enqueued_ns >= persist_delay_ns_;
                    }
                }
                return false;
            };
            std::chrono::milliseconds wait{15000};
            if (state_ == RecorderState::Recording && !samples_.empty()) {
                wait = std::chrono::milliseconds{
                    std::max<std::int64_t>(1, persist_delay_ns_ / 1'000'000)};
                if (const auto* snap = std::get_if<PersistSnapshot>(&samples_.front())) {
                    if (snap->enqueued_ns > 0) {
                        const auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                std::chrono::steady_clock::now().time_since_epoch())
                                                .count();
                        const auto remain = persist_delay_ns_ - (now_ns - snap->enqueued_ns);
                        wait = std::chrono::milliseconds{std::max<std::int64_t>(1, remain / 1'000'000)};
                    }
                }
            }
            if (controls_.empty() && !batch_ready() && !stop.stop_requested())
                cv_.wait_for(lock, wait);
            if (stop.stop_requested() && controls_.empty() && samples_.empty()) break;
            if (controls_.empty() && !batch_ready() && !stop.stop_requested() && !samples_.empty())
                continue; // recompute deadline after the first enqueue
            ctrls.swap(controls_);
            const bool flush_all = stop.stop_requested() || !ctrls.empty() || state_ != RecorderState::Recording;
            const int take = flush_all ? static_cast<int>(samples_.size())
                                       : std::min(kPersistMaxSnapshots, static_cast<int>(samples_.size()));
            for (int i = 0; i < take; ++i) {
                std::uint64_t bytes = 64;
                if (const auto* snap = std::get_if<PersistSnapshot>(&samples_.front())) {
                    bytes = persist_bytes(*snap);
                }
                if (queue_bytes_ >= bytes) {
                    queue_bytes_ -= bytes;
                } else {
                    queue_bytes_ = 0;
                }
                snaps.push_back(std::move(samples_.front()));
                samples_.pop_front();
            }
            stats_.queue_depth = static_cast<int>(samples_.size() + controls_.size());
            stats_.queue_bytes = queue_bytes_;
        }

        std::string error;
        const auto now = std::chrono::steady_clock::now();
        if (now - last_heartbeat_ >= std::chrono::seconds{15}) {
            (void)store_.heartbeat(error);
            last_heartbeat_ = now;
        }

        std::int64_t dropped_flush = 0;
        std::string drop_id;
        {
            std::lock_guard lock(mutex_);
            dropped_flush = pending_dropped_;
            pending_dropped_ = 0;
            drop_id = current_.id;
        }
        if (dropped_flush > 0 && !drop_id.empty()) {
            (void)store_.bump_dropped(drop_id, dropped_flush, error);
        }

        drain_snapshots(snaps, error);

        bool stopping = false;
        for (auto& c : ctrls) {
            std::lock_guard lock(mutex_);
            if (c.kind == Control::Pause && state_ == RecorderState::Recording) {
                state_ = RecorderState::Paused;
                pause_origin_ = std::chrono::steady_clock::now();
                (void)store_.update_state(current_.id, RecorderState::Paused, 0, 0, {}, error);
                PersistMarker gap{"pause", "Pausa de gravação", "Lacuna; coleta ao vivo pode continuar.", 0};
                if (current_.last_sample_ns) {
                    gap.rel_ns = current_.last_sample_ns;
                }
                (void)store_.write_marker(current_.id, gap, error);
            } else if (c.kind == Control::Resume && state_ == RecorderState::Paused) {
                pause_accum_ns_ += std::chrono::duration_cast<std::chrono::nanoseconds>(
                                       std::chrono::steady_clock::now() - pause_origin_)
                                       .count();
                state_ = RecorderState::Recording;
                ++frame_epoch_;
                frame_floor_ns_ = frames::monotonic_ns();
                frame_accepting_ = true;
                (void)store_.update_state(current_.id, RecorderState::Recording, 0, 0, {}, error);
            } else if (c.kind == Control::Stop &&
                       (state_ == RecorderState::Recording || state_ == RecorderState::Paused ||
                        state_ == RecorderState::Finalizing)) {
                stopping = true;
                frame_accepting_ = false;
                frozen_elapsed_ns_ = recording_elapsed_ns_unlocked();
                state_ = RecorderState::Finalizing;
            } else if (c.kind == Control::Marker && !current_.id.empty()) {
                (void)store_.write_marker(current_.id, c.marker, error);
            }
        }

        if (stopping) {
            const auto tfin = std::chrono::steady_clock::now();
            std::deque<Item> rest;
            {
                std::lock_guard lock(mutex_);
                rest.swap(samples_);
                queue_bytes_ = 0;
                stats_.queue_depth = static_cast<int>(controls_.size());
                stats_.queue_bytes = 0;
            }
            drain_snapshots(rest, error);
            std::lock_guard lock(mutex_);
            if (state_ != RecorderState::Failed) {
                std::string interrupt;
                for (const auto& c : ctrls)
                    if (c.kind == Control::Stop && !c.reason.empty()) interrupt = c.reason;
                if (stats_.frames_dropped && interrupt.empty()) interrupt = "perda na persistência de frames";
                (void)store_.update_state(current_.id, RecorderState::Finalizing, 0, 0, interrupt, error);
                const auto ended = static_cast<std::int64_t>(std::time(nullptr));
                const bool finalized = store_.update_state(current_.id, RecorderState::Completed, ended,
                                                           current_.last_sample_ns, interrupt, error);
                state_ = finalized ? RecorderState::Completed : RecorderState::Failed;
                current_.state = to_string(state_);
            }
            stats_.wal_bytes_peak = std::max(stats_.wal_bytes_peak, store_.sizes().wal_bytes);
            (void)store_.checkpoint(true, stats_, error);
            stats_.finalize_ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tfin).count();
            last_checkpoint_ = std::chrono::steady_clock::now();
        }

        const bool poll_sizes = now - last_sizes_ >= std::chrono::seconds{2} || stopping;
        bool need_checkpoint = false;
        {
            std::lock_guard lock(mutex_);
            need_checkpoint = state_ == RecorderState::Recording && stats_.wal_bytes > kCheckpointWalBytes
                && now - last_checkpoint_ >= std::chrono::seconds{8};
        }
        PersistenceStats sz{};
        PersistenceStats ck{};
        if (poll_sizes) sz = store_.sizes();
        if (need_checkpoint) {
            (void)store_.checkpoint(false, ck, error);
            last_checkpoint_ = now;
            sz = store_.sizes();
        }
        {
            std::lock_guard lock(mutex_);
            if (need_checkpoint) {
                stats_.checkpoint_ms = ck.checkpoint_ms;
                stats_.wal_frames = ck.wal_frames;
                stats_.wal_checkpointed = ck.wal_checkpointed;
                stats_.wal_pending = ck.wal_pending;
                stats_.checkpoint_rc = ck.checkpoint_rc;
                stats_.checkpoint_reset_rc = ck.checkpoint_reset_rc;
                stats_.checkpoints += ck.checkpoints;
                stats_.checkpoints_full += ck.checkpoints_full;
                stats_.checkpoints_partial += ck.checkpoints_partial;
                if (!ck.checkpoint_result.empty()) stats_.checkpoint_result = ck.checkpoint_result;
            }
            if (poll_sizes || need_checkpoint) {
                stats_.db_bytes = sz.db_bytes;
                stats_.wal_bytes = sz.wal_bytes;
                stats_.wal_bytes_peak = std::max(stats_.wal_bytes_peak, sz.wal_bytes);
                stats_.shm_bytes = sz.shm_bytes;
                if (!sz.journal_mode.empty()) {
                    stats_.journal_mode = sz.journal_mode;
                    stats_.synchronous = sz.synchronous;
                    stats_.wal_autocheckpoint = sz.wal_autocheckpoint;
                    stats_.page_size = sz.page_size;
                    stats_.journal_size_limit = sz.journal_size_limit;
                    stats_.busy_timeout_ms = sz.busy_timeout_ms;
                }
                last_sizes_ = now;
                sample_writer_costs(stats_);
            }
            stats_.exclusive = store_.exclusive();
            if (!error.empty()) stats_.last_error = error;
        }
        if (now - last_budget_ >= std::chrono::seconds{5}) {
            check_budgets();
            last_budget_ = now;
        }
    }
}

RecorderState Recorder::state() const {
    std::lock_guard lock(mutex_);
    return state_;
}

PersistenceStats Recorder::stats() const {
    std::lock_guard lock(mutex_);
    return stats_;
}

SessionSummary Recorder::current() const {
    std::lock_guard lock(mutex_);
    return current_;
}

std::int64_t Recorder::recording_elapsed_ns_unlocked() const {
    if (state_ == RecorderState::Idle || rec_origin_.time_since_epoch().count() == 0) {
        return frozen_elapsed_ns_;
    }
    if (state_ == RecorderState::Completed || state_ == RecorderState::Failed || state_ == RecorderState::Finalizing
        || state_ == RecorderState::Interrupted) {
        return frozen_elapsed_ns_;
    }
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = now - rec_origin_;
    auto pause = pause_accum_ns_;
    if (state_ == RecorderState::Paused) {
        pause += std::chrono::duration_cast<std::chrono::nanoseconds>(
                     now - pause_origin_)
                     .count();
    }
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count() - pause;
    return ns < 0 ? 0 : ns;
}

std::int64_t Recorder::recording_elapsed_ns() const {
    std::lock_guard lock(mutex_);
    return recording_elapsed_ns_unlocked();
}

bool Recorder::exclusive() const { return store_.exclusive(); }

} // namespace perflens::sessions
