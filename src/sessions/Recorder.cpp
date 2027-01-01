#include "Recorder.hpp"

#include "Fingerprint.hpp"
#include "core/Version.hpp"
#include "core/telemetry/MetricStatus.hpp"
#include "platform/linux/ThreadName.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <pthread.h>
#include <random>
#include <sstream>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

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
    std::lock_guard lifecycle(lifecycle_mutex_);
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
    std::lock_guard lifecycle(lifecycle_mutex_);
    const auto current_state = state();
    if (current_state == RecorderState::Recording || current_state == RecorderState::Paused) {
        stop();
    }
    if (writer_.joinable()) {
        {
            std::lock_guard lock(mutex_);
            writer_.request_stop();
        }
        cv_.notify_all();
        writer_.join();
    }
    store_.close();
}

bool Recorder::start(std::string name, std::string description, WorkloadMeta workload,
                     const core::TelemetrySnapshot& snapshot,
                     const platform::linuxos::SystemIdentity& identity, std::string_view qt_version,
                     std::string_view lua_manifest, int interval_ms, std::string& error) {
    // Serializa apenas o ciclo de vida. A coleta e as consultas de estado não
    // precisam esperar pelo fingerprint nem pela transação de abertura.
    std::lock_guard lifecycle(lifecycle_mutex_);
    if (!store_.exclusive()) {
        error = "sem escritor exclusivo";
        return false;
    }
    {
        std::lock_guard lock(mutex_);
        if (state_ == RecorderState::Recording || state_ == RecorderState::Paused
            || state_ == RecorderState::Finalizing || !samples_.empty() || !controls_.empty()) {
            error = "já existe uma gravação ativa nesta instância";
            return false;
        }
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
        std::lock_guard lock(mutex_);
        current_ = std::move(row);
        origin_ns_ = mono_ns(snapshot.monotonic_ts);
        ++recording_generation_;
        last_rel_ns_ = 0;
        pending_dropped_ = 0;
        state_ = RecorderState::Recording;
        last_diag_life_.clear();
        last_diag_updated_.clear();
        last_events_.clear();
        stats_.dropped = 0;
        stats_.coverage_loss = false;
        stats_.persisted = 0;
        stats_.frames_persisted = stats_.frames_dropped = 0;
        frame_epoch_ = 1;
        frame_floor_ns_ = frames::monotonic_ns();
        accepting_ = true;
        stopping_ = false;
        announced_producers_.clear();
        identified_producers_.clear();
        stats_.useful_bytes = 0;
        rec_origin_ = std::chrono::steady_clock::now();
        segment_start_ns_ = mono_ns(rec_origin_);
        last_telemetry_ns_ = 0;
        pause_accum_ns_ = 0;
        frozen_elapsed_ns_ = 0;
    }
    return true;
}

void Recorder::pause() {
    enqueue_control(Control{Control::Pause, {}});
}

void Recorder::resume() {
    enqueue_control(Control{Control::Resume, {}});
}

void Recorder::stop() {
    enqueue_control(Control{Control::Stop, {}});
}

void Recorder::add_marker(PersistMarker marker) {
    enqueue_control(Control{Control::Marker, std::move(marker)});
}

void Recorder::enqueue_control(Control control) {
    std::lock_guard lock(mutex_);
    if (stopping_ || (state_ != RecorderState::Recording && state_ != RecorderState::Paused)) return;
    if (control.kind == Control::Stop) stopping_ = true;
    if (control.kind == Control::Pause || stopping_) accepting_ = false;
    controls_.push_back(std::move(control));
    update_queue_locked();
}

bool Recorder::enqueue_locked(PersistSnapshot&& snapshot, std::uint64_t bytes) {
    last_rel_ns_ = std::max(last_rel_ns_, snapshot.rel_ns);
    if (samples_.size() >= kQueueLimit || bytes > kQueueMemoryBytes - queue_bytes_) {
        ++stats_.dropped;
        stats_.coverage_loss = true;
        ++pending_dropped_;
        return false;
    }
    snapshot.enqueued_ns = mono_ns(std::chrono::steady_clock::now());
    samples_.push_back({std::move(snapshot), bytes});
    queue_bytes_ += bytes;
    update_queue_locked();
    return true;
}

void Recorder::update_queue_locked() {
    stats_.queue_depth = static_cast<int>(samples_.size() + controls_.size());
    stats_.queue_peak = std::max(stats_.queue_peak, stats_.queue_depth);
    stats_.queue_bytes = queue_bytes_;
    stats_.queue_bytes_peak = std::max(stats_.queue_bytes_peak, queue_bytes_);
    cv_.notify_one();
}

bool Recorder::ingest_frames(std::vector<FrameObservation> observations, std::vector<ProducerRecord> producers) {
    if (observations.empty() || observations.size() > 256) return false;
    std::lock_guard lock(mutex_);
    if (!accepting_ || state_ != RecorderState::Recording) return false;
    std::erase_if(observations, [&](const auto& f) { return f.call.enter_ns < frame_floor_ns_; });
    if (observations.empty()) return false;
    PersistSnapshot batch;
    batch.frame_only = true;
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
        stats_.coverage_loss = true;
        ++frame_epoch_;
        return false;
    }
    for (const auto& p : batch.producers) {
        const auto key = std::pair{p.pid, p.process_start};
        announced_producers_.insert(key);
        if (!p.declared_app.empty()) identified_producers_.insert(key);
    }
    return enqueue_locked(std::move(batch), bytes);
}

PersistSnapshot Recorder::compact(const core::TelemetrySnapshot& snapshot,
                                  const std::vector<diagnostics::DiagnosticRecord>& diagnostics,
                                  const std::vector<temporal::TemporalEvent>& events,
                                  std::int64_t origin_ns) {
    PersistSnapshot out;
    const auto batch_ns = mono_ns(snapshot.monotonic_ts);
    out.rel_ns = batch_ns - origin_ns;
    out.wall_unix = std::chrono::duration_cast<std::chrono::seconds>(snapshot.wall_ts.time_since_epoch()).count();
    // Só estes campos são persistidos; não copiar os vetores de threads e coletores.
    out.stats.total_duration_ms = snapshot.stats.total_duration_ms;
    out.stats.engine_duration_ms = snapshot.stats.engine_duration_ms;
    out.stats.lua_duration_ms = snapshot.stats.lua_duration_ms;
    out.stats.dropped_snapshots = snapshot.stats.dropped_snapshots;
    out.samples.reserve(snapshot.samples.size());
    for (const auto& [id, sample] : snapshot.samples) {
        const auto at_ns = mono_ns(sample.monotonic_ts);
        if (sample.freshness == core::ObservationFreshness::Reused || at_ns <= 0
            || at_ns < origin_ns || at_ns > batch_ns) {
            continue;
        }
        PersistSample s;
        s.metric_id = id;
        s.entity = sample.entity;
        s.unit = sample.unit;
        s.rel_ns = at_ns - origin_ns;
        s.status = std::string(core::to_string(sample.status));
        s.freshness = std::string(core::to_string(sample.freshness));
        s.reason = sample.unavailable_reason;
        if (sample.ingestible() && std::isfinite(sample.value)) {
            s.value = sample.value;
        } else if (sample.ingestible()) {
            s.status = core::to_string(core::MetricStatus::Error);
            if (s.reason.empty()) s.reason = "valor não finito";
        }
        out.samples.push_back(std::move(s));
    }
    for (const auto& ev : events) {
        if (!std::isfinite(ev.observed)) continue;
        PersistEvent e;
        e.event_id = ev.id;
        e.type = temporal::to_string(ev.type);
        e.metric = ev.metric;
        e.entity = ev.entity;
        e.start_ns = ev.start_ns - origin_ns;
        e.end_ns = ev.end_ns - origin_ns;
        e.active = ev.active;
        e.observed = ev.observed;
        e.evidence = ev.evidence;
        if (ev.insufficient) {
            if (!e.evidence.empty()) e.evidence += "; ";
            e.evidence += "insufficient=true";
        }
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
        d.start_ns = rec.start_ns - origin_ns;
        d.updated_ns = rec.updated_ns - origin_ns;
        d.window_seconds = rec.window_seconds;
        d.evidence = rec.evidence;
        out.diagnostics.push_back(std::move(d));
    }
    return out;
}

void Recorder::ingest(const core::TelemetrySnapshot& snapshot,
                      const std::vector<diagnostics::DiagnosticRecord>& diagnostics,
                      const std::vector<temporal::TemporalEvent>& events) {
    std::int64_t origin, segment_start;
    std::uint64_t generation;
    {
        std::lock_guard lock(mutex_);
        if (!accepting_ || state_ != RecorderState::Recording) return;
        origin = origin_ns_;
        segment_start = segment_start_ns_;
        generation = recording_generation_;
    }
    if (mono_ns(snapshot.monotonic_ts) < origin) return;
    auto packed = compact(snapshot, diagnostics, events, origin);
    const auto at = mono_ns(snapshot.monotonic_ts);
    const bool in_segment = at >= segment_start && std::ranges::any_of(packed.samples, [&](const auto& sample) {
        return sample.rel_ns >= segment_start - origin;
    });
    const auto bytes = persist_bytes(packed);
    std::lock_guard lock(mutex_);
    if (!accepting_ || state_ != RecorderState::Recording || generation != recording_generation_) return;
    if (enqueue_locked(std::move(packed), bytes) && in_segment) last_telemetry_ns_ = at;
}

std::optional<Recorder::RecordingPoint> Recorder::recording_point(std::string_view origin, std::int64_t at) const {
    std::lock_guard lock(mutex_);
    // Only an admitted collection tick can authorize a job, never a frame or a previous derivative.
    if (!accepting_ || state_ != RecorderState::Recording || current_.origin != origin
        || at < segment_start_ns_ || at != last_telemetry_ns_ || at <= 0) return std::nullopt;
    return RecordingPoint{current_.origin, current_.id, recording_generation_, at};
}

void Recorder::ingest_derived(const RecordingPoint& point, std::vector<DerivedSample> samples) {
    if (samples.empty() || point.session.empty() || point.origin != (demonstration_ ? "demo" : "live")) return;
    PersistSnapshot snap;
    snap.samples.reserve(samples.size());
    const auto now = mono_ns(std::chrono::steady_clock::now());
    std::lock_guard lock(mutex_);
    if (!accepting_ || state_ != RecorderState::Recording || current_.origin != point.origin
        || current_.id != point.session || recording_generation_ != point.generation
        || point.at_ns < segment_start_ns_ || point.at_ns > last_telemetry_ns_) return;
    for (auto& [at, sample] : samples) {
        if (at != point.at_ns || at < origin_ns_ || at > now || !sample.metric_id.starts_with("custom.")
            || sample.status != "available" || sample.freshness != "fresh"
            || !sample.value || !std::isfinite(*sample.value)) continue;
        sample.rel_ns = at - origin_ns_;
        snap.rel_ns = std::max(snap.rel_ns, sample.rel_ns);
        snap.samples.push_back(std::move(sample));
    }
    if (snap.samples.empty()) return;
    const auto bytes = persist_bytes(snap);
    enqueue_locked(std::move(snap), bytes);
}

void Recorder::filter_redundant(PersistSnapshot& packed) {
    std::erase_if(packed.events, [&](const auto& e) {
        const auto it = last_events_.find(e.event_id);
        const auto sig = std::tie(e.end_ns, e.active, e.observed, e.evidence);
        if (it != last_events_.end() && it->second == sig) return true;
        last_events_[e.event_id] = sig;
        return false;
    });
    std::erase_if(packed.diagnostics, [&](const auto& d) {
        const auto key = d.rule_id + '\n' + d.entity;
        const auto life_it = last_diag_life_.find(key);
        const auto upd_it = last_diag_updated_.find(key);
        if (life_it == last_diag_life_.end() || life_it->second != d.life || upd_it == last_diag_updated_.end()
            || upd_it->second != d.updated_ns) {
            last_diag_life_[key] = d.life;
            last_diag_updated_[key] = d.updated_ns;
            return false;
        }
        return true;
    });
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
    if (!stopping_ && (state_ == RecorderState::Recording || state_ == RecorderState::Paused)) {
        stats_.last_error = reason;
        stopping_ = true;
        accepting_ = false;
        controls_.push_back(Control{Control::Stop, {}, reason});
        update_queue_locked();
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
            // Os contadores da sessão reiniciam, mas o escritor continua vivo.
            const auto delta = [](auto current, auto previous) {
                return current >= previous ? current - previous : current;
            };
            const auto du = delta(st.useful_bytes, last_useful_);
            const auto dw = delta(write_bytes, last_io_write_);
            st.persist_per_s = static_cast<double>(delta(st.persisted, last_persisted_)) / dt;
            st.useful_bytes_per_s = static_cast<double>(du) / dt;
            st.io_write_bytes_per_s = static_cast<double>(dw) / dt;
            st.txn_per_s = static_cast<double>(delta(st.txns, last_txns_)) / dt;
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

bool Recorder::drain_snapshots(std::vector<PersistSnapshot>& batch, std::string& error) {
    if (batch.empty()) return true;
    std::string id;
    std::int64_t origin = 0;
    PersistenceStats written;
    {
        std::lock_guard lock(mutex_);
        id = current_.id;
        origin = origin_ns_;
        written = stats_;
    }
    // Apenas o escritor avança a deduplicação, depois da admissão na fila.
    for (auto& snap : batch) filter_redundant(snap);
    if (!store_.write_snapshots(id, batch, origin, written, error)) {
        std::deque<QueuedSnapshot> discarded;
        std::lock_guard lock(mutex_);
        stats_.last_error = error;
        accepting_ = false;
        stopping_ = true;
        frozen_elapsed_ns_ = recording_elapsed_ns_unlocked();
        state_ = RecorderState::Finalizing;
        discarded.swap(samples_);
        controls_.clear();
        queue_bytes_ = 0;
        update_queue_locked();
        const auto lost = [&](const PersistSnapshot& snap) {
            stats_.frames_dropped += snap.frames.size();
            if (!snap.frame_only) {
                ++stats_.dropped;
                ++pending_dropped_;
            }
            stats_.coverage_loss = true;
        };
        for (const auto& snap : batch) lost(snap);
        for (const auto& item : discarded) lost(item.snapshot);
        return false;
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
    return true;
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
        std::vector<PersistSnapshot> snaps;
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
                return mono_ns(std::chrono::steady_clock::now()) - samples_.front().snapshot.enqueued_ns
                    >= persist_delay_ns_;
            };
            std::chrono::milliseconds wait{15000};
            if (state_ == RecorderState::Recording && !samples_.empty()) {
                const auto age = mono_ns(std::chrono::steady_clock::now()) - samples_.front().snapshot.enqueued_ns;
                wait = std::chrono::milliseconds{std::max<std::int64_t>(1, (persist_delay_ns_ - age) / 1'000'000)};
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
            snaps.reserve(take);
            for (int i = 0; i < take; ++i) {
                queue_bytes_ -= samples_.front().bytes;
                snaps.push_back(std::move(samples_.front().snapshot));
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

        const bool written = drain_snapshots(snaps, error);
        bool stopping = !written;
        std::string interrupt;
        if (!written) {
            interrupt = error;
            ctrls.clear();
        }
        std::int64_t dropped_flush;
        std::int64_t last_sample;
        std::string id;
        {
            std::lock_guard lock(mutex_);
            dropped_flush = std::exchange(pending_dropped_, 0);
            id = current_.id;
            last_sample = current_.last_sample_ns;
        }
        const bool lost_count = dropped_flush > 0 && !store_.bump_dropped(id, dropped_flush, error);
        if (lost_count) {
            std::lock_guard lock(mutex_);
            if (current_.id == id) pending_dropped_ += dropped_flush;
            if (error.empty()) error = "falha ao registrar perdas da sessão";
        }

        while (!ctrls.empty()) {
            auto c = std::move(ctrls.front());
            ctrls.pop_front();
            std::unique_lock lock(mutex_);
            if (c.kind == Control::Pause && state_ == RecorderState::Recording) {
                state_ = RecorderState::Paused;
                pause_origin_ = std::chrono::steady_clock::now();
                lock.unlock();
                (void)store_.update_state(id, RecorderState::Paused, 0, 0, {}, error);
                PersistMarker gap{"pause", "Pausa de gravação", "Lacuna; coleta ao vivo pode continuar.", last_sample};
                (void)store_.write_marker(id, gap, error);
            } else if (c.kind == Control::Resume && state_ == RecorderState::Paused) {
                pause_accum_ns_ += std::chrono::duration_cast<std::chrono::nanoseconds>(
                                       std::chrono::steady_clock::now() - pause_origin_)
                                       .count();
                state_ = RecorderState::Recording;
                ++recording_generation_;
                segment_start_ns_ = mono_ns(std::chrono::steady_clock::now());
                last_telemetry_ns_ = 0;
                ++frame_epoch_;
                frame_floor_ns_ = frames::monotonic_ns();
                const auto pause = [](const Control& next) { return next.kind == Control::Pause; };
                accepting_ = !stopping_ && std::ranges::none_of(ctrls, pause) && std::ranges::none_of(controls_, pause);
                lock.unlock();
                (void)store_.update_state(id, RecorderState::Recording, 0, 0, {}, error);
            } else if (c.kind == Control::Stop) {
                stopping = true;
                interrupt = std::move(c.reason);
                if (stats_.frames_dropped) {
                    if (interrupt.empty()) interrupt = "perda na persistência de frames";
                    else interrupt += "; perda na persistência de frames";
                }
                frozen_elapsed_ns_ = recording_elapsed_ns_unlocked();
                state_ = RecorderState::Finalizing;
            } else if (c.kind == Control::Marker) {
                lock.unlock();
                (void)store_.write_marker(id, c.marker, error);
            }
        }

        // Stop já fechou a admissão antes de retirar a fila inteira. Manter
        // Finalizing até publicar o resultado e os custos do checkpoint.
        const auto tfin = std::chrono::steady_clock::now();
        RecorderState final_state = written ? RecorderState::Completed : RecorderState::Failed;
        if (stopping) {
            if (lost_count) {
                if (!interrupt.empty()) interrupt += "; ";
                interrupt += "perdas não contabilizadas: " + std::to_string(dropped_flush);
            }
            if (written) (void)store_.update_state(id, RecorderState::Finalizing, 0, 0, interrupt, error);
            const auto ended = static_cast<std::int64_t>(std::time(nullptr));
            if (!store_.update_state(id, final_state, ended, last_sample, interrupt, error))
                final_state = RecorderState::Failed;
        }

        const bool poll_sizes = stopping || now - last_sizes_ >= std::chrono::seconds{2};
        PersistenceStats sz, ck;
        if (poll_sizes) sz = store_.sizes();
        bool checkpoint = stopping;
        if (!stopping && now - last_checkpoint_ >= std::chrono::seconds{8}) {
            std::lock_guard lock(mutex_);
            checkpoint = state_ == RecorderState::Recording && !stopping_
                && (poll_sizes ? sz.wal_bytes : stats_.wal_bytes) > kCheckpointWalBytes;
        }
        const auto wal_before = sz.wal_bytes;
        if (checkpoint) {
            (void)store_.checkpoint(stopping, ck, error);
            last_checkpoint_ = std::chrono::steady_clock::now();
            sz = store_.sizes();
        }
        if (poll_sizes || checkpoint) {
            auto costs = stats();
            sample_writer_costs(costs);
            last_sizes_ = std::chrono::steady_clock::now();
            std::lock_guard lock(mutex_);
            // A coleta pode ter enfileirado dados ou contabilizado perdas durante o I/O.
            stats_.io_write_bytes = costs.io_write_bytes;
            stats_.writer_cpu_percent = costs.writer_cpu_percent;
            stats_.writer_cpu_ms = costs.writer_cpu_ms;
            stats_.persist_per_s = costs.persist_per_s;
            stats_.useful_bytes_per_s = costs.useful_bytes_per_s;
            stats_.io_write_bytes_per_s = costs.io_write_bytes_per_s;
            stats_.txn_per_s = costs.txn_per_s;
            stats_.write_amp = costs.write_amp;
            stats_.db_bytes = sz.db_bytes;
            stats_.wal_bytes = sz.wal_bytes;
            stats_.wal_bytes_peak = std::max({stats_.wal_bytes_peak, wal_before, sz.wal_bytes});
            stats_.shm_bytes = sz.shm_bytes;
            stats_.exclusive = sz.exclusive;
            if (!sz.journal_mode.empty()) {
                stats_.journal_mode = sz.journal_mode;
                stats_.synchronous = sz.synchronous;
                stats_.wal_autocheckpoint = sz.wal_autocheckpoint;
                stats_.page_size = sz.page_size;
                stats_.journal_size_limit = sz.journal_size_limit;
                stats_.busy_timeout_ms = sz.busy_timeout_ms;
            }
            if (checkpoint) {
                stats_.checkpoint_ms = ck.checkpoint_ms;
                stats_.wal_frames = ck.wal_frames;
                stats_.wal_checkpointed = ck.wal_checkpointed;
                stats_.wal_pending = ck.wal_pending;
                stats_.checkpoint_rc = ck.checkpoint_rc;
                stats_.checkpoint_reset_rc = ck.checkpoint_reset_rc;
                stats_.checkpoints += ck.checkpoints;
                stats_.checkpoints_full += ck.checkpoints_full;
                stats_.checkpoints_partial += ck.checkpoints_partial;
                stats_.checkpoint_result = std::move(ck.checkpoint_result);
            }
            if (stopping) {
                stats_.finalize_ms = std::chrono::duration<double, std::milli>(last_sizes_ - tfin).count();
                state_ = final_state;
                current_.state = to_string(state_);
            }
            if (!error.empty()) stats_.last_error = error;
        } else if (!error.empty()) {
            std::lock_guard lock(mutex_);
            stats_.last_error = error;
        }
        if (!stopping && now - last_budget_ >= std::chrono::seconds{5}) {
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
