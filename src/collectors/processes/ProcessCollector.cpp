#include "ProcessCollector.hpp"
#include "ProcStat.hpp"

#include "platform/linux/Parse.hpp"
#include "platform/linux/ReadFile.hpp"

#include <pwd.h>
#include <unistd.h>

#include <algorithm>
#include <vector>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

namespace {

constexpr std::size_t kProcessBudget = 400;

std::string uid_name(std::int32_t uid) {
    passwd pwd{};
    passwd* result = nullptr;
    char buf[512];
    if (getpwuid_r(static_cast<uid_t>(uid), &pwd, buf, sizeof(buf), &result) == 0 && result != nullptr) {
        return pwd.pw_name;
    }
    return std::to_string(uid);
}

} // namespace

bool ProcessCollector::set_monitored_processes(std::vector<Identity> monitored) {
    std::erase_if(monitored, [](const Identity& key) { return key.first == 0; });
    std::ranges::sort(monitored);
    monitored.erase(std::unique(monitored.begin(), monitored.end()), monitored.end());
    if (monitored_ == monitored) {
        return false;
    }
    monitored_ = std::move(monitored);
    return true;
}

std::vector<std::uint32_t> ProcessCollector::select_pids() {
    std::vector<std::uint32_t> selected, candidates;
    selected.reserve(kProcessBudget);
    for (const auto& name : linuxos::list_directory("/proc")) {
        const auto pid = proc::integer<std::uint32_t>(name);
        if (!pid || *pid == 0) {
            continue;
        }
        if (std::ranges::binary_search(monitored_, *pid, {}, &Identity::first)) {
            selected.push_back(*pid);
            if (selected.size() == kProcessBudget) {
                return selected;
            }
        } else {
            candidates.push_back(*pid);
        }
    }
    const auto remaining = kProcessBudget - selected.size();
    if (candidates.size() <= remaining) {
        selected.insert(selected.end(), candidates.begin(), candidates.end());
        cursor_ = 0;
    } else {
        // Spread adjacent PIDs across the window; retain overlap for CPU deltas.
        std::ranges::sort(candidates, {}, [](std::uint32_t pid) { return pid * 2654435761u; });
        for (std::size_t i = 0; i < remaining; ++i) {
            selected.push_back(candidates[(cursor_ + i) % candidates.size()]);
        }
        cursor_ = (cursor_ + std::max<std::size_t>(1, remaining / 4)) % candidates.size();
    }
    return selected;
}

ProcessCollector::Metadata ProcessCollector::read_metadata(const std::string& base,
                                                          std::chrono::steady_clock::time_point now) {
    Metadata data;
    data.ts = now;
    if (const auto status = linuxos::read_file(base + "status", 8192)) {
        data.uid = proc::counter<std::int32_t>(*status, "Uid:").value_or(-1);
        data.voluntary_switches = proc::counter<std::int64_t>(*status, "voluntary_ctxt_switches:").value_or(-1);
        data.involuntary_switches = proc::counter<std::int64_t>(*status, "nonvoluntary_ctxt_switches:").value_or(-1);
        if (data.uid >= 0) {
            auto [entry, inserted] = uid_names_.try_emplace(data.uid);
            if (inserted) {
                entry->second = uid_name(data.uid);
            }
            data.user = entry->second;
        }
    } else {
        ++read_failures_;
    }
    if (const auto cg = linuxos::read_file(base + "cgroup", 4096)) {
        auto line = linuxos::trim(*cg);
        line = line.substr(0, line.find('\n'));
        const auto slash = line.rfind('/');
        if (slash != line.npos) {
            data.cgroup = line.substr(slash);
        }
    } else {
        ++read_failures_;
    }
    if (const auto io = linuxos::read_file(base + "io", 4096)) {
        if (const auto bytes = proc::counter(*io, "read_bytes:")) {
            data.read_bytes = static_cast<double>(*bytes);
        }
        if (const auto bytes = proc::counter(*io, "write_bytes:")) {
            data.write_bytes = static_cast<double>(*bytes);
        }
    } else {
        ++read_failures_;
    }
    return data;
}

void ProcessCollector::collect(core::TelemetrySnapshot& snapshot) {
    read_failures_ = 0;
    const auto now = snapshot.monotonic_ts;
    const auto hz = static_cast<double>(proc::ticks_per_second());
    static const long page_size = ::sysconf(_SC_PAGESIZE);
    std::optional<double> uptime;
    if (const auto* sample = core::find_sample(snapshot, "system.uptime_seconds")) {
        if (sample->has_value()) {
            uptime = sample->value;
        }
    } else if (const auto text = linuxos::read_file("/proc/uptime", 64)) {
        uptime = linuxos::parse_f64(*text);
    } else {
        ++read_failures_;
    }
    const auto pids = select_pids();
    if (pids.empty()) {
        ++read_failures_;
    }
    decltype(previous_) next;
    next.reserve(pids.size());
    snapshot.processes.reserve(pids.size());
    for (const auto pid : pids) {
        const auto base = "/proc/" + std::to_string(pid) + "/";
        const auto text = linuxos::read_file(base + "stat", 4096);
        const auto stat = text ? proc::parse_stat(*text) : std::nullopt;
        if (!stat || static_cast<std::uint32_t>(stat->pid) != pid) {
            ++read_failures_;
            continue;
        }
        if (std::ranges::binary_search(monitored_, pid, {}, &Identity::first)
            && !std::ranges::binary_search(monitored_, Identity{pid, stat->starttime})) {
            continue; // Never substitute another incarnation of a monitored PID.
        }
        core::ProcessRecord record;
        record.pid = stat->pid;
        record.name = stat->name;
        record.starttime = stat->starttime;
        const auto& fields = stat->fields;
        record.state = fields[0];
        record.ppid = proc::integer<std::int32_t>(fields[1]).value_or(-1);
        if (const auto faults = proc::integer<std::uint64_t>(fields[7])) {
            record.minflt = *faults;
            record.minflt_available = true;
        }
        if (const auto faults = proc::integer<std::uint64_t>(fields[9])) {
            record.majflt = *faults;
            record.majflt_available = true;
        }
        record.threads = proc::integer<int>(fields[17]).value_or(-1);
        if (const auto pages = proc::integer<std::uint64_t>(fields[21]); pages && page_size > 0) {
            record.memory_bytes = static_cast<double>(*pages) * static_cast<double>(page_size);
        }
        if (hz > 0 && stat->ticks) {
            record.cpu_time_seconds = static_cast<double>(*stat->ticks) / hz;
        }
        if (hz > 0 && uptime) {
            const auto elapsed = *uptime - static_cast<double>(record.starttime) / hz;
            if (elapsed >= 0) {
                record.elapsed_seconds = elapsed;
            }
        }

        const auto prev = previous_.find(pid);
        const bool same = prev != previous_.end() && prev->second.starttime == record.starttime;
        const linuxos::CounterSample cpu{stat->ticks.value_or(0), now, stat->ticks.has_value()};
        if (same) {
            if (const auto percent = proc::cpu_percent(prev->second.cpu, cpu)) {
                record.cpu_percent = *percent;
                record.cpu_available = true;
            }
        }
        record.metadata_reused = same && now - prev->second.metadata.ts < std::chrono::seconds{10};
        auto metadata = record.metadata_reused ? std::move(prev->second.metadata) : read_metadata(base, now);
        if (!record.metadata_reused) {
            // A PID may have been recycled while reading the auxiliary files.
            const auto check = linuxos::read_file(base + "stat", 4096);
            const auto verified = check ? proc::parse_stat(*check) : std::nullopt;
            if (!verified || verified->pid != record.pid || verified->starttime != record.starttime) {
                ++read_failures_;
                continue;
            }
        }
        record.uid = metadata.uid;
        record.user = metadata.user;
        record.cgroup = metadata.cgroup;
        record.read_bytes = metadata.read_bytes;
        record.write_bytes = metadata.write_bytes;
        record.io_available = metadata.read_bytes >= 0 && metadata.write_bytes >= 0;
        record.voluntary_switches = metadata.voluntary_switches;
        record.involuntary_switches = metadata.involuntary_switches;
        record.status = core::MetricStatus::Available;
        next.emplace(pid, Prev{record.starttime, cpu, std::move(metadata)});
        snapshot.processes.push_back(std::move(record));
    }
    previous_ = std::move(next);
}

} // namespace perflens::collectors
