#pragma once

#include "scripting/PublicApi.hpp"
#include "scripting/ScriptStore.hpp"
#include "scripting/WorkerHost.hpp"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <stop_token>

class TelemetryController;
class SessionController;

class ScriptStudioController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)
    Q_PROPERTY(QVariantList library READ library NOTIFY libraryChanged)
    Q_PROPERTY(QString currentId READ currentId NOTIFY currentChanged)
    Q_PROPERTY(QString source READ source WRITE setSource NOTIFY currentChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY currentChanged)
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY currentChanged)
    Q_PROPERTY(QString dataSource READ dataSource WRITE setDataSource NOTIFY dataSourceChanged)
    Q_PROPERTY(QString sessionId READ sessionId WRITE setSessionId NOTIFY dataSourceChanged)
    Q_PROPERTY(qint64 windowStartNs READ windowStartNs WRITE setWindowStartNs NOTIFY dataSourceChanged)
    Q_PROPERTY(qint64 windowEndNs READ windowEndNs WRITE setWindowEndNs NOTIFY dataSourceChanged)
    Q_PROPERTY(QVariantList console READ console NOTIFY consoleChanged)
    Q_PROPERTY(QVariantMap runtime READ runtime NOTIFY runtimeChanged)
    Q_PROPERTY(QVariantList apiDocs READ apiDocs CONSTANT)
    Q_PROPERTY(QVariantList completions READ completions NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList derivedMetrics READ derivedMetrics NOTIFY resultsChanged)
    Q_PROPERTY(QVariantList customDiagnostics READ customDiagnostics NOTIFY resultsChanged)
    Q_PROPERTY(bool integrateDiagnostics READ integrateDiagnostics WRITE setIntegrateDiagnostics NOTIFY resultsChanged)
    Q_PROPERTY(bool persistDerived READ persistDerived WRITE setPersistDerived NOTIFY resultsChanged)
    Q_PROPERTY(bool importAuthorized READ importAuthorized NOTIFY libraryChanged)
    Q_PROPERTY(bool isolationOk READ isolationOk NOTIFY runtimeChanged)
    Q_PROPERTY(QString isolationDetail READ isolationDetail NOTIFY runtimeChanged)
    Q_PROPERTY(bool editorFollowTheme READ editorFollowTheme WRITE setEditorFollowTheme NOTIFY openChanged)
    Q_PROPERTY(bool evalBusy READ evalBusy NOTIFY runtimeChanged)
    Q_PROPERTY(bool breakerTripped READ breakerTripped NOTIFY libraryChanged)
    Q_PROPERTY(QString pendingSelect READ pendingSelect NOTIFY currentChanged)
    Q_PROPERTY(QString workerPath READ workerPath NOTIFY runtimeChanged)

public:
    explicit ScriptStudioController(QObject* parent = nullptr);
    ~ScriptStudioController() override;

    void setTelemetry(TelemetryController* telemetry);
    void setSessions(SessionController* sessions);
    void setWorkerBinary(const QString& path);

    [[nodiscard]] bool open() const { return open_; }
    void setOpen(bool on);
    [[nodiscard]] QVariantList library() const { return library_; }
    [[nodiscard]] QString currentId() const { return current_id_; }
    [[nodiscard]] QString source() const { return source_; }
    void setSource(const QString& text);
    [[nodiscard]] bool dirty() const { return dirty_; }
    [[nodiscard]] bool readOnly() const { return read_only_; }
    [[nodiscard]] QString dataSource() const { return data_source_; }
    void setDataSource(const QString& src);
    [[nodiscard]] QString sessionId() const { return session_id_; }
    void setSessionId(const QString& id);
    [[nodiscard]] qint64 windowStartNs() const { return window_start_; }
    void setWindowStartNs(qint64 ns);
    [[nodiscard]] qint64 windowEndNs() const { return window_end_; }
    void setWindowEndNs(qint64 ns);
    [[nodiscard]] QVariantList console() const { return console_; }
    [[nodiscard]] QVariantMap runtime() const { return runtime_; }
    [[nodiscard]] QVariantList apiDocs() const;
    [[nodiscard]] QVariantList completions() const { return completions_; }
    [[nodiscard]] QVariantList derivedMetrics() const { return derived_; }
    [[nodiscard]] QVariantList customDiagnostics() const { return custom_diags_; }
    [[nodiscard]] bool integrateDiagnostics() const { return integrate_diags_ && !historical(); }
    void setIntegrateDiagnostics(bool on);
    [[nodiscard]] bool persistDerived() const { return persist_derived_; }
    void setPersistDerived(bool on);
    [[nodiscard]] bool importAuthorized() const { return store_.import_authorized(); }
    [[nodiscard]] bool isolationOk() const { return runtime_.value(QStringLiteral("isolationOk")).toBool(); }
    [[nodiscard]] QString isolationDetail() const { return runtime_.value(QStringLiteral("isolation")).toString(); }
    [[nodiscard]] bool editorFollowTheme() const { return editor_follow_theme_; }
    void setEditorFollowTheme(bool on);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool select(const QString& id, bool discard = false);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool createScript(const QString& id);
    Q_INVOKABLE bool duplicateScript(const QString& nextId);
    Q_INVOKABLE bool renameScript(const QString& nextId);
    Q_INVOKABLE bool deleteScript(bool confirmed);
    Q_INVOKABLE bool importScript(const QString& path);
    Q_INVOKABLE bool exportScript(const QString& path);
    Q_INVOKABLE void authorizeImport(bool on);
    Q_INVOKABLE bool setEnabled(bool on);
    Q_INVOKABLE void validate();
    Q_INVOKABLE void runManual();
    Q_INVOKABLE void runHistorical();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearConsole();
    Q_INVOKABLE QString consoleText() const;
    Q_INVOKABLE void copyConsole();
    Q_INVOKABLE void probeWorker();
    Q_INVOKABLE bool importFromUrl(const QUrl& url);
    Q_INVOKABLE bool exportToUrl(const QUrl& url);
    [[nodiscard]] bool evalBusy() const { return eval_busy_; }
    [[nodiscard]] bool breakerTripped() const { return failures_.value(current_id_) >= 3; }
    [[nodiscard]] QString pendingSelect() const { return pending_select_; }
    [[nodiscard]] QString workerPath() const { return worker_path_; }

signals:
    void openChanged();
    void libraryChanged();
    void currentChanged();
    void dataSourceChanged();
    void consoleChanged();
    void runtimeChanged();
    void resultsChanged();

private:
    struct Job;
    struct Worker;
    void rebuildLibrary();
    void log(const QString& kind, const QString& text);
    [[nodiscard]] bool historical() const;
    void invalidateResults();
    void dispatch(const QString& op, const QString& script, const QString& code);
    void applyResponse(const Job& job);
    void tickPeriodic();
    void updateRuntime();

    bool open_{false};
    bool dirty_{false};
    bool read_only_{true};
    bool integrate_diags_{false};
    bool persist_derived_{false};
    bool editor_follow_theme_{false};
    bool eval_busy_{false};
    bool manual_busy_{false};
    QHash<QString, int> failures_;
    std::size_t periodic_index_{0};
    std::uint64_t sequence_{0};
    QString worker_path_;
    QString current_id_;
    QString pending_select_;
    QString source_;
    QString data_source_{QStringLiteral("live")};
    QString session_id_;
    qint64 window_start_{0};
    qint64 window_end_{0};
    QVariantList library_;
    QVariantList console_;
    QVariantMap runtime_;
    QVariantList completions_;
    QVariantList derived_;
    QVariantList custom_diags_;
    perflens::scripting::ScriptStore store_;
    QPointer<TelemetryController> telemetry_;
    QPointer<SessionController> sessions_;
    QThread worker_thread_;
    Worker* worker_;
    std::stop_source cancellation_;
    QTimer periodic_;
};
