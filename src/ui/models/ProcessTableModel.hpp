#pragma once

#include "core/telemetry/TelemetrySnapshot.hpp"

#include <QAbstractTableModel>
#include <QString>
#include <QVariantMap>
#include <QVector>

class ProcessTableModel final : public QAbstractTableModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(int sortColumn READ sortColumn NOTIFY sortChanged)
    Q_PROPERTY(int sortOrder READ sortOrder NOTIFY sortChanged)

public:
    enum Column { Pid, Name, User, Cpu, Memory, State, ColumnCount };

    explicit ProcessTableModel(QObject* parent = nullptr);

    [[nodiscard]] int count() const { return visible_.size(); }
    [[nodiscard]] int sortColumn() const { return sort_column_; }
    [[nodiscard]] int sortOrder() const { return int(sort_order_); }
    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    [[nodiscard]] QString filter() const { return filter_; }
    void setFilter(const QString& value);

    Q_INVOKABLE void sortBy(int column);
    Q_INVOKABLE QVariantMap recordAt(int row) const;
    Q_INVOKABLE int findRow(int pid, qulonglong starttime) const;
    void replace(const std::vector<perflens::core::ProcessRecord>& records);

signals:
    void countChanged();
    void filterChanged();
    void sortChanged();

private:
    void rebuild();
    void sortVisibleInPlace();
    void sortRows(QVector<perflens::core::ProcessRecord>& rows) const;
    [[nodiscard]] bool matches(const perflens::core::ProcessRecord& record) const;
    [[nodiscard]] static QVariantMap toMap(const perflens::core::ProcessRecord& record);

    QVector<perflens::core::ProcessRecord> all_;
    QVector<perflens::core::ProcessRecord> visible_;
    QString filter_;
    int sort_column_{Cpu};
    Qt::SortOrder sort_order_{Qt::DescendingOrder};
    int updates_since_sort_{0};
};
