#pragma once

#include "ProcessTableModel.hpp"
#include "collectors/DemoProvider.hpp"
#include "collectors/linux/LinuxTelemetryProvider.hpp"
#include "core/history/SeriesHistory.hpp"
#include "core/scheduler/CollectionScheduler.hpp"
#include "core/temporal/TemporalEngine.hpp"
#include "diagnostics/DiagnosticEngine.hpp"
#include "platform/linux/SystemIdentity.hpp"

class SessionController;

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <mutex>
#include <optional>

class TelemetryController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool demonstration READ demonstration NOTIFY snapshotChanged)
    Q_PROPERTY(QString collectionState READ collectionState NOTIFY snapshotChanged)
    Q_PROPERTY(QString collectionDetail READ collectionDetail NOTIFY snapshotChanged)
    Q_PROPERTY(QString hostname READ hostname CONSTANT)
    Q_PROPERTY(QString distribution READ distribution CONSTANT)
    Q_PROPERTY(QString session READ session CONSTANT)
    Q_PROPERTY(QString kernel READ kernel CONSTANT)
    Q_PROPERTY(QString architecture READ architecture CONSTANT)
    Q_PROPERTY(QString uptime READ uptime NOTIFY snapshotChanged)
    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(int intervalMs READ intervalMs NOTIFY snapshotChanged)
    Q_PROPERTY(int logicalCpuCount READ logicalCpuCount NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantMap metrics READ metrics NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantMap series READ series NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantMap seriesTimes READ seriesTimes NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantMap instrumentation READ instrumentation NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantList topology READ topology NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantList logicalCpus READ logicalCpus NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantList storage READ storage NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantList network READ network NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantList sensors READ sensors NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY snapshotChanged)
    Q_PROPERTY(ProcessTableModel* processes READ processes CONSTANT)
    Q_PROPERTY(int temporalWindowSeconds READ temporalWindowSeconds WRITE setTemporalWindowSeconds NOTIFY temporalChanged)
    Q_PROPERTY(bool temporalLive READ temporalLive NOTIFY temporalChanged)
    Q_PROPERTY(bool cursorExpired READ cursorExpired NOTIFY temporalChanged)
    Q_PROPERTY(qint64 cursorNs READ cursorNs NOTIFY temporalChanged)
    Q_PROPERTY(qint64 temporalStartNs READ temporalStartNs NOTIFY temporalChanged)
    Q_PROPERTY(qint64 temporalEndNs READ temporalEndNs NOTIFY temporalChanged)
    Q_PROPERTY(QVariantList temporalTracks READ temporalTracks NOTIFY temporalChanged)
    Q_PROPERTY(QVariantList temporalEvents READ temporalEvents NOTIFY temporalChanged)
    Q_PROPERTY(QVariantList temporalStats READ temporalStats NOTIFY temporalChanged)
    Q_PROPERTY(QVariantList temporalCorrelations READ temporalCorrelations NOTIFY temporalChanged)
    Q_PROPERTY(QVariantList evidenceLimitations READ evidenceLimitations NOTIFY temporalChanged)
    Q_PROPERTY(QVariantMap cursorValues READ cursorValues NOTIFY temporalChanged)
    Q_PROPERTY(double engineMs READ engineMs NOTIFY temporalChanged)
    Q_PROPERTY(bool engineDeferred READ engineDeferred NOTIFY temporalChanged)
    Q_PROPERTY(QVariantList diagnostics READ diagnostics NOTIFY diagnosticsChanged)
    Q_PROPERTY(QVariantMap diagnosticStats READ diagnosticStats NOTIFY diagnosticsChanged)
    Q_PROPERTY(int ruleCount READ ruleCount NOTIFY diagnosticsChanged)
    Q_PROPERTY(bool uiActive READ uiActive NOTIFY uiActiveChanged)
    Q_PROPERTY(bool collectionPaused READ collectionPaused NOTIFY snapshotChanged)

public:
    explicit TelemetryController(bool demonstration, QObject* parent = nullptr);
    ~TelemetryController() override;

    void start();
    Q_INVOKABLE void setPaused(bool paused);
    void setIntervalMs(int ms);
    void setGraphicProfile(bool enabled);
    void setUiActive(bool active);
    void setBackgroundCollection(bool enabled);
    void setSessions(SessionController* sessions);
    Q_INVOKABLE void setVisiblePanel(int panel);
    [[nodiscard]] std::vector<std::pair<std::int64_t, double>> copyHistory(const std::string& id) const;
    [[nodiscard]] std::vector<perflens::core::ProcessRecord> copyProcesses() const;

    [[nodiscard]] bool demonstration() const { return demonstration_; }
    [[nodiscard]] QString collectionState() const { return collection_state_; }
    [[nodiscard]] QString collectionDetail() const { return collection_detail_; }
    [[nodiscard]] QString hostname() const { return hostname_; }
    [[nodiscard]] QString distribution() const { return distribution_; }
    [[nodiscard]] QString session() const { return session_; }
    [[nodiscard]] QString kernel() const { return kernel_; }
    [[nodiscard]] QString architecture() const { return architecture_; }
    [[nodiscard]] QString uptime() const { return uptime_; }
    [[nodiscard]] QString appVersion() const;
    [[nodiscard]] int intervalMs() const { return interval_ms_; }
    [[nodiscard]] int logicalCpuCount() const { return logical_cpu_count_; }
    [[nodiscard]] QVariantMap metrics() const { return metrics_; }
    [[nodiscard]] QVariantMap series() const { return series_; }
    [[nodiscard]] QVariantMap seriesTimes() const { return series_times_; }
    [[nodiscard]] QVariantMap instrumentation() const { return instrumentation_; }
    [[nodiscard]] QVariantList topology() const { return topology_; }
    [[nodiscard]] QVariantList logicalCpus() const { return logical_cpus_; }
    [[nodiscard]] QVariantList storage() const { return storage_; }
    [[nodiscard]] QVariantList network() const { return network_; }
    [[nodiscard]] QVariantList sensors() const { return sensors_; }
    [[nodiscard]] QVariantList devices() const { return devices_; }
    [[nodiscard]] ProcessTableModel* processes() { return &processes_; }
    [[nodiscard]] int temporalWindowSeconds() const { return engine_.window_seconds(); }
    [[nodiscard]] bool temporalLive() const { return engine_.follow_live(); }
    [[nodiscard]] bool cursorExpired() const { return engine_.cursor_expired(); }
    [[nodiscard]] qint64 cursorNs() const { return engine_.cursor_ns(); }
    [[nodiscard]] qint64 temporalStartNs() const { return engine_.window_start_ns(); }
    [[nodiscard]] qint64 temporalEndNs() const { return engine_.window_end_ns(); }
    [[nodiscard]] QVariantList temporalTracks() const { return temporal_tracks_; }
    [[nodiscard]] QVariantList temporalEvents() const { return temporal_events_; }
    [[nodiscard]] QVariantList temporalStats() const { return temporal_stats_; }
    [[nodiscard]] QVariantList temporalCorrelations() const { return temporal_correlations_; }
    [[nodiscard]] QVariantList evidenceLimitations() const { return evidence_limitations_; }
    [[nodiscard]] QVariantMap cursorValues() const { return cursor_values_; }
    [[nodiscard]] double engineMs() const { return engine_.engine_ms(); }
    [[nodiscard]] bool engineDeferred() const { return engine_.deferred(); }

    Q_INVOKABLE void setTemporalWindowSeconds(int seconds);
    Q_INVOKABLE void inspectAt(qint64 ns);
    Q_INVOKABLE void returnToLive();
    Q_INVOKABLE void toggleTemporalMetric(const QString& id);
    Q_INVOKABLE void inspectDiagnostic(const QString& ruleId, qint64 startNs, int windowSeconds);
    Q_INVOKABLE void inspectEvidence(const QVariantList& metrics, qint64 startNs, int windowSeconds);

    [[nodiscard]] QVariantList diagnostics() const { return diagnostics_view_; }
    [[nodiscard]] QVariantMap diagnosticStats() const { return diagnostic_stats_view_; }
    [[nodiscard]] int ruleCount() const { return diagnostics_.rule_count(); }
    [[nodiscard]] bool uiActive() const { return ui_active_; }
    [[nodiscard]] bool collectionPaused() const { return collection_paused_; }

signals:
    void snapshotChanged();
    void temporalChanged();
    void diagnosticsChanged();
    void uiActiveChanged();

private:
    void enqueueSnapshot(perflens::core::TelemetrySnapshot snapshot);
    void drainPending();
    void applySnapshot(perflens::core::TelemetrySnapshot snapshot);
    static QVariantMap metricToVariant(const perflens::core::MetricSample* sample);
    static QVariantMap nodeToVariant(const perflens::core::TopologyNode& node);

    bool demonstration_{false};
    perflens::collectors::LinuxTelemetryProvider linux_;
    perflens::collectors::DemoProvider demo_;
    perflens::core::ITelemetryProvider* provider_{nullptr};
    perflens::core::CollectionScheduler scheduler_;
    perflens::core::SeriesHistory history_{180};
    perflens::temporal::TemporalEngine engine_;
    perflens::diagnostics::DiagnosticEngine diagnostics_;
    std::mutex engine_mutex_;

    std::mutex pending_mutex_;
    std::optional<perflens::core::TelemetrySnapshot> pending_;
    std::atomic<bool> apply_queued_{false};

    QString hostname_;
    QString distribution_;
    QString session_;
    QString kernel_;
    QString architecture_;
    QString uptime_;
    QString collection_state_{QStringLiteral("idle")};
    QString collection_detail_;
    int interval_ms_{1000};
    int logical_cpu_count_{0};

    QVariantMap metrics_;
    QVariantMap series_;
    QVariantMap series_times_;
    QVariantMap instrumentation_;
    std::uint64_t dropped_snapshots_{0};
    QVariantList topology_;
    QVariantList logical_cpus_;
    QVariantList storage_;
    QVariantList network_;
    QVariantList sensors_;
    QVariantList devices_;
    ProcessTableModel processes_;
    QVariantList temporal_tracks_;
    QVariantList temporal_events_;
    QVariantList temporal_stats_;
    QVariantList temporal_correlations_;
    QVariantList evidence_limitations_;
    QVariantMap cursor_values_;
    QVariantList diagnostics_view_;
    QVariantMap diagnostic_stats_view_;
    bool ui_active_{true};
    bool collection_paused_{false};
    bool background_collection_{true};
    int visible_panel_{0};
    int apply_tick_{0};

    SessionController* sessions_{nullptr};
    perflens::platform::linuxos::SystemIdentity identity_raw_{};
    std::vector<perflens::core::ProcessRecord> last_processes_{};

    void applySchedulerPause();

    void publishTemporal();
    void publishDiagnostics();
    void appendHistory(const perflens::core::TelemetrySnapshot& snapshot);
    void publishSeries();
};
