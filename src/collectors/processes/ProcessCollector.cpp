#include "ProcessCollector.hpp"

#include "platform/linux/Parse.hpp"
#include "platform/linux/ReadFile.hpp"

#include <pwd.h>
#include <unistd.h>

#include <algorithm>
#include <vector>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

namespace {

constexpr int kProcessBudget = 400;

std::string uid_name(std::int32_t uid) {
    passwd pwd{};
    passwd* result = nullptr;
    char buf[512];
    if (getpwuid_r(static_cast<uid_t>(uid), &pwd, buf, sizeof(buf), &result) == 0 && result != nullptr) {
        return pwd.pw_name;
    }
    return std::to_string(uid);
}

bool parse_stat(const std::string& text, core::ProcessRecord& record, std::uint64_t& cpu_time) {
    const auto open = text.find('(');
    const auto close = text.rfind(')');
    if (open == std::string::npos || close == std::string::npos || close <= open) {
        return false;
    }
    record.pid = static_cast<std::int32_t>(linuxos::parse_i64(text.substr(0, open)).value_or(0));
    record.name = text.substr(open + 1, close - open - 1);
    const auto rest = std::string_view(text).substr(close + 1);
    auto token = [&](std::size_t index) { return linuxos::parse_u64_token(rest, index); };
    if (!rest.empty()) {
        const auto trimmed = linuxos::trim(rest);
        if (!trimmed.empty()) {
            record.state = std::string(1, trimmed.front());
        }
    }
    // Campos 0-based após o comm: 1 ppid, 8 minflt, 10 majflt, 12 utime, 13 stime,
    // 17 num_threads, 19 starttime, 21 rss.
    record.ppid = static_cast<std::int32_t>(token(1).value_or(0));
    record.minflt = token(8).value_or(0);
    record.majflt = token(10).value_or(0);
    cpu_time = token(12).value_or(0) + token(13).value_or(0);
    record.threads = static_cast<int>(token(17).value_or(0));
    record.starttime = token(19).value_or(0);
    const auto rss_pages = token(21).value_or(0);
    record.memory_bytes = static_cast<double>(rss_pages);
    return record.pid > 0;
}

} // namespace

void ProcessCollector::collect(core::TelemetrySnapshot& snapshot) {
    read_failures_ = 0;
    if (clk_tck_ <= 0) {
        clk_tck_ = ::sysconf(_SC_CLK_TCK);
        if (clk_tck_ <= 0) {
            clk_tck_ = 100;
        }
    }
    if (page_size_ <= 0) {
        page_size_ = ::sysconf(_SC_PAGESIZE);
        if (page_size_ <= 0) {
            page_size_ = 4096;
        }
    }

    double uptime = 0;
    if (const auto text = linuxos::read_file("/proc/uptime", 64)) {
        uptime = linuxos::parse_f64(*text).value_or(0);
    }

    const auto names = linuxos::list_directory("/proc");
    std::vector<int> pids;
    pids.reserve(256);
    for (const auto& name : names) {
        if (name.empty() || name[0] < '1' || name[0] > '9') {
            continue;
        }
        if (const auto pid = linuxos::parse_i64(name)) {
            pids.push_back(static_cast<int>(*pid));
        }
        if (static_cast<int>(pids.size()) >= kProcessBudget) {
            break;
        }
    }

    std::unordered_map<Key, Prev, KeyHash> next;
    next.reserve(pids.size());
    const auto now = snapshot.monotonic_ts;

    for (int pid : pids) {
        const auto path = "/proc/" + std::to_string(pid) + "/stat";
        const auto text = linuxos::read_file(path, 4096);
        if (!text) {
            continue; // processo encerrado durante a leitura
        }
        core::ProcessRecord record;
        std::uint64_t cpu_time = 0;
        if (!parse_stat(*text, record, cpu_time)) {
            continue;
        }
        record.memory_bytes *= static_cast<double>(page_size_);
        record.cpu_time_seconds = static_cast<double>(cpu_time) / static_cast<double>(clk_tck_);
        if (uptime > 0 && record.starttime > 0) {
            record.elapsed_seconds = std::max(0.0, uptime - static_cast<double>(record.starttime) / static_cast<double>(clk_tck_));
        }
        const Key key{record.pid, record.starttime};
        Identity ident;
        const auto cached = identity_.find(key);
        const bool refresh_aux = cached == identity_.end() || (tick_ % 5 == 0);
        if (!refresh_aux && cached != identity_.end()) {
            ident = cached->second;
            record.uid = ident.uid;
            record.user = ident.user;
            record.cgroup = ident.cgroup;
            record.io_available = ident.io_available;
            record.read_bytes = ident.read_bytes;
            record.write_bytes = ident.write_bytes;
            record.voluntary_switches = ident.voluntary_switches;
            record.involuntary_switches = ident.involuntary_switches;
        } else {
            const auto proc = "/proc/" + std::to_string(pid) + "/";
            if (const auto status = linuxos::read_file(proc + "status", 8192)) {
                const auto uid_pos = status->find("Uid:");
                if (uid_pos != std::string::npos) {
                    record.uid = static_cast<std::int32_t>(
                        linuxos::parse_u64_token(status->substr(uid_pos + 4), 0).value_or(0));
                }
                const auto vol = status->find("voluntary_ctxt_switches:");
                if (vol != std::string::npos) {
                    record.voluntary_switches =
                        static_cast<std::int64_t>(linuxos::parse_u64(status->substr(vol + 24)).value_or(0));
                }
                const auto nvol = status->find("nonvoluntary_ctxt_switches:");
                if (nvol != std::string::npos) {
                    record.involuntary_switches =
                        static_cast<std::int64_t>(linuxos::parse_u64(status->substr(nvol + 27)).value_or(0));
                }
            }
            auto un = uid_names_.find(record.uid);
            if (un == uid_names_.end()) {
                un = uid_names_.emplace(record.uid, uid_name(record.uid)).first;
            }
            record.user = un->second;
            if (const auto cg = linuxos::read_file(proc + "cgroup", 4096)) {
                auto line = linuxos::trim(*cg);
                const auto nl = line.find('\n');
                if (nl != std::string_view::npos) {
                    line = line.substr(0, nl);
                }
                const auto slash = line.rfind('/');
                record.cgroup = std::string(slash == std::string_view::npos ? line : line.substr(slash));
            }
            if (const auto io = linuxos::read_file(proc + "io", 4096)) {
                const auto rpos = io->find("read_bytes:");
                const auto wpos = io->find("write_bytes:");
                std::uint64_t read_bytes = 0;
                std::uint64_t write_bytes = 0;
                if (rpos != std::string::npos) {
                    read_bytes = linuxos::parse_u64(io->substr(rpos + 11)).value_or(0);
                }
                if (wpos != std::string::npos) {
                    write_bytes = linuxos::parse_u64(io->substr(wpos + 12)).value_or(0);
                }
                record.io_available = true;
                record.read_bytes = static_cast<double>(read_bytes);
                record.write_bytes = static_cast<double>(write_bytes);
            }
            ident.uid = record.uid;
            ident.user = record.user;
            ident.cgroup = record.cgroup;
            ident.io_available = record.io_available;
            ident.read_bytes = record.read_bytes;
            ident.write_bytes = record.write_bytes;
            ident.voluntary_switches = record.voluntary_switches;
            ident.involuntary_switches = record.involuntary_switches;
        }
        std::uint64_t read_bytes = static_cast<std::uint64_t>(record.read_bytes);
        std::uint64_t write_bytes = static_cast<std::uint64_t>(record.write_bytes);
        const auto prev = previous_.find(key);
        if (prev != previous_.end()) {
            const auto dt = std::chrono::duration<double>(now - prev->second.ts).count();
            if (dt > 0.0 && cpu_time >= prev->second.cpu_time) {
                const double delta_ticks = static_cast<double>(cpu_time - prev->second.cpu_time);
                record.cpu_percent = 100.0 * delta_ticks / (static_cast<double>(clk_tck_) * dt);
            }
        }
        record.status = core::MetricStatus::Available;
        next[key] = Prev{cpu_time, read_bytes, write_bytes, now};
        identity_.insert_or_assign(key, std::move(ident));
        snapshot.processes.push_back(std::move(record));
    }
    previous_ = std::move(next);
    for (auto it = identity_.begin(); it != identity_.end();) {
        if (previous_.find(it->first) == previous_.end()) {
            it = identity_.erase(it);
        } else {
            ++it;
        }
    }
    ++tick_;
}

} // namespace perflens::collectors
