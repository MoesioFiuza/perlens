#pragma once

#include "sessions/Comparison.hpp"
#include "sessions/Recorder.hpp"
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
#include "frames/Capture.hpp"
#endif

#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <memory>
#include <mutex>

class SessionController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString recorderState READ recorderState NOTIFY recordingChanged)
    Q_PROPERTY(QString sessionName READ sessionName NOTIFY recordingChanged)
    Q_PROPERTY(qint64 elapsedNs READ elapsedNs NOTIFY recordingChanged)
    Q_PROPERTY(qint64 recordingElapsedNs READ recordingElapsedNs NOTIFY recordingChanged)
    Q_PROPERTY(QVariantMap persistStats READ persistStats NOTIFY recordingChanged)
    Q_PROPERTY(bool exclusive READ exclusive NOTIFY recordingChanged)
    Q_PROPERTY(QString storageState READ storageState CONSTANT)
    Q_PROPERTY(int storageSchema READ storageSchema CONSTANT)
    Q_PROPERTY(int requiredSchema READ requiredSchema CONSTANT)
    Q_PROPERTY(bool operationFailed READ operationFailed NOTIFY recordingChanged)
    Q_PROPERTY(bool demonstration READ demonstration CONSTANT)
    Q_PROPERTY(QVariantList library READ library NOTIFY libraryChanged)
    Q_PROPERTY(QString overlay READ overlay NOTIFY overlayChanged)
    Q_PROPERTY(QString replayId READ replayId NOTIFY replayChanged)
    Q_PROPERTY(bool replayPlaying READ replayPlaying NOTIFY replayChanged)
    Q_PROPERTY(double replaySpeed READ replaySpeed NOTIFY replayChanged)
    Q_PROPERTY(qint64 replayCursor READ replayCursor NOTIFY replayChanged)
    Q_PROPERTY(qint64 replayDuration READ replayDuration NOTIFY replayChanged)
    Q_PROPERTY(QVariantMap replaySeries READ replaySeries NOTIFY replayChanged)
    Q_PROPERTY(QVariantList replayMarkers READ replayMarkers NOTIFY replayChanged)
    Q_PROPERTY(QVariantList replayDiagnostics READ replayDiagnostics NOTIFY replayChanged)
    Q_PROPERTY(QVariantList replayEvents READ replayEvents NOTIFY replayChanged)
    Q_PROPERTY(QVariantMap compareResult READ compareResult NOTIFY compareChanged)
    Q_PROPERTY(bool compareBusy READ compareBusy NOTIFY compareChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY recordingChanged)

public:
    explicit SessionController(bool demonstration, QObject* parent = nullptr);
    ~SessionController() override;

    perflens::sessions::Recorder* recorder() { return &recorder_; }
    [[nodiscard]] const perflens::sessions::Recorder* recorder() const { return &recorder_; }
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    perflens::frames::Capture* frameCapture() const { return frame_capture_.get(); }
#endif
    QString frameCaptureError() const { return frame_capture_error_; }

    void onTick(const perflens::core::TelemetrySnapshot& snapshot,
                const std::vector<perflens::diagnostics::DiagnosticRecord>& diagnostics,
                const std::vector<perflens::temporal::TemporalEvent>& events,
                const perflens::platform::linuxos::SystemIdentity& identity, int interval_ms,
                std::string_view lua_manifest);
    void onSharedTick(std::shared_ptr<const perflens::core::TelemetrySnapshot> snapshot,
                      const std::vector<perflens::diagnostics::DiagnosticRecord>& diagnostics,
                      const std::vector<perflens::temporal::TemporalEvent>& events,
                      const perflens::platform::linuxos::SystemIdentity& identity, int interval_ms,
                      std::string_view lua_manifest);

    [[nodiscard]] QString recorderState() const;
    [[nodiscard]] QString sessionName() const;
    [[nodiscard]] qint64 elapsedNs() const;
    [[nodiscard]] qint64 recordingElapsedNs() const;
    [[nodiscard]] QVariantMap persistStats() const;
    [[nodiscard]] bool exclusive() const { return recorder_.exclusive(); }
    QString storageState() const { return storage_state_; }
    int storageSchema() const { return recorder_.store().stored_schema(); }
    int requiredSchema() const { return perflens::sessions::kSchemaVersion; }
    bool operationFailed() const;
    [[nodiscard]] bool demonstration() const { return demonstration_; }
    [[nodiscard]] QVariantList library() const { return library_; }
    [[nodiscard]] QString overlay() const { return overlay_; }
    [[nodiscard]] QString replayId() const { return replay_id_; }
    [[nodiscard]] bool replayPlaying() const { return replay_playing_; }
    [[nodiscard]] double replaySpeed() const { return replay_speed_; }
    [[nodiscard]] qint64 replayCursor() const { return replay_cursor_; }
    [[nodiscard]] qint64 replayDuration() const { return replay_duration_; }
    [[nodiscard]] QVariantMap replaySeries() const { return replay_series_; }
    [[nodiscard]] QVariantList replayMarkers() const { return replay_markers_; }
    [[nodiscard]] QVariantList replayDiagnostics() const { return replay_diagnostics_; }
    [[nodiscard]] QVariantList replayEvents() const { return replay_events_; }
    [[nodiscard]] QVariantMap compareResult() const { return compare_; }
    [[nodiscard]] bool compareBusy() const { return compare_busy_; }
    [[nodiscard]] QString lastError() const { return last_error_; }

    Q_INVOKABLE void refreshLibrary();
    Q_INVOKABLE bool startRecording(const QString& name, const QString& description,
                                    const QString& application, const QString& notes);
    Q_INVOKABLE void pauseRecording();
    Q_INVOKABLE void resumeRecording();
    Q_INVOKABLE void stopRecording();
    Q_INVOKABLE void addMarker(const QString& kind, const QString& title, const QString& description);
    Q_INVOKABLE void setOverlay(const QString& name);
    Q_INVOKABLE void renameSession(const QString& id, const QString& name);
    Q_INVOKABLE bool deleteSession(const QString& id, bool confirmed);
    Q_INVOKABLE void openReplay(const QString& id);
    Q_INVOKABLE void setReplayPlaying(bool playing);
    Q_INVOKABLE void setReplaySpeed(double speed);
    Q_INVOKABLE void setReplayCursor(qint64 ns);
    Q_INVOKABLE void closeReplay();
    Q_INVOKABLE void compare(const QString& a, const QString& b, const QString& align);
    Q_INVOKABLE void compareFrames(const QString& a, const QString& b, const QString& streamA,
                                   const QString& streamB, qint64 a0, qint64 a1, qint64 b0, qint64 b1);
    Q_INVOKABLE void swapFrameCompare();
    Q_INVOKABLE QVariantList listFrameStreams(const QString& id) const;
    Q_INVOKABLE bool setDeclaredGraphics(const QString& id, const QVariantMap& fields);
    Q_INVOKABLE bool exportFrameCompare(const QString& path, const QString& format, bool overwrite);
    Q_INVOKABLE bool exportCsv(const QString& id, const QString& path, bool overwrite);
    Q_INVOKABLE bool exportJson(const QString& id, const QString& path, bool overwrite);
    void persistDerived(const QVariantList& samples, const QString& scriptId, const QString& scriptHash,
                        const perflens::sessions::Recorder::RecordingPoint& point);

signals:
    void recordingChanged();
    void libraryChanged();
    void overlayChanged();
    void replayChanged();
    void compareChanged();

private:
    void tickReplay();
    void loadReplayWindow();
    void syncClock();
    void cancelFrameCompare();
    static QVariantMap summaryToVariant(const perflens::sessions::SessionSummary& s);
    static QVariantMap frameCompareToVariant(const perflens::sessions::FrameCompareResult& r);

    bool demonstration_{false};
    perflens::sessions::Recorder recorder_;
#ifdef PERFLENS_NATIVE_CAPTURE_ENABLED
    std::unique_ptr<perflens::frames::Capture> frame_capture_;
#endif
    std::mutex tick_mutex_;
    std::shared_ptr<const perflens::core::TelemetrySnapshot> last_snapshot_;
    perflens::platform::linuxos::SystemIdentity identity_{};
    int interval_ms_{1000};
    std::string lua_manifest_;
    QVariantList library_;
    QString overlay_;
    QString last_error_;
    QString startup_error_;
    QString logged_operation_error_;
    QString storage_state_;
    QString frame_capture_error_;
    QString replay_id_;
    bool replay_playing_{false};
    double replay_speed_{1.0};
    qint64 replay_cursor_{0};
    qint64 replay_duration_{0};
    QVariantMap replay_series_;
    QVariantList replay_markers_;
    QVariantList replay_diagnostics_;
    QVariantList replay_events_;
    QVariantMap compare_;
    bool compare_busy_{false};
    QThreadPool compare_worker_;
    std::shared_ptr<std::atomic<bool>> compare_cancel_;
    std::shared_ptr<const perflens::sessions::FrameCompareResult> last_frame_compare_;
    QString compare_a_;
    QString compare_b_;
    QString compare_stream_a_;
    QString compare_stream_b_;
    qint64 compare_a0_{0};
    qint64 compare_a1_{0};
    qint64 compare_b0_{0};
    qint64 compare_b1_{0};
    QTimer replay_timer_;
    QTimer poll_timer_;
    QTimer clock_timer_;
};
