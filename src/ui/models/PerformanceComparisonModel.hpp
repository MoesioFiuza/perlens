#pragma once

#include "sessions/FrameCompare.hpp"

#include <QObject>
#include <QThreadPool>
#include <QUrl>
#include <QVariant>

class PerformanceComparisonModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QVariantList choices READ choices NOTIFY changed)
    Q_PROPERTY(QVariantList metrics READ metrics NOTIFY changed)
    Q_PROPERTY(QVariantList environment READ environment NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(int reference READ reference NOTIFY changed)
    Q_PROPERTY(double target READ target WRITE setTarget NOTIFY changed)
public:
    explicit PerformanceComparisonModel(const perflens::sessions::SessionStore& store);
    ~PerformanceComparisonModel() override;

    void open(const QStringList& ids, const QString& reference, const QVariantList& catalog, const QString& stream = {});
    Q_INVOKABLE void close();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void add(const QString& id);
    Q_INVOKABLE void remove(int i);
    Q_INVOKABLE void move(int i, int direction);
    Q_INVOKABLE void setReference(int i);
    Q_INVOKABLE void setRange(int i, int stream, double fromSeconds, double toSeconds, int swapchain = -1);
    Q_INVOKABLE QVariantList chart(const QString& kind, bool normalized, int width = 320,
                                  double viewStart = 0, double viewEnd = 0) const;
    Q_INVOKABLE bool exportTo(const QUrl& file, bool csv);
    void setTarget(double fps);

    QVariantList entries() const;
    QVariantList choices() const { return catalog_; }
    QVariantList metrics() const;
    QVariantList environment() const;
    bool busy() const { return bool(job_); }
    QString notice() const { return notice_; }
    int reference() const { return reference_; }
    double target() const { return target_; }
signals:
    void changed();

private:
    using Side = perflens::sessions::FrameSideStats;
    using Streams = std::vector<perflens::sessions::FrameStreamInfo>;
    struct Selection {
        QString id;
        QString stream;
        qint64 from{}, to{};
        bool operator==(const Selection&) const = default;
        bool operator<(const Selection& other) const {
            return std::tie(id, stream, from, to) < std::tie(other.id, other.stream, other.from, other.to);
        }
    };
    struct Data {
        std::shared_ptr<const Side> side;
        std::shared_ptr<const Streams> streams;
    };
    using Cache = std::map<Selection, Data>;
    void request();
    bool valid(int i) const;
    const Data* data(int i) const;
    QVariantMap choice(const QString& id) const;

    const perflens::sessions::SessionStore& store_;
    QThreadPool worker_;
    std::shared_ptr<std::atomic<bool>> job_;
    std::vector<Selection> selection_;
    Cache cache_;
    QVariantList catalog_;
    QString notice_;
    int reference_{};
    double target_{60};
};
