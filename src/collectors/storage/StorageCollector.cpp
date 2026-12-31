#include "StorageCollector.hpp"

#include "collectors/CollectorCache.hpp"
#include "collectors/SampleFactory.hpp"
#include "platform/linux/Parse.hpp"
#include "platform/linux/Pressure.hpp"
#include "platform/linux/ReadFile.hpp"

#include <algorithm>
#include <sstream>
#include <sys/statvfs.h>

namespace perflens::collectors {
namespace linuxos = perflens::platform::linuxos;

namespace {

bool is_remote_fs(std::string_view type) {
    return type == "nfs" || type == "nfs4" || type == "cifs" || type == "smb3" || type == "fuse"
        || type.rfind("fuse.", 0) == 0 || type == "9p" || type == "afs";
}

bool is_virtual_block(std::string_view name) {
    return name.rfind("loop", 0) == 0 || name.rfind("ram", 0) == 0 || name.rfind("dm-", 0) == 0
        || name == "zram0" || name.rfind("zram", 0) == 0;
}

} // namespace

void StorageCollector::refresh_inventory() {
    inventory_.clear();
    nvme_temperature_paths_.clear();
    std::unordered_map<std::string, std::string> mounts; // device -> mountpoint
    std::unordered_map<std::string, std::string> fstype;
    if (const auto mountinfo = linuxos::read_file("/proc/self/mountinfo", 256 * 1024)) {
        std::istringstream stream(*mountinfo);
        std::string line;
        while (std::getline(stream, line)) {
            const auto sep = line.find(" - ");
            if (sep == std::string::npos) {
                continue;
            }
            const auto left = line.substr(0, sep);
            const auto right = line.substr(sep + 3);
            std::istringstream ls(left);
            std::string id, parent, dev, root, mount;
            ls >> id >> parent >> dev >> root >> mount;
            std::istringstream rs(right);
            std::string type, source;
            rs >> type >> source;
            if (source.rfind("/dev/", 0) == 0) {
                const auto name = source.substr(5);
                if (!mounts.contains(name)) {
                    mounts[name] = mount;
                    fstype[name] = type;
                }
            }
        }
    } else {
        ++read_failures_;
    }

    for (const auto& name : linuxos::list_directory("/sys/class/block")) {
        const auto uevent = linuxos::read_file("/sys/class/block/" + name + "/uevent", 4096);
        if (!uevent) {
            ++read_failures_;
            continue;
        }
        const std::string devtype = uevent->contains("DEVTYPE=partition") ? "partition" : "disk";
        if (is_virtual_block(name) && devtype == "disk") {
            continue;
        }

        core::StorageDeviceView view;
        view.id = name;
        view.name = name;
        view.kind = devtype;
        if (const auto mount = mounts.find(name); mount != mounts.end()) {
            view.mount = mount->second;
            view.fstype = fstype[name];
        }

        if (const auto size = linuxos::read_file("/sys/class/block/" + name + "/size", 64)) {
            if (const auto sectors = linuxos::parse_u64(*size)) {
                view.capacity_bytes = static_cast<double>(*sectors) * 512.0;
            }
        }

        if (!view.mount.empty() && !is_remote_fs(view.fstype)) {
            struct statvfs vfs {};
            if (::statvfs(view.mount.c_str(), &vfs) == 0) {
                const double total = static_cast<double>(vfs.f_frsize) * static_cast<double>(vfs.f_blocks);
                const double avail = static_cast<double>(vfs.f_frsize) * static_cast<double>(vfs.f_bavail);
                view.capacity_bytes = total;
                view.used_bytes = total - avail;
                view.status = core::MetricStatus::Available;
            } else {
                ++read_failures_;
                view.status = core::MetricStatus::Error;
                view.unavailable_reason = "statvfs falhou";
            }
        } else if (devtype == "disk") {
            view.status = core::MetricStatus::Available;
        } else if (is_remote_fs(view.fstype)) {
            view.status = core::MetricStatus::Unsupported;
            view.unavailable_reason = "Montagem remota: capacidade não consultada";
        } else {
            view.status = core::MetricStatus::Available;
        }

        if (devtype == "disk") {
            if (const auto model = linuxos::read_file("/sys/class/block/" + name + "/device/model", 128)) {
                view.model = std::string(linuxos::trim(*model));
            } else if (name.starts_with("nvme")) {
                const auto ctrl = name.substr(0, name.find('n', 4));
                if (const auto fallback = linuxos::read_file("/sys/class/nvme/" + ctrl + "/model", 128)) {
                    view.model = std::string(linuxos::trim(*fallback));
                }
            }
        }
        inventory_.push_back(std::move(view));
    }
    for (const auto& hw : linuxos::list_directory("/sys/class/hwmon")) {
        const auto base = std::string("/sys/class/hwmon/") + hw;
        const auto name = linuxos::read_file(base + "/name", 32);
        if (!name || linuxos::trim(*name) != "nvme") {
            continue;
        }
        if (const auto link = linuxos::read_symlink((base + "/device").c_str())) {
            const auto ctrl = link->substr(link->find_last_of('/') + 1);
            if (ctrl.starts_with("nvme")) {
                nvme_temperature_paths_[ctrl] = base + "/temp1_input";
            }
        }
    }
}

void StorageCollector::collect(core::TelemetrySnapshot& snapshot) {
    read_failures_ = 0;
    const auto mono = snapshot.monotonic_ts;
    const auto wall = snapshot.wall_ts;
    const auto put = [&](core::MetricSample sample) { snapshot.samples.insert_or_assign(sample.id, std::move(sample)); };

    struct DiskStat {
        std::uint64_t reads{}, read_sectors{}, read_ticks{};
        std::uint64_t writes{}, write_sectors{}, write_ticks{};
        std::uint64_t inflight{}, io_ticks{}, weighted{};
    };
    std::unordered_map<std::string, DiskStat> stats;
    const auto text = linuxos::read_file("/proc/diskstats", 256 * 1024);
    if (text) {
        std::istringstream stream(*text);
        std::string line;
        while (std::getline(stream, line)) {
            std::istringstream ls(line);
            unsigned maj = 0, min = 0;
            std::string name;
            DiskStat st;
            std::uint64_t merged_r = 0, merged_w = 0;
            if (!(ls >> maj >> min >> name >> st.reads >> merged_r >> st.read_sectors >> st.read_ticks
                  >> st.writes >> merged_w >> st.write_sectors >> st.write_ticks >> st.inflight
                  >> st.io_ticks >> st.weighted)) {
                ++read_failures_;
                continue;
            }
            stats[name] = st;
        }
        std::erase_if(previous_, [&](const auto& entry) { return !stats.contains(entry.first); });
    } else {
        ++read_failures_;
    }
    if (inventory_due(inventory_ts_, mono)) {
        refresh_inventory();
    }
    for (auto view : inventory_) {
        const auto& name = view.id;
        if (text && !stats.contains(name)) {
            continue;
        }
        if (const auto st = stats.find(name); st != stats.end()) {
            // Contadores Linux (diskstats): io_ticks e time_in_queue em milissegundos.
            //   throughput = Δsetores * 512 / Δt_s
            //   IOPS = Δcompletas / Δt_s
            //   latência média = Δ(rd|wr)_ticks / Δ(rd|wr)_ios   [ms/op]
            //   ocupação % = min(100, 100 * Δio_ticks_ms / Δt_ms)
            //   io_ticks conta milissegundos com I/O pendente; filas paralelas NVMe podem
            //   incrementar mais depressa que o tempo de parede. Isso não implica ocupação > 100%.
            //   profundidade média no intervalo = Δtime_in_queue_ms / Δt_ms
            DiskCounters current;
            current.sectors_read = {st->second.read_sectors, mono, true};
            current.sectors_write = {st->second.write_sectors, mono, true};
            auto& prev = previous_[name];
            if (const auto rate = linuxos::rate_per_second(prev.sectors_read, current.sectors_read)) {
                view.read_bytes_per_s = *rate * 512.0;
            }
            if (const auto rate = linuxos::rate_per_second(prev.sectors_write, current.sectors_write)) {
                view.write_bytes_per_s = *rate * 512.0;
            }
            // As partições têm contadores próprios, já incluídos no disco pai.
            if (view.kind == "partition") {
                prev = current;
                snapshot.storage.push_back(std::move(view));
                continue;
            }
            current.reads = {st->second.reads, mono, true};
            current.writes = {st->second.writes, mono, true};
            current.read_ticks = {st->second.read_ticks, mono, true};
            current.write_ticks = {st->second.write_ticks, mono, true};
            current.io_ticks = {st->second.io_ticks, mono, true};
            current.weighted = {st->second.weighted, mono, true};
            view.inflight = static_cast<double>(st->second.inflight);
            if (const auto rate = linuxos::rate_per_second(prev.reads, current.reads)) {
                view.read_iops = *rate;
            }
            if (const auto rate = linuxos::rate_per_second(prev.writes, current.writes)) {
                view.write_iops = *rate;
            }
            const auto d_reads = linuxos::delta(prev.reads.value, current.reads.value);
            const auto d_rt = linuxos::delta(prev.read_ticks.value, current.read_ticks.value);
            if (prev.reads.valid && d_reads && d_rt && *d_reads > 0.0) {
                view.read_latency_ms = *d_rt / *d_reads;
            }
            const auto d_writes = linuxos::delta(prev.writes.value, current.writes.value);
            const auto d_wt = linuxos::delta(prev.write_ticks.value, current.write_ticks.value);
            if (prev.writes.valid && d_writes && d_wt && *d_writes > 0.0) {
                view.write_latency_ms = *d_wt / *d_writes;
            }
            if (const auto busy = linuxos::rate_per_second(prev.io_ticks, current.io_ticks)) {
                // Δio_ticks (ms) / Δt (s) = ocupação percentual bruta; pode exceder 100.
                view.busy_ratio_raw = *busy / 10.0;
                view.busy_ratio = std::min(100.0, view.busy_ratio_raw);
            }
            if (const auto queued = linuxos::rate_per_second(prev.weighted, current.weighted)) {
                // Δtime_in_queue (ms) / Δt (s) = ms·fila / s; /1000 = profundidade média no intervalo.
                view.queue_depth = *queued / 1000.0;
            }
            prev = current;
        }

        snapshot.storage.push_back(std::move(view));
    }

    // Cada contador tem sua própria referência. Nunca publicar uma soma parcial como total.
    const auto put_total = [&](const char* id, const char* unit, double core::StorageDeviceView::*field) {
        double total = 0.0;
        bool available = false;
        for (const auto& device : snapshot.storage) {
            if (device.kind != "disk") {
                continue;
            }
            if (device.*field < 0.0) {
                available = false;
                break;
            }
            total += device.*field;
            available = true;
        }
        if (available) {
            put(make_sample(id, total, unit, "collector.storage", mono, wall));
        } else {
            put(make_unavailable(id, unit, "collector.storage",
                                 text ? "Aguardando amostra de referência" : "Falha ao ler contadores de disco",
                                 text ? core::MetricStatus::Unavailable : core::MetricStatus::Error, mono, wall));
        }
    };
    put_total("storage.read_bytes_per_s", "B/s", &core::StorageDeviceView::read_bytes_per_s);
    put_total("storage.write_bytes_per_s", "B/s", &core::StorageDeviceView::write_bytes_per_s);
    put_total("storage.read_iops", "/s", &core::StorageDeviceView::read_iops);
    put_total("storage.write_iops", "/s", &core::StorageDeviceView::write_iops);

    if (const auto pressure = linuxos::read_file("/proc/pressure/io", 4096)) {
        const auto psi = linuxos::parse_pressure(*pressure);
        if (psi.some) {
            put(make_sample("storage.pressure.some.avg10", psi.some_avg10, "%", "collector.storage", mono,
                            wall));
        }
        if (psi.full) {
            put(make_sample("storage.pressure.full.avg10", psi.full_avg10, "%", "collector.storage", mono,
                            wall));
        }
    } else {
        ++read_failures_;
    }

    std::unordered_map<std::string, double> nvme_temp_by_ctrl;
    for (const auto& [ctrl, path] : nvme_temperature_paths_) {
        const auto composite = linuxos::read_file(path, 32);
        if (!composite) {
            ++read_failures_;
            continue;
        }
        if (const auto millideg = linuxos::parse_f64(*composite)) {
            nvme_temp_by_ctrl[ctrl] = *millideg / 1000.0;
        }
    }
    for (auto& device : snapshot.storage) {
        if (device.kind != "disk" || device.id.rfind("nvme", 0) != 0) {
            continue;
        }
        const auto cut = device.id.find('n', 4);
        const auto ctrl = cut == std::string::npos ? device.id : device.id.substr(0, cut);
        if (const auto it = nvme_temp_by_ctrl.find(ctrl); it != nvme_temp_by_ctrl.end()) {
            device.temperature_c = it->second;
            device.temperature_available = true;
        }
    }
}

} // namespace perflens::collectors
