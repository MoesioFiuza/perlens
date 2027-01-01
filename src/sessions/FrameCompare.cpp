#include "FrameCompare.hpp"
#include "VisualBucket.hpp"

#include <locale>
#include <atomic>

#include "Json.hpp"
#include "Library.hpp"
#include "Sqlite.hpp"

#include "frames/Protocol.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <sys/stat.h>
#include <unordered_set>

namespace perflens::sessions {
namespace {

constexpr std::int64_t kMaxGapNs = 5'000'000'000;
constexpr std::size_t kMaxKeepIntervals = 2'000'000;
constexpr std::size_t kMaxVisualIntervals = 200'000;
constexpr std::size_t kMaxTelemetry = 262'144;
constexpr unsigned kPage = 1024;
constexpr const char* kHw[] = {
    "cpu.utilization", "gpu.utilization", "cpu.frequency", "gpu.clock.sclk", "gpu.clock.mclk",
    "cpu.temperature.package", "gpu.temperature", "gpu.temperature.junction", "vram.used_ratio",
    "memory.used_ratio", "memory.used_bytes", "vram.used_bytes", "memory.swap_used_bytes", "memory.swap_ratio",
    "cpu.pressure.some.avg10", "memory.pressure.some.avg10", "storage.pressure.some.avg10",
    "storage.read_bytes_per_s", "storage.write_bytes_per_s", "storage.read_iops", "storage.write_iops",
    "cpu.energy.package_watts", "gpu.power",
    nullptr};

std::string json_field(const std::string& j, std::string_view key) {
    const std::string pat = "\"" + std::string(key) + "\":\"";
    auto p = j.find(pat);
    if (p == std::string::npos) {
        return {};
    }
    p += pat.size();
    std::string out;
    for (; p < j.size(); ++p) {
        if (j[p] == '\\' && p + 1 < j.size()) {
            out.push_back(j[++p]);
        } else if (j[p] == '"') {
            break;
        } else {
            out.push_back(j[p]);
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> json_fields(const std::string& j) {
    std::vector<std::pair<std::string, std::string>> out;
    std::size_t i = 0;
    while (i < j.size()) {
        auto k0 = j.find('"', i);
        if (k0 == std::string::npos) {
            break;
        }
        auto k1 = j.find('"', k0 + 1);
        if (k1 == std::string::npos) {
            break;
        }
        auto colon = j.find(':', k1);
        if (colon == std::string::npos) {
            break;
        }
        auto v0 = j.find('"', colon);
        if (v0 == std::string::npos) {
            break;
        }
        std::string key = j.substr(k0 + 1, k1 - k0 - 1);
        std::string val;
        for (std::size_t p = v0 + 1; p < j.size(); ++p) {
            if (j[p] == '\\' && p + 1 < j.size()) {
                val.push_back(j[++p]);
            } else if (j[p] == '"') {
                i = p + 1;
                break;
            } else {
                val.push_back(j[p]);
            }
        }
        out.emplace_back(std::move(key), std::move(val));
    }
    return out;
}

std::string json_num(std::optional<double> v) {
    if (!v || !std::isfinite(*v)) {
        return "null";
    }
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.setf(std::ios::fmtflags(0), std::ios::floatfield);
    o.precision(17);
    o << *v;
    return o.str();
}

MetricPair pair_metric(std::string id, std::string unit, bool lower, std::optional<double> a,
                       std::optional<double> b, std::string note = {}) {
    MetricPair m;
    m.id = std::move(id);
    m.unit = std::move(unit);
    m.lower_better = lower;
    m.a = a;
    m.b = b;
    if (a && b) {
        m.abs_diff = *b - *a;
        if (*a != 0.0) {
            const auto relative = (*m.abs_diff / *a) * 100.0;
            if (std::isfinite(relative)) m.pct_diff = relative;
        } else {
            m.note = "Referência zero: diferença relativa indisponível.";
        }
        if (m.unit == "°C") m.pct_diff.reset();
    } else {
        m.note = note.empty() ? "indisponível" : note;
    }
    if (!note.empty() && m.note.find(note) == std::string::npos) {
        if (!m.note.empty()) {
            m.note += "; ";
        }
        m.note += note;
    }
    return m;
}

ComparabilityItem cmp_item(std::string field, std::string a, std::string b) {
    ComparabilityItem i;
    i.field = std::move(field);
    i.a = a;
    i.b = b;
    if (a.empty() || b.empty()) {
        i.status = "unknown";
    } else if (a == b) {
        i.status = "corresponding";
    } else {
        i.status = "different";
    }
    return i;
}

EnvFact fact(std::string key, std::string value, std::string source) {
    if (value.empty()) {
        source = "unknown";
    }
    return EnvFact{std::move(key), std::move(value), std::move(source)};
}

std::vector<EnvFact> env_from_json(const std::string& j, const SessionSummary& s) {
    LibraryEntry entry;
    entry.environment_json = j;
    entry.summary = s;
    std::vector<EnvFact> out;
    for (const auto& f : library_environment(entry)) {
        std::string key = f.key;
        if (key == "os") key = "distro";
        if (key == "proton") key = "proton_recorded";
        out.push_back(fact(std::move(key), f.value, "detected"));
    }
    out.push_back(fact("ram",json_field(j,"ram"),"detected"));
    // O fingerprint atual registra presença do daemon, não ativação por jogo.
    out.push_back(fact("gamemode_active",{},"unknown"));
    return out;
}

std::string env_value(const std::vector<EnvFact>& e, std::string_view key) {
    for (const auto& x : e) {
        if (x.key == key) {
            return x.value;
        }
    }
    return {};
}

bool cancelled(const FrameScanOptions& opts) {
    return opts.cancel && opts.cancel->load(std::memory_order_relaxed);
}

double percentile_sorted(const std::vector<double>& s, double p) {
    if (s.empty()) return 0;
    const auto n = s.size();
    const auto rank = std::max<std::size_t>(1, static_cast<std::size_t>(std::ceil(p / 100.0 * static_cast<double>(n))));
    return s[std::min(n, rank) - 1];
}

// Faixas contínuas usam mediana e percentis. Nas demais, conservar as quebras.
class Envelope {
public:
    Envelope(std::int64_t start, std::int64_t end)
        : start_(start), width_(std::max<std::int64_t>(1, (end - start) / 320 + 1)) {}
    void add(std::int64_t t, std::optional<double> v) {
        const auto bucket = std::max<std::int64_t>(0, t - start_) / width_;
        if (bucket != bucket_) { flush(); bucket_ = bucket; }
        peaks_.add(t, v);
        if (!v || !std::isfinite(*v)) return;
        last_t_ = t;
        values_.push_back(*v);
    }
    std::vector<ComparePoint> finish() { flush(); return std::move(points_); }
private:
    void flush() {
        if (peaks_.has_gap()) {
            peaks_.visit([&](auto t, auto v) { points_.push_back({t, v}); });
        } else if (!values_.empty() && last_t_) {
            std::sort(values_.begin(), values_.end());
            ComparePoint p;
            p.time_ns = *last_t_;
            p.value = percentile_sorted(values_, 50);
            p.lo = percentile_sorted(values_, 10);
            p.hi = percentile_sorted(values_, 90);
            p.min = values_.front();
            p.max = values_.back();
            points_.push_back(p);
        }
        values_.clear();
        last_t_.reset();
        peaks_ = {};
    }
    std::int64_t start_, width_, bucket_{-1};
    std::optional<std::int64_t> last_t_;
    VisualBucket<std::int64_t> peaks_;
    std::vector<double> values_;
    std::vector<ComparePoint> points_;
};

struct PowerSegment { std::int64_t from, to; double first, last; };
struct PowerCorrelation {
    std::vector<PowerSegment> segments;
    std::size_t index{};
    void match(std::int64_t from, std::int64_t to, PowerAccount& power) {
        // Procura por timestamp, inclusive se uma quebra de relógio recuar o cursor.
        if (index && segments[index - 1].to > from) index = 0;
        while (index < segments.size() && segments[index].to <= from) ++index;
        auto cursor = from;
        double energy = 0;
        for (auto i = index; i < segments.size() && cursor < to; ++i) {
            const auto& s = segments[i];
            if (s.from > cursor || s.to <= cursor) return;
            const auto end = std::min(to, s.to);
            const auto at = [&](auto t) { return s.first + (s.last - s.first) * double(t - s.from) / double(s.to - s.from); };
            energy += (at(cursor) + at(end)) * 0.5 * (double(end - cursor) / 1e9);
            cursor = end;
        }
        if (cursor != to) return;
        power.matched_energy_j = power.matched_energy_j.value_or(0) + energy;
        power.matched_ns += to - from;
        ++power.matched_presentations;
    }
};

void compact_visual_series(std::vector<double>& ts, std::vector<double>& vs, std::vector<double>& ns) {
    if (ts.size() != vs.size() || ts.size() < 8) return;
    if (ns.size() != ts.size()) ns.assign(ts.size(), 1.0);
    const auto t0 = ts.front();
    const auto t1 = ts.back();
    using Bucket = VisualBucket<double>;
    constexpr std::size_t buckets = kMaxVisualIntervals / (2 * Bucket::max_output);
    const bool ordered = t1 > t0 && std::isfinite(t1 - t0) && std::ranges::is_sorted(ts);
    std::vector<double> nt, nv, nn;
    nt.reserve(kMaxVisualIntervals);
    nv.reserve(kMaxVisualIntervals);
    nn.reserve(kMaxVisualIntervals);
    auto append = [&](double t, std::optional<double> v) {
        if (!v && !nv.empty() && !std::isfinite(nv.back())) return;
        nt.push_back(t);
        nv.push_back(v.value_or(std::numeric_limits<double>::quiet_NaN()));
        nn.push_back(0);
    };
    Bucket bucket;
    std::size_t previous{};
    double bucket_n{};
    auto flush = [&] {
        const auto start = nt.size();
        bucket.visit(append);
        if (bucket_n > 0 && start < nt.size()) {
            for (auto j = nt.size(); j-- > start;) {
                if (std::isfinite(nv[j])) { nn[j] = bucket_n; break; }
            }
        }
        bucket = {};
        bucket_n = 0;
    };
    for (std::size_t i = 0; i < ts.size(); ++i) {
        // Clock regressions must not reorder values on opposite sides of a break.
        const auto k = ordered ? std::min(buckets - 1, std::size_t((ts[i] - t0) / (t1 - t0) * buckets))
                               : i * buckets / ts.size();
        if (k != previous) {
            flush();
            previous = k;
        }
        if (i && ts[i] < ts[i-1]) bucket.add(ts[i], {});
        bucket.add(ts[i], vs[i]);
        if (std::isfinite(vs[i])) bucket_n += ns[i] > 0 ? ns[i] : 1.0;
    }
    flush();
    ts.swap(nt);
    vs.swap(nv);
    ns.swap(nn);
}

void compact_fps_series(std::vector<double>& ts, std::vector<double>& ns) {
    if (ts.size() != ns.size() || ts.size() < 8) return;
    const auto t0 = ts.front();
    const auto t1 = ts.back();
    if (!(t1 > t0) || !std::isfinite(t1 - t0) || !std::ranges::is_sorted(ts)) return;
    constexpr std::size_t buckets = 400;
    const auto width = (t1 - t0) / buckets;
    if (!(width > 0)) return;
    std::vector<double> sum(buckets), mid(buckets);
    std::vector<bool> used(buckets);
    for (std::size_t i = 0; i < ts.size(); ++i) {
        if (!(ns[i] > 0)) continue;
        const auto k = std::min(buckets - 1, std::size_t((ts[i] - t0) / (t1 - t0) * buckets));
        sum[k] += ns[i];
        mid[k] = t0 + (k + 0.5) * width;
        used[k] = true;
    }
    ts.clear();
    ns.clear();
    for (std::size_t k = 0; k < buckets; ++k) {
        if (!used[k]) continue;
        ts.push_back(mid[k]);
        ns.push_back(sum[k]);
    }
}

void downsample_series(FrameSideStats& side, const std::vector<std::uint64_t>& iv) {
    side.series_t_s.clear();
    side.series_ft_ms.clear();
    side.series_n.clear();
    side.fps_t_s.clear();
    side.fps_n.clear();
    double t = 0;
    for (auto ns : iv) {
        t += static_cast<double>(ns) / 1e9;
        if (!ns || ns > 1'000'000'000ull) {
            side.series_t_s.push_back(t);
            side.series_ft_ms.push_back(std::numeric_limits<double>::quiet_NaN());
            side.series_n.push_back(0);
            continue;
        }
        side.series_t_s.push_back(t);
        side.series_ft_ms.push_back(ns / 1e6);
        side.series_n.push_back(1);
        side.fps_t_s.push_back(t);
        side.fps_n.push_back(1);
    }
    if (side.series_t_s.size() > 240) {
        compact_visual_series(side.series_t_s, side.series_ft_ms, side.series_n);
        compact_fps_series(side.fps_t_s, side.fps_n);
        side.series_reduced = true;
    }
}

HistogramCompare make_hist(const frames::Statistics& a, const frames::Statistics& b,
                           const std::vector<std::uint64_t>& ia, const std::vector<std::uint64_t>& ib) {
    HistogramCompare h;
    h.edges_ms.assign(frames::histogram_ms.begin(), frames::histogram_ms.end());
    h.edges_ms.push_back(std::numeric_limits<double>::infinity());
    h.count_a.assign(a.histogram.begin(), a.histogram.end());
    h.count_b.assign(b.histogram.begin(), b.histogram.end());
    const double na = a.n ? static_cast<double>(a.n) : 1.0;
    const double nb = b.n ? static_cast<double>(b.n) : 1.0;
    for (auto c : h.count_a) {
        h.density_a.push_back(static_cast<double>(c) / na);
    }
    for (auto c : h.count_b) {
        h.density_b.push_back(static_cast<double>(c) / nb);
    }
    auto ecdf = [](std::vector<std::uint64_t> v, std::vector<double>& x, std::vector<double>& y) {
        if (v.empty()) {
            return;
        }
        std::ranges::sort(v);
        for (int p = 0; p <= 100; p += 5) {
            const auto idx = (v.size() * static_cast<std::size_t>(p) + 99) / 100;
            const auto i = std::min(v.size() - 1, idx ? idx - 1 : 0);
            x.push_back(v[i] / 1e6);
            y.push_back(p / 100.0);
        }
    };
    std::vector<double> xa, ya, xb, yb;
    ecdf(ia, xa, ya);
    ecdf(ib, xb, yb);
    const auto n = std::min(xa.size(), xb.size());
    for (std::size_t i = 0; i < n; ++i) {
        h.ecdf_x_ms.push_back(0.5 * (xa[i] + xb[i]));
        h.ecdf_a.push_back(ya[i]);
        h.ecdf_b.push_back(yb[i]);
    }
    return h;
}

std::optional<double> opt(double v, bool ok) {
    if (!ok) {
        return std::nullopt;
    }
    return v;
}

bool write_atomic(const std::string& path, const std::string& body, bool overwrite, std::string& error) {
    if (std::filesystem::exists(path) && !overwrite) {
        error = "arquivo existe; confirmação necessária";
        return false;
    }
    const auto tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "falha ao criar temporário";
            return false;
        }
        out << body;
        out.flush();
        if (!out) {
            std::filesystem::remove(tmp);
            error = "falha ao escrever temporário";
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp);
        error = ec.message();
        return false;
    }
    chmod(path.c_str(), 0600);
    return true;
}

std::string identity_of(const FrameReplayScope& s, std::uint64_t swapchain) {
    std::ostringstream o;
    o << s.pid << '/' << s.process_start << '/' << s.instance << '/' << s.device << '/' << s.queue;
    if (swapchain) {
        o << '/' << swapchain;
    }
    return o.str();
}

bool stream_match(const FrameReplayScope& s) {
    return s.pid != 0 || s.device != 0 || s.queue != 0;
}

FrameStreamInfo pick_stream(const std::vector<FrameStreamInfo>& list, const FrameReplayScope& want) {
    if (list.empty()) {
        return {};
    }
    if (!stream_match(want)) {
        return list.front();
    }
    for (const auto& s : list) {
        if (s.scope.pid == want.pid && s.scope.process_start == want.process_start
            && s.scope.instance == want.instance && s.scope.device == want.device
            && s.scope.queue == want.queue) {
            return s;
        }
    }
    return {};
}

std::shared_ptr<const FrameDistribution> make_distribution(const std::vector<std::uint64_t>& iv) {
    auto result = std::make_shared<FrameDistribution>();
    result->sorted_ns.assign(iv.begin(),iv.end());
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < result->sorted_ns.size(); ++i) {
        if (i % FrameDistribution::block == 0) result->block_prefix.push_back(sum);
        sum += result->sorted_ns[i];
    }
    if (result->sorted_ns.size() % FrameDistribution::block == 0) result->block_prefix.push_back(sum);
    result->block_prefix.push_back(sum);
    if (!iv.empty()) for (auto ms : frametime_cdf_axis()) result->cdf.push_back(double(result->within(ms * 1e6)) / iv.size());
    return result;
}

void scan_frames(sqlite3* db, const std::string& id, const FrameStreamInfo& stream, std::uint64_t swapchain,
                 std::int64_t t0, std::int64_t t1, std::int64_t axis_origin, bool aligned,
                 FrameSideStats& side, PowerCorrelation& gpu, PowerCorrelation& cpu,
                 std::string& error, const FrameScanOptions& options) {
    const auto keep = std::min(options.keep_intervals ? options.keep_intervals : kMaxKeepIntervals, kMaxKeepIntervals);
    std::vector<std::uint64_t> iv;
    std::int64_t cursor = 0;
    const auto last = stream.last_cursor > 0 ? stream.last_cursor : std::numeric_limits<std::int64_t>::max();
    const auto scope = std::optional<FrameReplayScope>{stream.scope};
    Envelope plot(t0, t1 > 0 ? t1 : std::max(t0, stream.last_ns - axis_origin));
    std::uint64_t prev{}, epoch{}, seq{}, target{}, prev_target{}, prev_dropped{};
    std::int64_t clean_calls{}, lost_calls{}, excluded_calls{};
    std::size_t scanned = 0;
    std::int64_t covered_until = 0;
    std::unordered_set<std::uint64_t> seen_targets;
    frames::EventDetector detector;
    auto visual = [&](std::int64_t t, std::optional<double> v) {
        if (side.series_t_s.size() >= kMaxVisualIntervals) {
            compact_visual_series(side.series_t_s, side.series_ft_ms, side.series_n);
            compact_fps_series(side.fps_t_s, side.fps_n);
            side.series_reduced = true;
        }
        side.series_t_s.push_back(t / 1e9);
        side.series_ft_ms.push_back(v ? *v : std::numeric_limits<double>::quiet_NaN());
        side.series_n.push_back(v ? 1.0 : 0.0);
        if (v) {
            side.fps_t_s.push_back(t / 1e9);
            side.fps_n.push_back(1.0);
        }
    };
    auto event = [&](const std::optional<frames::FrameEvent>& e) {
        if (!e) return;
        if (e->kind == frames::FrameEvent::spike) ++side.spikes;
        else if (e->kind == frames::FrameEvent::slow_sequence) ++side.sequences;
        else if (e->kind == frames::FrameEvent::sustained) ++side.sustained;
    };
    auto gap = [&](std::int64_t t) {
        event(detector.finish()); detector.discontinuity();
        if (prev) { plot.add(t, {}); visual(t, {}); ++side.gaps; }
        prev = 0;
    };
    while (cursor < last && scanned < kMaxKeepIntervals && !cancelled(options)) {
        // Filtra a janela depois da leitura: mesmo um recorte vazio não mantém
        // uma única leitura SQL aberta durante toda a varredura de frames.
        auto page = SessionStore::read_frames(db, id, cursor, last, 0,
            std::numeric_limits<std::int64_t>::max(), kPage, error, scope);
        if (!error.empty() || page.empty()) break;
        for (const auto& row : page) {
            if (scanned++ >= kMaxKeepIntervals) { side.truncated = true; break; }
            cursor = row.cursor;
            const auto& ob = row.observation;
            const auto& p = ob.call;
            const auto t = static_cast<std::int64_t>(p.enter_ns) - axis_origin;
            if (t < t0 || (t1 > 0 && t >= t1)) continue;
            const bool same_epoch = epoch == ob.recording_epoch;
            const auto seq_gap = same_epoch && seq && p.sequence > seq ? p.sequence - seq - 1 : 0;
            const auto prod_gap = same_epoch && p.dropped > prev_dropped ? p.dropped - prev_dropped : 0;
            const auto new_loss = std::max(seq_gap, prod_gap);
            if (new_loss) { side.losses += static_cast<std::int64_t>(new_loss); lost_calls += static_cast<std::int64_t>(new_loss); }
            if ((epoch && epoch != ob.recording_epoch) || new_loss || (seq && p.sequence <= seq)
                || (ob.quality & FrameObservation::source_gap)
                || (ob.quality & FrameObservation::clock_regression)) gap(t);
            seq = p.sequence; epoch = ob.recording_epoch; prev_dropped = p.dropped;
            if (ob.quality & FrameObservation::clock_regression) { ++excluded_calls; continue; }
            bool selected = !swapchain;
            bool vk_ok = false;
            bool saw_target = !swapchain;
            for (unsigned j = 0; j < p.target_count; ++j) {
                if (swapchain && p.targets[j].swapchain != swapchain) continue;
                saw_target = true;
                vk_ok = frames::present_target_valid(p, j);
                selected = true;
                if (swapchain || vk_ok) break;
            }
            if (swapchain && !saw_target) continue;
            if (!vk_ok) { gap(t); ++excluded_calls; continue; }
            const auto first_target = p.target_count ? p.targets[0].swapchain : 0;
            for (unsigned j = 0; j < p.target_count; ++j) {
                const auto id = p.targets[j].swapchain;
                if (id && seen_targets.size() < 8) seen_targets.insert(id);
                if (!target) target = id;
                else if (target != id) side.swapchains = 2;
                selected |= id == swapchain;
            }
            // Sem filtro de swapchain, uma troca de alvo é fronteira, nunca intervalo.
            if (!swapchain && prev && first_target != prev_target) gap(t);
            if (!selected) continue;
            ++clean_calls;
            if (prev) {
                const auto ns = p.enter_ns > prev ? p.enter_ns - prev : 0;
                const auto start = static_cast<std::int64_t>(prev) - axis_origin;
                if (!ns || ns > 1'000'000'000ull || start < covered_until) gap(t);
                else if (iv.size() < keep) {
                    iv.push_back(ns); side.observed_ns += ns; covered_until = t;
                    if (ns > 1e9 / 30.0) side.time_above_ms += ns / 1e6;
                    event(detector.observe(p.enter_ns, ns));
                    plot.add(t, ns / 1e6);
                    visual(t, ns / 1e6);
                    if (aligned) { gpu.match(start, t, side.gpu_power); cpu.match(start, t, side.cpu_power); }
                } else side.truncated = true;
            }
            prev = p.enter_ns;
            prev_target = first_target;
        }
        if (page.size() < kPage) break;
    }
    side.cancelled = cancelled(options);
    if (side.cancelled || !error.empty()) return;
    side.truncated |= scanned >= kMaxKeepIntervals && cursor < last;
    side.swapchains = std::max(side.swapchains, int(seen_targets.size()));
    side.stream.targets.assign(seen_targets.begin(), seen_targets.end());
    std::sort(side.stream.targets.begin(), side.stream.targets.end());
    event(detector.finish());
    if (side.fps_t_s.size() > 400) {
        compact_fps_series(side.fps_t_s, side.fps_n);
        side.series_reduced = true;
    }
    side.presentations = static_cast<std::int64_t>(iv.size());
    side.interval_ns = side.observed_ns;
    if (side.observed_ns > 0)
        side.events_per_min = (60e9 * (side.spikes + side.sequences + side.sustained)) / side.observed_ns;
    if (clean_calls + lost_calls + excluded_calls > 0 && !side.truncated && (!swapchain || side.swapchains <= 1))
        side.capture_coverage = double(clean_calls) / double(clean_calls + lost_calls + excluded_calls);
    std::vector<std::uint64_t> ordered;
    side.frametime = frames::summarize(std::move(iv), options.cancel, options.keep_distribution ? &ordered : nullptr);
    if (cancelled(options)) { side.cancelled = true; return; }
    side.plots.emplace("frametime.ms", plot.finish());
    if (options.keep_distribution) side.distribution = make_distribution(ordered);
    for (auto* p : {&side.gpu_power, &side.cpu_power}) {
        if (p->matched_energy_j && p->matched_presentations) {
            if (*p->matched_energy_j > 0) p->presents_per_j = p->matched_presentations / *p->matched_energy_j;
            p->j_per_present = *p->matched_energy_j / p->matched_presentations;
        }
    }
}

void load_hardware(sqlite3* db, const std::string& id, std::int64_t from, std::int64_t to,
                   FrameSideStats& side, PowerCorrelation& gpu, PowerCorrelation& cpu,
                   std::string& error, const FrameScanOptions& opts) {
    const auto end = to > 0 ? to : std::numeric_limits<std::int64_t>::max();
    std::vector<std::int64_t> pauses;
    {
        SqliteStmt stmt;
        if (!stmt.prepare(db, "SELECT rel_ns FROM session_markers WHERE session_id=?1 AND kind='pause' "
                          "AND rel_ns>=?2 AND rel_ns<=?3 ORDER BY rel_ns LIMIT 16385", error)) return;
        stmt.bind_text(1,id);
        stmt.bind_int64(2,from);
        stmt.bind_int64(3,end);
        int rc;
        while ((rc = stmt.step()) == SQLITE_ROW) pauses.push_back(stmt.column_int64(0));
        if (rc != SQLITE_DONE) { error = sqlite3_errmsg(db); return; }
    }
    const bool pauses_limited = pauses.size() > 16384;
    side.telemetry_limited |= pauses_limited;
    for (auto k : kHw) {
        if (!k || cancelled(opts)) break;
        const std::string_view metric(k);
        const bool power = metric == "gpu.power" || metric == "cpu.energy.package_watts";
        auto& ledger = metric == "gpu.power" ? gpu : cpu;
        PowerAccount account;
        account.source = k;
        Envelope plot(from, to > 0 ? to : std::max(from, side.summary.duration_ns));
        std::optional<double> maximum, previous;
        std::int64_t prev_time{}, cursor = from > 0 ? from - 1 : -1;
        std::size_t seen{};
        double integral = 0, sum = 0;
        std::size_t n_ok{};
        while (!cancelled(opts) && seen < kMaxTelemetry) {
            SqliteStmt st;
            if (!st.prepare(db, "SELECT rel_ns,value,status,freshness FROM metric_samples WHERE session_id=?1 "
                "AND metric_row=(SELECT id FROM session_metrics WHERE session_id=?1 AND metric_id=?2) "
                "AND rel_ns>?3 AND rel_ns<=?4 ORDER BY rel_ns LIMIT ?5", error)) return;
            st.bind_text(1,id); st.bind_text(2,k); st.bind_int64(3,cursor); st.bind_int64(4,end);
            st.bind_int64(5, std::min<std::size_t>(kPage,kMaxTelemetry - seen));
            unsigned page = 0;
            int rc;
            while ((rc = st.step()) == SQLITE_ROW) {
                ++page; ++seen;
                const auto t = st.column_int64(0);
                cursor = t;
                const auto freshness = st.column_text(3);
                const auto status = st.column_text(2);
                if (status == "available" && freshness == "reused") continue;
                const double value = st.column_double(1);
                if (st.column_null(1) || status != "available" || freshness != "fresh"
                    || !std::isfinite(value) || (power && value < 0)) {
                    previous.reset(); plot.add(t, {}); continue;
                }
                maximum = maximum ? std::max(*maximum, value) : value;
                sum += value;
                ++n_ok;
                if (previous) {
                    const auto dt = t - prev_time;
                    const auto pause = std::lower_bound(pauses.begin(), pauses.end(), prev_time);
                    const bool crosses_pause = pause != pauses.end() && *pause < t;
                    if (dt > 0 && dt <= kMaxGapNs && !crosses_pause
                        && (!pauses_limited || t <= pauses.back())) {
                        integral += (*previous + value) * 0.5 * (dt / 1e9);
                        account.valid_ns += dt;
                        if (power) ledger.segments.push_back({prev_time,t,*previous,value});
                    } else { ++account.gaps_skipped; plot.add(t, {}); }
                }
                plot.add(t, value); previous = value; prev_time = t;
            }
            if (rc != SQLITE_DONE) { error = sqlite3_errmsg(db); return; }
            if (page < kPage) break;
        }
        side.telemetry_limited |= seen >= kMaxTelemetry;
        if (!n_ok || !maximum) continue;
        auto points = plot.finish();
        if (metric == "gpu.power") for (const auto& point : points) {
            side.series_power_t_s.push_back(point.time_ns / 1e9);
            side.series_power_w.push_back(point.value.value_or(std::numeric_limits<double>::quiet_NaN()));
        }
        side.plots.emplace(k, std::move(points));
        temporal::SeriesStats stats{};
        stats.n = n_ok;
        stats.max = *maximum;
        stats.mean = sum / static_cast<double>(n_ok);
        stats.sufficient = true;
        if (account.valid_ns > 0) {
            stats.time_weighted = true;
            stats.time_weighted_mean = integral / (account.valid_ns / 1e9);
        }
        side.hardware.emplace(k, stats);
        if (power) {
            account.max_w = maximum;
            if (account.valid_ns) {
                account.energy_j = integral;
                account.mean_w = stats.time_weighted ? stats.time_weighted_mean : stats.mean;
            } else account.limitation = "Cobertura insuficiente para integrar potência.";
            (metric == "gpu.power" ? side.gpu_power : side.cpu_power) = std::move(account);
        }
    }
}

} // namespace

std::size_t FrameDistribution::within(double budget_ns) const {
    return std::upper_bound(sorted_ns.begin(), sorted_ns.end(), budget_ns) - sorted_ns.begin();
}

std::uint64_t FrameDistribution::sum_above(double budget_ns) const {
    if (block_prefix.empty()) return 0;
    const auto n = within(budget_ns);
    auto prefix = block_prefix[n / block];
    for (auto i = n / block * block; i < n; ++i) prefix += sorted_ns[i];
    return block_prefix.back() - prefix;
}

std::vector<double> frametime_cdf_axis() {
    std::vector<double> x;
    for (int i = 0; i <= 160; ++i) x.push_back(i * 0.5);
    for (int i = 85; i <= 200; i += 5) x.push_back(i);
    for (int i = 225; i <= 1000; i += 25) x.push_back(i);
    return x;
}

DeclaredGraphics declared_from_json(const std::string& json) {
    DeclaredGraphics g;
    auto get = [&](const char* k, const char* fb = nullptr) {
        auto v = json_field(json, k);
        if (v.empty() && fb) {
            v = json_field(json, fb);
        }
        return v;
    };
    g.game = get("declared.game", "workload.application");
    g.api = get("declared.api");
    g.proton = get("declared.proton", "workload.proton");
    g.output_res = get("declared.output_res", "workload.resolution");
    g.internal_res = get("declared.internal_res");
    g.preset = get("declared.preset", "workload.graphics");
    g.upscaler = get("declared.upscaler");
    g.quality = get("declared.quality");
    g.fg = get("declared.fg");
    g.fg_mul = get("declared.fg_mul");
    g.optiscaler = get("declared.optiscaler");
    g.optiscaler_ver = get("declared.optiscaler_ver");
    g.vsync = get("declared.vsync");
    g.fps_limit = get("declared.fps_limit");
    g.rt = get("declared.rt");
    g.scenario = get("declared.scenario", "workload.type");
    g.notes = get("declared.notes", "workload.notes");
    return g;
}

void fill_side_from_intervals(FrameSideStats& side, const std::vector<std::uint64_t>& intervals_ns,
                              std::int64_t losses) {
    side.losses = losses;
    std::vector<std::uint64_t> valid;
    valid.reserve(intervals_ns.size());
    frames::EventDetector det;
    side.spikes = side.sequences = side.sustained = 0;
    side.gaps = 0;
    side.observed_ns = 0;
    side.time_above_ms = 0;
    for (auto ns : intervals_ns) {
        if (!ns || ns > 1'000'000'000ull) {
            ++side.gaps;
            det.discontinuity();
            continue;
        }
        valid.push_back(ns);
        side.observed_ns += static_cast<std::int64_t>(ns);
        if (ns / 1e6 > 33.333) {
            side.time_above_ms += ns / 1e6;
        }
        if (auto ev = det.observe(static_cast<std::uint64_t>(side.observed_ns), ns)) {
            if (ev->kind == frames::FrameEvent::spike) {
                ++side.spikes;
            } else if (ev->kind == frames::FrameEvent::slow_sequence) {
                ++side.sequences;
            } else if (ev->kind == frames::FrameEvent::sustained) {
                ++side.sustained;
            }
        }
    }
    if (auto ev = det.finish()) {
        if (ev->kind == frames::FrameEvent::spike) {
            ++side.spikes;
        } else if (ev->kind == frames::FrameEvent::slow_sequence) {
            ++side.sequences;
        } else if (ev->kind == frames::FrameEvent::sustained) {
            ++side.sustained;
        }
    }
    std::vector<std::uint64_t> ordered;
    side.frametime = frames::summarize(valid, nullptr, &ordered);
    side.presentations = static_cast<std::int64_t>(valid.size());
    side.interval_ns = side.observed_ns;
    if (side.observed_ns > 0) {
        const auto evn = side.spikes + side.sequences + side.sustained;
        side.events_per_min = (60.0 * 1e9 * static_cast<double>(evn)) / static_cast<double>(side.observed_ns);
    }
    side.distribution = make_distribution(ordered);
    downsample_series(side, intervals_ns);
}

std::vector<MetricPair> compare_frame_metrics(const FrameSideStats& a, const FrameSideStats& b, double fps_target) {
    std::vector<MetricPair> metrics;
    auto percent = [](std::optional<double> x) -> std::optional<double> { return x ? std::optional(*x * 100) : std::nullopt; };
    auto push = [&](MetricPair m) { metrics.push_back(std::move(m)); };
    push(pair_metric("fps.mean", "FPS", false, a.frametime.n ? std::optional(a.frametime.fps) : std::nullopt,
                     b.frametime.n ? std::optional(b.frametime.fps) : std::nullopt));
    push(pair_metric("fps.1pct_low", "FPS", false, a.frametime.low1, b.frametime.low1));
    push(pair_metric("fps.0.1pct_low", "FPS", false, a.frametime.low01, b.frametime.low01));
    push(pair_metric("frametime.mean", "ms", true, a.frametime.n ? std::optional(a.frametime.mean) : std::nullopt,
                     b.frametime.n ? std::optional(b.frametime.mean) : std::nullopt));
    push(pair_metric("frametime.median", "ms", true, a.frametime.n ? std::optional(a.frametime.median) : std::nullopt,
                     b.frametime.n ? std::optional(b.frametime.median) : std::nullopt));
    push(pair_metric("frametime.p95", "ms", true, a.frametime.p95, b.frametime.p95));
    push(pair_metric("frametime.p99", "ms", true, a.frametime.p99, b.frametime.p99));
    push(pair_metric("frametime.p99.9", "ms", true, a.frametime.p999, b.frametime.p999));
    push(pair_metric("frametime.stddev", "ms", true,
                     a.frametime.n ? std::optional(a.frametime.deviation) : std::nullopt,
                     b.frametime.n ? std::optional(b.frametime.deviation) : std::nullopt));
    push(pair_metric("frametime.mad", "ms", true, a.frametime.n ? std::optional(a.frametime.mad) : std::nullopt,
                     b.frametime.n ? std::optional(b.frametime.mad) : std::nullopt));
    push(pair_metric("events.per_min", "1/min", true, a.observed_ns ? std::optional(a.events_per_min) : std::nullopt,
                     b.observed_ns ? std::optional(b.events_per_min) : std::nullopt));
    push(pair_metric("presentations", "", false, a.stream.presentations || a.frametime.n ? std::optional<double>(a.presentations) : std::nullopt,
                     b.stream.presentations || b.frametime.n ? std::optional<double>(b.presentations) : std::nullopt));
    push(pair_metric("losses", "", true, a.stream.presentations || a.frametime.n ? std::optional<double>(a.losses) : std::nullopt,
                     b.stream.presentations || b.frametime.n ? std::optional<double>(b.losses) : std::nullopt));
    push(pair_metric("coverage", "%", false, percent(a.temporal_coverage), percent(b.temporal_coverage)));
    auto hw = [&](const char* id, const char* unit, bool lower, bool abs_temp) {
        std::optional<double> va, vb;
        auto ia = a.hardware.find(id);
        auto ib = b.hardware.find(id);
        if (ia != a.hardware.end() && ia->second.sufficient) {
            va = ia->second.time_weighted ? ia->second.time_weighted_mean : ia->second.mean;
        }
        if (ib != b.hardware.end() && ib->second.sufficient) {
            vb = ib->second.time_weighted ? ib->second.time_weighted_mean : ib->second.mean;
        }
        auto m = pair_metric(id, unit, lower, va, vb);
        if (abs_temp) {
            m.note = m.note.empty() ? "diferença em °C" : m.note + "; diferença em °C";
        }
        push(std::move(m));
    };
    hw("cpu.utilization", "%", false, false);
    hw("gpu.utilization", "%", false, false);
    hw("cpu.frequency", "MHz", false, false);
    hw("gpu.clock.sclk", "MHz", false, false);
    hw("gpu.clock.mclk", "MHz", false, false);
    hw("gpu.temperature", "°C", true, true);
    hw("gpu.temperature.junction", "°C", true, true);
    hw("cpu.temperature.package", "°C", true, true);
    hw("vram.used_ratio", "%", false, false);
    hw("vram.used_bytes", "B", false, false);
    hw("memory.used_ratio", "%", false, false);
    hw("memory.used_bytes", "B", false, false);
    hw("memory.swap_ratio", "%", false, false);
    hw("memory.swap_used_bytes", "B", false, false);
    hw("cpu.pressure.some.avg10", "%", true, false);
    hw("memory.pressure.some.avg10", "%", true, false);
    hw("storage.read_bytes_per_s", "B/s", false, false);
    hw("storage.write_bytes_per_s", "B/s", false, false);
    hw("storage.read_iops", "/s", false, false);
    hw("storage.write_iops", "/s", false, false);
    hw("storage.pressure.some.avg10", "%", true, false);
    push(pair_metric("gpu.power.mean", "W", false, a.gpu_power.mean_w, b.gpu_power.mean_w,
                     "potência da GPU, não consumo total"));
    push(pair_metric("gpu.power.max", "W", false, a.gpu_power.max_w, b.gpu_power.max_w));
    push(pair_metric("gpu.energy", "J", false, a.gpu_power.energy_j, b.gpu_power.energy_j));
    push(pair_metric("gpu.presents_per_j", "1/J", false, a.gpu_power.presents_per_j, b.gpu_power.presents_per_j));
    push(pair_metric("gpu.j_per_present", "J/apres.", true, a.gpu_power.j_per_present, b.gpu_power.j_per_present));
    push(pair_metric("cpu.power.mean", "W", false, a.cpu_power.mean_w, b.cpu_power.mean_w,
                     "pacote CPU; não somar com GPU"));
    push(pair_metric("cpu.power.max", "W", false, a.cpu_power.max_w, b.cpu_power.max_w));
    push(pair_metric("cpu.energy", "J", false, a.cpu_power.energy_j, b.cpu_power.energy_j));

    push(pair_metric("coverage.capture", "%", false, percent(a.capture_coverage), percent(b.capture_coverage)));
    push(pair_metric("coverage.energy", "%", false, percent(a.energy_coverage), percent(b.energy_coverage)));
    push(pair_metric("gaps", "", true, a.stream.presentations ? std::optional<double>(a.gaps) : std::nullopt,
                     b.stream.presentations ? std::optional<double>(b.gaps) : std::nullopt));
    for (const auto* key : {"gpu.temperature", "gpu.temperature.junction", "cpu.temperature.package"}) {
        auto max = [&](const FrameSideStats& x) -> std::optional<double> {
            auto it = x.hardware.find(key);
            return it == x.hardware.end() ? std::nullopt : std::optional(it->second.max);
        };
        push(pair_metric(std::string(key)+".max", "°C", true,max(a),max(b)));
    }
    auto above = [](const FrameSideStats& x, double budget_ns) -> std::optional<double> {
        if (!x.distribution || x.distribution->sorted_ns.empty() || !std::isfinite(budget_ns) || budget_ns <= 0) return {};
        return x.distribution->sum_above(budget_ns) / 1e9;
    };
    auto within = [fps_target](const FrameSideStats& x) -> std::optional<double> {
        if (!x.distribution || x.distribution->sorted_ns.empty() || !std::isfinite(fps_target) || fps_target <= 0) return {};
        return 100.0 * x.distribution->within(1e9/fps_target) / x.distribution->sorted_ns.size();
    };
    auto time_within = [fps_target](const FrameSideStats& x) -> std::optional<double> {
        if (!x.distribution || x.distribution->block_prefix.empty() || !std::isfinite(fps_target) || fps_target <= 0)
            return {};
        const auto total = x.distribution->block_prefix.back();
        if (!total) return {};
        const auto over = x.distribution->sum_above(1e9 / fps_target);
        return 100.0 * double(total - over) / double(total);
    };
    auto share = [](const FrameSideStats& x, double budget_ns) -> std::optional<double> {
        if (!x.distribution || x.observed_ns <= 0 || !std::isfinite(budget_ns) || budget_ns <= 0) return {};
        return 100.0 * double(x.distribution->sum_above(budget_ns)) / double(x.observed_ns);
    };
    for (auto [id,budget] : {std::pair{"time.above_16ms",16'670'000.0}, {"time.above_25ms",25'000'000.0},
                             {"time.above_33ms",33'330'000.0}, {"target.above",1e9/fps_target}}) {
        push(pair_metric(id,"s",true,above(a,budget),above(b,budget)));
        push(pair_metric(std::string(id) + ".ratio", "%", true, share(a,budget), share(b,budget)));
    }
    push(pair_metric("target.within", "%", false, within(a), within(b)));
    push(pair_metric("target.time_within", "%", false, time_within(a), time_within(b)));
    return metrics;
}

std::vector<EnvFact> comparison_facts(const FrameSideStats& side) {
    auto fields = side.environment;
    const auto& d = side.declared;
    for (const auto& [key, value] : std::initializer_list<std::pair<const char*, const std::string*>>{
        {"game",&d.game},{"api",&d.api},{"proton",&d.proton},{"resolution",&d.output_res},
        {"internal_resolution",&d.internal_res},{"preset",&d.preset},{"upscaler",&d.upscaler},{"quality",&d.quality},
        {"fg",&d.fg},{"fg_mul",&d.fg_mul},{"optiscaler",&d.optiscaler},{"optiscaler_ver",&d.optiscaler_ver},
        {"rt",&d.rt},{"vsync",&d.vsync},{"fps_limit",&d.fps_limit},{"scenario",&d.scenario}})
        fields.push_back(fact(key,*value,"declared"));
    return fields;
}

FrameCompareResult compare_frame_sides(FrameSideStats a, FrameSideStats b) {
    FrameCompareResult r;
    r.histogram = make_hist(a.frametime, b.frametime, {}, {});
    r.histogram.ecdf_x_ms = frametime_cdf_axis();
    if (a.distribution) r.histogram.ecdf_a = a.distribution->cdf;
    if (b.distribution) r.histogram.ecdf_b = b.distribution->cdf;
    r.metrics = compare_frame_metrics(a,b);
    r.comparability.push_back(cmp_item("application", a.summary.name, b.summary.name));
    r.comparability.push_back(cmp_item("stream", a.stream.identity, b.stream.identity));
    r.comparability.push_back(cmp_item("resolution", a.declared.output_res, b.declared.output_res));
    r.comparability.push_back(cmp_item("graphics", a.declared.preset, b.declared.preset));
    r.comparability.push_back(cmp_item("fg", a.declared.fg, b.declared.fg));
    r.comparability.push_back(cmp_item("fg_mul", a.declared.fg_mul, b.declared.fg_mul));
    r.comparability.push_back(cmp_item("driver", env_value(a.environment, "driver"), env_value(b.environment, "driver")));
    r.comparability.push_back(cmp_item("proton", a.declared.proton, b.declared.proton));
    r.comparability.push_back(cmp_item("cpu", env_value(a.environment, "cpu"), env_value(b.environment, "cpu")));
    r.comparability.push_back(cmp_item("gpu", env_value(a.environment, "gpu"), env_value(b.environment, "gpu")));
    r.comparability.push_back(cmp_item("duration", std::to_string(a.summary.duration_ns),
                                      std::to_string(b.summary.duration_ns)));
    r.comparability.push_back(
        cmp_item("coverage", std::to_string(a.summary.coverage_ratio), std::to_string(b.summary.coverage_ratio)));
    r.comparability.push_back(cmp_item("losses", std::to_string(a.losses), std::to_string(b.losses)));
    r.comparability.push_back(cmp_item("profile", env_value(a.environment, "profile"), env_value(b.environment, "profile")));
    r.comparability.push_back(cmp_item("scenario", a.declared.scenario, b.declared.scenario));
    r.comparability.push_back(cmp_item("protocol", a.protocol_version, b.protocol_version));
    r.comparability.push_back(cmp_item("upscaler", a.declared.upscaler, b.declared.upscaler));
    r.comparability.push_back(cmp_item("optiscaler", a.declared.optiscaler, b.declared.optiscaler));

    auto fg_on = [](std::string v) {
        for (auto& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return !v.empty() && v != "off" && v != "0" && v != "no" && v != "false" && v != "desligado";
    };
    const bool fg = fg_on(a.declared.fg) || fg_on(b.declared.fg);
    if (fg || a.declared.fg != b.declared.fg || a.declared.fg_mul != b.declared.fg_mul) {
        r.mixed_semantics = true;
        r.limitations.emplace_back(
            "Semântica de captura: cada observação é um Present. Com FG, a origem das apresentações é indeterminada.");
        r.limitations.emplace_back("FPS original não é FPS observado dividido pelo multiplicador de FG.");
    }
    if (a.summary.coverage_ratio < 0.8 || b.summary.coverage_ratio < 0.8 || a.presentations < 40
        || b.presentations < 40) {
        r.findings.emplace_back("Cobertura insuficiente");
        r.limitations.emplace_back("Cobertura ou N baixo: não tratar caudas como estáveis.");
    }
    auto find_m = [&](std::string_view id) -> const MetricPair* {
        for (const auto& m : r.metrics) {
            if (m.id == id) {
                return &m;
            }
        }
        return nullptr;
    };
    const auto* fps = find_m("fps.mean");
    const auto* p99 = find_m("frametime.p99");
    const auto* ev = find_m("events.per_min");
    const auto* en = find_m("gpu.energy");
    bool fps_up = fps && fps->abs_diff && *fps->abs_diff > 0.05;
    bool fps_dn = fps && fps->abs_diff && *fps->abs_diff < -0.05;
    bool p99_dn = p99 && p99->a && p99->b && *p99->b + 0.05 < *p99->a;
    bool p99_up = p99 && p99->a && p99->b && *p99->b > *p99->a + 0.05;
    if (fps_up) {
        r.findings.emplace_back("FPS observado aumentou");
    }
    if (fps_dn) {
        r.findings.emplace_back("FPS observado diminuiu");
    }
    if (p99_dn) {
        r.findings.emplace_back("P99 de frametime diminuiu");
    }
    if (p99_up) {
        r.findings.emplace_back("P99 de frametime aumentou");
    }
    if (ev && ev->abs_diff && *ev->abs_diff < -0.05) {
        r.findings.emplace_back("Eventos por minuto diminuíram");
    }
    if (ev && ev->abs_diff && *ev->abs_diff > 0.05) {
        r.findings.emplace_back("Eventos por minuto aumentaram");
    }
    if (en && en->abs_diff && *en->abs_diff > 1.0) {
        r.findings.emplace_back("Consumo energético da GPU aumentou");
    }
    if (en && en->abs_diff && *en->abs_diff < -1.0) {
        r.findings.emplace_back("Consumo energético da GPU diminuiu");
    }
    if (a.declared.preset != b.declared.preset || a.declared.upscaler != b.declared.upscaler
        || a.declared.output_res != b.declared.output_res) {
        r.findings.emplace_back("Configurações gráficas diferentes");
    }
    if (fps_up && p99_up) {
        r.findings.emplace_back("Resultado inconclusivo");
        r.limitations.emplace_back("Trade-off: FPS e P99 movem-se em sentidos opostos à estabilidade.");
    }
    if (!a.gpu_power.mean_w && !b.gpu_power.mean_w) {
        r.limitations.emplace_back("Sem telemetria energética de GPU.");
    }
    r.limitations.emplace_back(
        "Diferença de configuração não prova causalidade. Uma execução A/B não estabelece significância estatística.");
    r.limitations.emplace_back(std::string("Método ") + kFrameCompareMethod
                               + "; FPS médio = 1000/média de frametime; percentis Hyndman-Fan Type 1 / ranks de ExactAnalytics.");
    if (fg) {
        r.limitations.emplace_back("Eficiência por apresentação com FG ≠ eficiência por frame originalmente renderizado.");
    }
    r.a = std::move(a);
    r.b = std::move(b);
    if (r.a.presentations == 0 && r.b.presentations == 0) {
        r.error = r.error.empty() ? "sem apresentações no intervalo" : r.error;
        r.ok = false;
    } else {
        r.ok = true;
        r.error.clear();
    }
    (void)opt;
    return r;
}

std::vector<FrameStreamInfo> list_frame_streams(sqlite3* db, const std::string& session_id) {
    std::vector<FrameStreamInfo> out;
    if (!db) {
        return out;
    }
    std::string error;
    SqliteStmt st;
    if (!st.prepare(db,
                    "SELECT q.pid,q.process_start,q.instance,q.device,q.queue,COUNT(*),MIN(f.entry),MAX(f.entry) "
                    "FROM frame_queues q JOIN frame_calls f ON f.stream_id=q.id AND f.session_id=q.session_id "
                    "WHERE q.session_id=? GROUP BY q.id ORDER BY COUNT(*) DESC",
                    error)) {
        return out;
    }
    st.bind_text(1, session_id);
    while (st.step() == SQLITE_ROW) {
        FrameStreamInfo s;
        s.scope.pid = static_cast<std::uint32_t>(st.column_int64(0));
        s.scope.process_start = static_cast<std::uint64_t>(st.column_int64(1));
        s.scope.instance = static_cast<std::uint64_t>(st.column_int64(2));
        s.scope.device = static_cast<std::uint64_t>(st.column_int64(3));
        s.scope.queue = static_cast<std::uint64_t>(st.column_int64(4));
        s.presentations = st.column_int64(5);
        s.first_ns = st.column_int64(6);
        s.last_ns = st.column_int64(7);
        s.identity = identity_of(s.scope, 0);
        out.push_back(s);
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> flat_json_fields(const std::string& json) {
    return json_fields(json);
}

std::vector<FrameStreamInfo> comparison_streams(sqlite3* db, const std::string& id, std::string& error) {
    std::vector<FrameStreamInfo> streams;
    std::int64_t cursor = 0;
    constexpr int page_size = 64;
    for (;;) {
        SqliteStmt stmt;
        if (!stmt.prepare(db,
            "SELECT q.id,q.pid,q.process_start,q.instance,q.device,q.queue,"
            "(SELECT f.entry FROM frame_calls f WHERE f.stream_id=q.id ORDER BY f.id LIMIT 1),"
            "(SELECT f.entry FROM frame_calls f WHERE f.stream_id=q.id ORDER BY f.id DESC LIMIT 1),"
            "(SELECT f.id FROM frame_calls f WHERE f.stream_id=q.id ORDER BY f.id DESC LIMIT 1),"
            "(SELECT p.comm FROM session_producers p WHERE p.session_id=q.session_id AND p.pid=q.pid "
            " AND p.process_start=q.process_start),"
            "(SELECT p.declared_app FROM session_producers p WHERE p.session_id=q.session_id AND p.pid=q.pid "
            " AND p.process_start=q.process_start) "
            "FROM frame_queues q WHERE q.session_id=?1 AND q.id>?2 ORDER BY q.id LIMIT 64", error)) return {};
        stmt.bind_text(1,id);
        stmt.bind_int64(2,cursor);
        int rc, page = 0;
        while ((rc = stmt.step()) == SQLITE_ROW) {
            ++page;
            cursor = stmt.column_int64(0);
            if (stmt.column_null(8)) continue;
            FrameStreamInfo s;
            s.scope = {std::uint32_t(stmt.column_int64(1)),std::uint64_t(stmt.column_int64(2)),
                       std::uint64_t(stmt.column_int64(3)),std::uint64_t(stmt.column_int64(4)),
                       std::uint64_t(stmt.column_int64(5))};
            s.first_ns = stmt.column_int64(6);
            s.last_ns = stmt.column_int64(7);
            s.last_cursor = stmt.column_int64(8);
            if (!stmt.column_null(9)) s.comm = stmt.column_text(9);
            if (!stmt.column_null(10)) s.declared_app = stmt.column_text(10);
            s.presentations = 1; // presença; a contagem real vem da leitura paginada
            s.identity = identity_of(s.scope, 0);
            streams.push_back(std::move(s));
        }
        if (rc != SQLITE_DONE) { error = sqlite3_errmsg(db); return {}; }
        if (page < page_size) return streams;
    }
}

DeclaredGraphics declared_for(const SessionStore& store, const std::string& session_id,
                              const std::string& environment_json) {
    // Precedência: metadados editáveis, depois o declarado legado no JSON de ambiente.
    auto g = declared_from_json(environment_json);
    const auto meta = store.session_metadata(session_id);
    auto take = [&](const char* key, std::string& field) {
        for (const auto& [k, v] : meta) {
            if (k == key && !v.empty()) {
                field = v;
            }
        }
    };
    take("declared.game", g.game);
    take("declared.api", g.api);
    take("declared.proton", g.proton);
    take("declared.output_res", g.output_res);
    take("declared.internal_res", g.internal_res);
    take("declared.preset", g.preset);
    take("declared.upscaler", g.upscaler);
    take("declared.quality", g.quality);
    take("declared.fg", g.fg);
    take("declared.fg_mul", g.fg_mul);
    take("declared.optiscaler", g.optiscaler);
    take("declared.optiscaler_ver", g.optiscaler_ver);
    take("declared.vsync", g.vsync);
    take("declared.fps_limit", g.fps_limit);
    take("declared.rt", g.rt);
    take("declared.scenario", g.scenario);
    take("declared.notes", g.notes);
    return g;
}

FrameSideStats load_frame_side(const SessionStore& store, sqlite3* db, const SessionSummary& meta,
                               const FrameReplayScope& want, std::uint64_t swapchain, std::int64_t t0,
                               std::int64_t t1, std::string& error, const FrameScanOptions& options) {
    FrameSideStats side;
    side.summary = meta;
    if (cancelled(options)) { side.cancelled = true; return side; }
    const auto json = store.fingerprint_json(meta.id);
    if (cancelled(options)) { side.cancelled = true; return side; }
    side.declared = declared_for(store, meta.id, json);
    if (cancelled(options)) { side.cancelled = true; return side; }
    side.environment = env_from_json(json, meta);
    side.protocol_version = json_field(json, "capture.protocol");
    if (side.protocol_version.empty()) {
        side.protocol_version = "1";
    }
    if (!options.telemetry_only) {
        if (options.streams) side.stream = pick_stream(*options.streams, want);
        else side.stream = pick_stream(comparison_streams(db, meta.id, error), want);
        if (!error.empty()) return side;
        if (!side.stream.presentations && (stream_match(want) || options.explicit_stream)) {
            side.stream_required = true;
            return side;
        }
        if (swapchain && side.stream.presentations) {
            side.stream.swapchain = swapchain;
            side.stream.identity = identity_of(side.stream.scope, swapchain);
        }
    }
    std::int64_t origin{};
    {
        SqliteStmt stmt;
        if (!stmt.prepare(db, "SELECT monotonic_origin_ns FROM frame_origins WHERE session_id=?", error)) return side;
        stmt.bind_text(1, meta.id);
        const auto rc = stmt.step();
        if (rc == SQLITE_ROW) origin = std::max<std::int64_t>(0,stmt.column_int64(0));
        else if (rc != SQLITE_DONE) { error = sqlite3_errmsg(db); return side; }
    }
    side.relative_to_stream = !origin && side.stream.presentations;
    const auto axis_origin = origin ? origin : side.stream.first_ns;
    side.range_begin_ns = std::max<std::int64_t>(0, t0);
    const auto last_frame = side.stream.last_ns > 0 ? side.stream.last_ns - axis_origin : -1;
    const auto duration = side.relative_to_stream ? last_frame + 1
        : std::max({meta.duration_ns, meta.last_sample_ns, last_frame + 1});
    side.range_end_ns = t1 > 0 ? t1 : std::max(side.range_begin_ns, duration);
    const auto span = side.range_end_ns - side.range_begin_ns;
    PowerCorrelation gpu, cpu;
    const bool live = meta.state == "recording" || meta.state == "paused" || meta.state == "finalizing";
    const auto telemetry_begin = side.relative_to_stream ? 0 : side.range_begin_ns;
    auto telemetry_end = side.relative_to_stream ? std::max(meta.duration_ns,meta.last_sample_ns) : side.range_end_ns;
    if (live) telemetry_end = std::min(telemetry_end,meta.last_sample_ns);
    // Um recorte no relógio de uma fila sem origem não pode ser aplicado à telemetria.
    if ((!side.relative_to_stream || (!t0 && !t1)) && (!live || telemetry_end > telemetry_begin))
        load_hardware(db, meta.id, telemetry_begin, telemetry_end, side, gpu, cpu, error, options);
    if (side.stream.presentations && error.empty() && !cancelled(options))
        scan_frames(db, meta.id, side.stream, swapchain, side.range_begin_ns, side.range_end_ns,
                    axis_origin, origin > 0, side, gpu, cpu, error, options);
    side.cancelled = cancelled(options);
    if (span > 0 && side.frametime.n)
        side.temporal_coverage = double(side.observed_ns) / span;
    if (span > 0 && side.gpu_power.valid_ns > 0)
        side.energy_coverage = double(side.gpu_power.valid_ns) / span;
    return side;
}

FrameCompareResult compare_frame_sessions(const SessionStore& store, const FrameCompareRequest& req,
                                           const std::atomic<bool>* cancel) {
    const auto t0 = std::chrono::steady_clock::now();
    FrameCompareResult r;
    FrameScanOptions options;
    options.cancel = cancel;
    if (cancelled(options)) return r;
    const auto sa = store.get(req.session_a);
    if (cancelled(options)) return r;
    const auto sb = store.get(req.session_b);
    if (cancelled(options)) return r;
    if (!sa || !sb) {
        r.error = "Uma das sessões não existe.";
        return r;
    }
    if (sa->origin != sb->origin) {
        r.error = "Comparação directa Live versus Demo não é permitida.";
        return r;
    }
    std::string error;
    SqliteDb db;
    if (!db.open(store.db_path(), SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, error)) {
        r.error = error;
        return r;
    }
    if (cancel) {
        sqlite3_progress_handler(db.get(), 1024, [](void* context) -> int {
            return cancelled(*static_cast<const FrameScanOptions*>(context));
        }, &options);
    }
    auto load = [&](const SessionSummary& meta, const FrameReplayScope& want, std::uint64_t sw, std::int64_t i0,
                    std::int64_t i1) {
        return load_frame_side(store, db.get(), meta, want, sw, i0, i1, error, options);
    };
    auto a = load(*sa, req.stream_a, req.swapchain_a, req.a0, req.a1);
    if (cancelled(options)) return r;
    FrameSideStats b;
    if (error.empty()) b = load(*sb, req.stream_b, req.swapchain_b, req.b0, req.b1);
    if (cancelled(options)) return r;
    if (!error.empty()) {
        r.error = error;
        r.cost_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return r;
    }
    r = compare_frame_sides(std::move(a), std::move(b));
    r.cost_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return r;
}

FrameCompareResult demo_frame_compare(std::string_view scene) {
    auto make_iv = [](std::size_t n, std::uint64_t base, std::size_t spike_every, std::uint64_t spike) {
        std::vector<std::uint64_t> v(n, base);
        if (spike_every) {
            for (std::size_t i = spike_every; i < n; i += spike_every) {
                v[i] = spike;
            }
        }
        return v;
    };
    auto power = [](FrameSideStats& s, double w, std::int64_t n) {
        SeriesWindow win;
        win.metric_id = "gpu.power";
        for (std::int64_t i = 0; i < n; ++i) {
            SeriesPoint p;
            p.rel_ns = i * 250'000'000;
            p.value = w;
            win.points.push_back(p);
        }
        s.gpu_power.source = "gpu.power";
        s.gpu_power.mean_w = s.gpu_power.max_w = w;
        s.gpu_power.valid_ns = (n - 1) * 250'000'000;
        s.gpu_power.energy_j = w * s.gpu_power.valid_ns / 1e9;
        for (const auto& p : win.points) {
            s.series_power_t_s.push_back(static_cast<double>(p.rel_ns) / 1e9);
            s.series_power_w.push_back(*p.value);
        }
    };
    FrameSideStats a;
    FrameSideStats b;
    a.summary.id = "demo-a";
    b.summary.id = "demo-b";
    a.summary.origin = b.summary.origin = "demo";
    a.summary.state = b.summary.state = "completed";
    a.summary.coverage_ratio = b.summary.coverage_ratio = 1.0;
    a.summary.name = "referência";
    b.summary.name = std::string(scene);
    a.stream.identity = "1/1/1/1/1";
    b.stream.identity = "1/1/1/1/1";
    a.protocol_version = b.protocol_version = "1";
    std::int64_t losses_a = 0;
    std::int64_t losses_b = 0;
    std::vector<std::uint64_t> ia;
    std::vector<std::uint64_t> ib;
    if (scene == "fps_gain") {
        ia = make_iv(300, 16'670'000, 0, 0);
        ib = make_iv(300, 11'110'000, 0, 0);
        power(a, 180, 40);
        power(b, 180, 40);
    } else if (scene == "fps_p99_worse") {
        ia = make_iv(400, 16'670'000, 0, 0);
        ib = make_iv(400, 12'000'000, 20, 48'000'000);
        power(a, 150, 40);
        power(b, 160, 40);
    } else if (scene == "energy_down") {
        ia = make_iv(240, 16'670'000, 0, 0);
        ib = make_iv(240, 16'670'000, 0, 0);
        power(a, 220, 48);
        power(b, 140, 48);
    } else if (scene == "fg_declared") {
        ia = make_iv(240, 16'670'000, 0, 0);
        ib = make_iv(240, 8'333'000, 0, 0);
        b.declared.fg = "on";
        b.declared.fg_mul = "2";
        a.declared.fg = "off";
        power(a, 180, 30);
        power(b, 200, 30);
    } else if (scene == "thin_coverage") {
        ia = make_iv(8, 16'670'000, 0, 0);
        ib = make_iv(9, 14'000'000, 0, 0);
        a.summary.coverage_ratio = 0.4;
        b.summary.coverage_ratio = 0.35;
    } else if (scene == "losses") {
        ia = make_iv(200, 16'670'000, 0, 0);
        ib = make_iv(180, 16'670'000, 0, 0);
        losses_b = 20;
        b.summary.dropped_samples = 20;
    } else if (scene == "duration_mismatch") {
        ia = make_iv(120, 16'670'000, 0, 0);
        ib = make_iv(480, 16'670'000, 0, 0);
        a.summary.duration_ns = 2'000'000'000;
        b.summary.duration_ns = 8'000'000'000;
    } else if (scene == "dual_stream") {
        ia = make_iv(200, 16'670'000, 0, 0);
        ib = make_iv(200, 16'670'000, 0, 0);
        a.stream.identity = "1/1/1/1/1";
        b.stream.identity = "1/1/1/1/2";
    } else if (scene == "no_power") {
        ia = make_iv(180, 16'670'000, 0, 0);
        ib = make_iv(180, 15'000'000, 0, 0);
    } else if (scene == "unknown_cfg") {
        ia = make_iv(160, 16'670'000, 0, 0);
        ib = make_iv(160, 16'670'000, 0, 0);
    } else {
        ia = make_iv(200, 16'670'000, 40, 28'000'000);
        ib = make_iv(200, 13'000'000, 80, 22'000'000);
        power(a, 170, 32);
        power(b, 155, 32);
        b.declared.preset = "alto";
        a.declared.preset = "médio";
    }
    fill_side_from_intervals(a, ia, losses_a);
    fill_side_from_intervals(b, ib, losses_b);
    if (scene != "no_power" && scene != "thin_coverage" && scene != "unknown_cfg") {
        if (!a.gpu_power.mean_w) {
            power(a, 160, 24);
        }
        if (!b.gpu_power.mean_w) {
            power(b, 160, 24);
        }
    }
    auto r = compare_frame_sides(std::move(a), std::move(b));
    r.histogram = make_hist(r.a.frametime, r.b.frametime, ia, ib);
    return r;
}

std::string frame_compare_json(const FrameCompareResult& r) {
    std::ostringstream o;
    o << "{\"format\":\"perflens.frame-compare\",\"version\":1,\"method\":\"" << kFrameCompareMethod
      << "\",\"semantics\":\"" << kCaptureSemantics << "\",\"ok\":" << (r.ok ? "true" : "false")
      << ",\"cost_ms\":" << r.cost_ms << ",\"mixed_semantics\":" << (r.mixed_semantics ? "true" : "false");
    auto side = [&](char lab, const FrameSideStats& s) {
        o << ",\"" << lab << "\":{\"id\":\"" << json_escape(s.summary.id) << "\",\"name\":\""
          << json_escape(s.summary.name) << "\",\"origin\":\"" << json_escape(s.summary.origin)
          << "\",\"stream\":\"" << json_escape(s.stream.identity) << "\",\"presentations\":" << s.presentations
          << ",\"losses\":" << s.losses << ",\"coverage\":" << s.summary.coverage_ratio
          << ",\"fps\":" << (s.frametime.n ? json_num(s.frametime.fps) : "null")
          << ",\"fg\":\"" << json_escape(s.declared.fg) << "\"}";
    };
    side('a', r.a);
    side('b', r.b);
    o << ",\"metrics\":[";
    bool first = true;
    for (const auto& m : r.metrics) {
        if (!first) {
            o << ',';
        }
        first = false;
        o << "{\"id\":\"" << json_escape(m.id) << "\",\"unit\":\"" << json_escape(m.unit)
          << "\",\"lower_better\":" << (m.lower_better ? "true" : "false") << ",\"a\":" << json_num(m.a)
          << ",\"b\":" << json_num(m.b) << ",\"abs\":" << json_num(m.abs_diff) << ",\"pct\":" << json_num(m.pct_diff)
          << ",\"note\":\"" << json_escape(m.note) << "\"}";
    }
    o << "],\"comparability\":[";
    first = true;
    for (const auto& c : r.comparability) {
        if (!first) {
            o << ',';
        }
        first = false;
        o << "{\"field\":\"" << json_escape(c.field) << "\",\"a\":\"" << json_escape(c.a) << "\",\"b\":\""
          << json_escape(c.b) << "\",\"status\":\"" << json_escape(c.status) << "\"}";
    }
    o << "],\"findings\":[";
    first = true;
    for (const auto& f : r.findings) {
        if (!first) {
            o << ',';
        }
        first = false;
        o << '"' << json_escape(f) << '"';
    }
    o << "],\"limitations\":[";
    first = true;
    for (const auto& f : r.limitations) {
        if (!first) {
            o << ',';
        }
        first = false;
        o << '"' << json_escape(f) << '"';
    }
    o << "]}\n";
    return o.str();
}

std::string frame_compare_csv(const FrameCompareResult& r) {
    std::string body =
        "metric,unit,lower_better,a,b,abs_diff,pct_diff,note\n";
    auto cell = [](std::optional<double> v) {
        if (!v) {
            return std::string{};
        }
        std::ostringstream o;
        o.precision(17);
        o << *v;
        return o.str();
    };
    for (const auto& m : r.metrics) {
        body += m.id + ',' + m.unit + ',' + (m.lower_better ? "1" : "0") + ',' + cell(m.a) + ',' + cell(m.b) + ','
                + cell(m.abs_diff) + ',' + cell(m.pct_diff) + ',' + m.note + '\n';
    }
    body += "session_a," + r.a.summary.id + "\n";
    body += "session_b," + r.b.summary.id + "\n";
    body += "stream_a," + r.a.stream.identity + "\n";
    body += "stream_b," + r.b.stream.identity + "\n";
    body += "method," + std::string(kFrameCompareMethod) + "\n";
    body += "semantics," + std::string(kCaptureSemantics) + "\n";
    return body;
}

bool export_frame_compare(const FrameCompareResult& r, const std::string& path, std::string_view format,
                          bool overwrite, std::string& error) {
    const auto body = format == "csv" ? frame_compare_csv(r) : frame_compare_json(r);
    return write_atomic(path, body, overwrite, error);
}

bool merge_declared_graphics(SessionStore& store, const std::string& session_id, const DeclaredGraphics& g,
                             std::string& error) {
    // Grava em session_metadata. O ambiente capturado não é alterado.
    std::vector<std::pair<std::string, std::string>> fields;
    auto set = [&](const char* k, const std::string& v) {
        if (!v.empty()) {
            fields.emplace_back(k, v);
        }
    };
    set("declared.game", g.game);
    set("declared.api", g.api);
    set("declared.proton", g.proton);
    set("declared.output_res", g.output_res);
    set("declared.internal_res", g.internal_res);
    set("declared.preset", g.preset);
    set("declared.upscaler", g.upscaler);
    set("declared.quality", g.quality);
    set("declared.fg", g.fg);
    set("declared.fg_mul", g.fg_mul);
    set("declared.optiscaler", g.optiscaler);
    set("declared.optiscaler_ver", g.optiscaler_ver);
    set("declared.vsync", g.vsync);
    set("declared.fps_limit", g.fps_limit);
    set("declared.rt", g.rt);
    set("declared.scenario", g.scenario);
    set("declared.notes", g.notes);
    return fields.empty() || store.set_metadata(session_id, fields, error);
}

} // namespace perflens::sessions
