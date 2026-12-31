#include "ProcessTableModel.hpp"

#include "core/telemetry/MetricStatus.hpp"

#include <QHash>
#include <QLocale>
#include <QPair>
#include <algorithm>

ProcessTableModel::ProcessTableModel(QObject* parent)
    : QAbstractTableModel(parent) {}

int ProcessTableModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return visible_.size();
}

int ProcessTableModel::columnCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return ColumnCount;
}

QVariant ProcessTableModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= visible_.size()) {
        return {};
    }
    const auto& row = visible_.at(index.row());
    if (role != Qt::DisplayRole) {
        return {};
    }
    switch (index.column()) {
    case Pid:
        return row.pid;
    case Name:
        return row.name.empty() ? QStringLiteral("—") : QString::fromStdString(row.name);
    case User:
        return row.user.empty() ? QStringLiteral("—") : QString::fromStdString(row.user);
    case Cpu:
        return row.cpu_available ? QLocale().toString(row.cpu_percent, 'f', 1) : QStringLiteral("—");
    case Memory: {
        if (row.memory_bytes < 0) {
            return QStringLiteral("—");
        }
        const double mib = row.memory_bytes / (1024.0 * 1024.0);
        return QLocale().toString(mib, 'f', 0) + QStringLiteral(" MiB");
    }
    case State:
        return row.state.empty() ? QStringLiteral("—") : QString::fromStdString(row.state);
    default:
        return {};
    }
}

QVariant ProcessTableModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
    case Pid:
        return QStringLiteral("PID");
    case Name:
        return tr("Nome");
    case User:
        return tr("Usuário");
    case Cpu:
        return QStringLiteral("CPU %");
    case Memory:
        return tr("Memória");
    case State:
        return tr("Estado");
    default:
        return {};
    }
}

void ProcessTableModel::setFilter(const QString& value) {
    if (filter_ == value) {
        return;
    }
    filter_ = value;
    rebuild();
    emit filterChanged();
}

void ProcessTableModel::sortBy(int column) {
    if (column == sort_column_) {
        sort_order_ = sort_order_ == Qt::AscendingOrder ? Qt::DescendingOrder : Qt::AscendingOrder;
    } else {
        sort_column_ = column;
        sort_order_ = Qt::DescendingOrder;
    }
    rebuild();
    emit sortChanged();
}

QVariantMap ProcessTableModel::toMap(const perflens::core::ProcessRecord& record) {
    QVariantMap map;
    map.insert(QStringLiteral("pid"), record.pid);
    map.insert(QStringLiteral("name"), QString::fromStdString(record.name));
    map.insert(QStringLiteral("user"), QString::fromStdString(record.user));
    map.insert(QStringLiteral("uid"), record.uid);
    map.insert(QStringLiteral("cpuAvailable"), record.cpu_available);
    map.insert(QStringLiteral("cpu"), record.cpu_available ? QVariant(record.cpu_percent) : QVariant{});
    map.insert(QStringLiteral("metadataReused"), record.metadata_reused);
    map.insert(QStringLiteral("reused"), record.reused);
    map.insert(QStringLiteral("memory"), record.memory_bytes);
    map.insert(QStringLiteral("state"), QString::fromStdString(record.state));
    map.insert(QStringLiteral("threads"), record.threads);
    map.insert(QStringLiteral("elapsed"), record.elapsed_seconds);
    map.insert(QStringLiteral("starttime"), QVariant::fromValue(qulonglong(record.starttime)));
    map.insert(QStringLiteral("ppid"), record.ppid);
    map.insert(QStringLiteral("cpuTime"), record.cpu_time_seconds);
    map.insert(QStringLiteral("minflt"), record.minflt_available
                   ? QVariant::fromValue(qulonglong(record.minflt)) : QVariant{});
    map.insert(QStringLiteral("majflt"), record.majflt_available
                   ? QVariant::fromValue(qulonglong(record.majflt)) : QVariant{});
    map.insert(QStringLiteral("ioAvailable"), record.io_available);
    map.insert(QStringLiteral("readBytes"), record.read_bytes);
    map.insert(QStringLiteral("writeBytes"), record.write_bytes);
    map.insert(QStringLiteral("volCtx"), QVariant::fromValue(qlonglong(record.voluntary_switches)));
    map.insert(QStringLiteral("involCtx"), QVariant::fromValue(qlonglong(record.involuntary_switches)));
    map.insert(QStringLiteral("cgroup"), QString::fromStdString(record.cgroup));
    map.insert(QStringLiteral("status"),
               QString::fromUtf8(perflens::core::to_string(record.status).data()));
    return map;
}

QVariantMap ProcessTableModel::recordAt(int row) const {
    if (row < 0 || row >= visible_.size()) {
        return {};
    }
    return toMap(visible_.at(row));
}

int ProcessTableModel::findRow(int pid, qulonglong starttime) const {
    if (pid <= 0) {
        return -1;
    }
    for (int i = 0; i < visible_.size(); ++i) {
        if (visible_.at(i).pid == pid && visible_.at(i).starttime == starttime) {
            return i;
        }
    }
    return -1;
}

void ProcessTableModel::replace(const std::vector<perflens::core::ProcessRecord>& records) {
    all_.clear();
    all_.reserve(int(records.size()));
    for (const auto& record : records) {
        all_.push_back(record);
    }

    QHash<QPair<int, qulonglong>, const perflens::core::ProcessRecord*> incoming;
    int filtered = 0;
    for (const auto& record : all_) {
        if (!matches(record)) {
            continue;
        }
        ++filtered;
        incoming.insert({record.pid, qulonglong(record.starttime)}, &record);
    }
    bool structural = filtered != visible_.size();
    if (!structural) {
        for (const auto& row : visible_) {
            if (!incoming.contains({row.pid, qulonglong(row.starttime)})) {
                structural = true;
                break;
            }
        }
    }
    if (!structural) {
        if (visible_.isEmpty()) {
            return;
        }
        bool availability_changed = false;
        for (int i = 0; i < visible_.size(); ++i) {
            auto& row = visible_[i];
            const auto* current = incoming.value({row.pid, qulonglong(row.starttime)});
            if (sort_column_ == Cpu && row.cpu_available != current->cpu_available) {
                availability_changed = true;
            }
            row = *current;
        }
        ++updates_since_sort_;
        if (availability_changed || updates_since_sort_ >= 5) {
            updates_since_sort_ = 0;
            sortVisibleInPlace();
        }
        emit dataChanged(index(0, 0), index(visible_.size() - 1, ColumnCount - 1));
        return;
    }
    updates_since_sort_ = 0;
    rebuild();
}

bool ProcessTableModel::matches(const perflens::core::ProcessRecord& record) const {
    if (filter_.isEmpty()) {
        return true;
    }
    const auto needle = filter_.toLower();
    return QString::fromStdString(record.name).toLower().contains(needle)
        || QString::number(record.pid).contains(needle)
        || QString::fromStdString(record.user).toLower().contains(needle);
}

void ProcessTableModel::sortVisibleInPlace() {
    emit layoutAboutToBeChanged();
    const auto persisted = persistentIndexList();
    QVector<QPair<int, qulonglong>> keys;
    keys.reserve(persisted.size());
    for (const auto& idx : persisted) {
        if (idx.isValid() && idx.row() < visible_.size()) {
            keys.push_back({visible_.at(idx.row()).pid, qulonglong(visible_.at(idx.row()).starttime)});
        } else {
            keys.push_back({-1, 0});
        }
    }
    sortRows(visible_);
    QModelIndexList next_indexes;
    for (int i = 0; i < keys.size(); ++i) {
        int row = -1;
        if (keys[i].first >= 0) {
            row = findRow(keys[i].first, keys[i].second);
        }
        next_indexes.push_back(row >= 0 ? index(row, persisted.at(i).column()) : QModelIndex());
    }
    changePersistentIndexList(persisted, next_indexes);
    emit layoutChanged();
}

void ProcessTableModel::sortRows(QVector<perflens::core::ProcessRecord>& rows) const {
    const auto less = [this](const perflens::core::ProcessRecord& a,
                             const perflens::core::ProcessRecord& b) {
        switch (sort_column_) {
        case Pid:
            return a.pid < b.pid;
        case Name:
            return a.name < b.name;
        case User:
            return a.user < b.user;
        case Memory:
            return a.memory_bytes < b.memory_bytes;
        case State:
            return a.state < b.state;
        case Cpu:
        default:
            return a.cpu_percent < b.cpu_percent;
        }
    };
    std::stable_sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) {
        if (sort_column_ == Cpu && a.cpu_available != b.cpu_available) {
            return a.cpu_available;
        }
        if (sort_column_ == Memory && (a.memory_bytes < 0) != (b.memory_bytes < 0)) {
            return a.memory_bytes >= 0;
        }
        if (sort_column_ == User && a.user.empty() != b.user.empty()) {
            return !a.user.empty();
        }
        return sort_order_ == Qt::AscendingOrder ? less(a, b) : less(b, a);
    });
}

void ProcessTableModel::rebuild() {
    QVector<perflens::core::ProcessRecord> next;
    for (const auto& record : all_) {
        if (matches(record)) {
            next.push_back(record);
        }
    }
    sortRows(next);
    bool same_identity = next.size() == visible_.size();
    if (same_identity) {
        for (int i = 0; i < next.size(); ++i) {
            if (next.at(i).pid != visible_.at(i).pid || next.at(i).starttime != visible_.at(i).starttime) {
                same_identity = false;
                break;
            }
        }
    }
    if (same_identity && !visible_.isEmpty()) {
        visible_ = std::move(next);
        emit dataChanged(index(0, 0), index(visible_.size() - 1, ColumnCount - 1));
        return;
    }
    beginResetModel();
    visible_ = std::move(next);
    endResetModel();
    emit countChanged();
}
