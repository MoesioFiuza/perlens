#pragma once

#include "frames/TraceData.hpp"
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <atomic>
#include <functional>
#include <future>

class SessionController;

class FrameTraceModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QVariantList streams READ streams NOTIFY streamsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(double threshold READ threshold NOTIFY changed)
    Q_PROPERTY(QString selected READ selected NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY changed)
    Q_PROPERTY(QVariantMap launcher READ launcher CONSTANT)
public:
    explicit FrameTraceModel(SessionController& sessions);
    ~FrameTraceModel() override;
    QVariantMap view() const { return view_; }
    QVariantList streams() const { return streams_; }
    bool busy() const { return pending_ || task_.valid(); }
    double threshold() const { return source_.isEmpty() ? liveThreshold_ : replayThreshold_; }
    QString selected() const { return selected_; }
    QString source() const { return source_; }
    QVariantMap launcher() const;
    Q_INVOKABLE void setActive(bool on);
    Q_INVOKABLE void setSource(const QString& sessionId);
    Q_INVOKABLE void select(const QString& key);
    Q_INVOKABLE void navigate(double begin, double end);
    Q_INVOKABLE void follow(int seconds);
    Q_INVOKABLE void inspect(double time);
    Q_INVOKABLE void exact();
    Q_INVOKABLE void setThreshold(double ms);
    Q_INVOKABLE void copy(const QString& value);
signals:
    void changed();
    void streamsChanged();
private:
    void invalidate(bool clear);
    void tick();
    void submit();
    SessionController& sessions_;
    QTimer timer_;
    QVariantMap view_;
    QVariantList streams_;
    QString selected_, source_;
    double liveThreshold_{25}, replayThreshold_{25}, begin_{}, end_{}, inspect_{-1};
    int seconds_{5};
    bool active_{}, pending_{}, exact_{}, following_{true};
    struct Result { QVariantMap view; QVariantList streams; QString selected; bool hasStreams{}; };
    std::future<Result> task_;
    std::shared_ptr<std::atomic_bool> cancelled_;
};
