#pragma once

#include "CaptureHubModel.hpp"
#include "SessionController.hpp"
#include "sessions/Library.hpp"

#include <QAbstractListModel>
#include <QHash>
#include <QLocale>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

// Session Library: linhas planas (grupos de aplicação e sessões) para uma
// lista virtualizada. Leituras do banco e resumos correm numa thread própria.
class SessionLibraryModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    Q_PROPERTY(bool writable READ writable NOTIFY stateChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY stateChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(int sessionCount READ sessionCount NOTIFY stateChanged)
    Q_PROPERTY(int applicationCount READ applicationCount NOTIFY stateChanged)
    Q_PROPERTY(int shownCount READ shownCount NOTIFY stateChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY filterChanged)
    Q_PROPERTY(QString scope READ scope WRITE setScope NOTIFY filterChanged)
    Q_PROPERTY(QString period READ period WRITE setPeriod NOTIFY filterChanged)
    Q_PROPERTY(QString application READ application WRITE setApplication NOTIFY filterChanged)
    Q_PROPERTY(QString sort READ sort WRITE setSort NOTIFY filterChanged)
    Q_PROPERTY(bool filtered READ filtered NOTIFY filterChanged)
    Q_PROPERTY(QVariantList applicationFilters READ applicationFilters NOTIFY stateChanged)
    Q_PROPERTY(QString currentId READ currentId NOTIFY detailChanged)
    Q_PROPERTY(QVariantMap detail READ detail NOTIFY detailChanged)
    Q_PROPERTY(QVariantList marked READ marked NOTIFY marksChanged)
    Q_PROPERTY(int markedCount READ markedCount NOTIFY marksChanged)
    Q_PROPERTY(int hiddenMarked READ hiddenMarked NOTIFY marksChanged)
    Q_PROPERTY(QString reference READ reference NOTIFY marksChanged)
    Q_PROPERTY(int markLimit READ markLimit CONSTANT)

public:
    enum Roles { TypeRole = Qt::UserRole + 1, KeyRole, RowRole };

    SessionLibraryModel(SessionController& sessions, CaptureHubModel& hub, QObject* parent = nullptr);
    ~SessionLibraryModel() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool ready() const { return ready_; }
    bool writable() const { return writable_; }
    bool loading() const { return loading_; }
    bool loaded() const { return loaded_; }
    QString notice() const { return notice_; }
    QString error() const { return error_; }
    int sessionCount() const { return static_cast<int>(items_.size()); }
    int applicationCount() const { return applications_; }
    int shownCount() const { return shown_; }
    QString query() const { return query_; }
    QString scope() const { return scope_; }
    QString period() const { return period_; }
    QString application() const { return application_; }
    QString sort() const { return sort_; }
    bool filtered() const;
    QVariantList applicationFilters() const { return application_filters_; }
    QString currentId() const { return current_; }
    QVariantMap detail() const { return detail_; }
    QVariantList marked() const;
    int markedCount() const { return static_cast<int>(marks_.size()); }
    int hiddenMarked() const;
    QString reference() const { return reference_; }
    int markLimit() const { return 6; }

    void setQuery(const QString& q);
    void setScope(const QString& s);
    void setPeriod(const QString& p);
    void setApplication(const QString& id);
    void setSort(const QString& s);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void clearFilters();
    Q_INVOKABLE void toggleGroup(const QString& key);
    Q_INVOKABLE void select(const QString& id);
    Q_INVOKABLE void showApplication(const QString& appId);
    Q_INVOKABLE int sessionsOf(const QString& appId) const;
    // Resumos: pedidos pelos delegados visíveis; largados quando saem do ecrã.
    Q_INVOKABLE void requestSummary(const QString& id);
    Q_INVOKABLE void releaseSummary(const QString& id);
    Q_INVOKABLE void recomputeSummary(const QString& id);
    Q_INVOKABLE void cancelSummaries();
    Q_INVOKABLE bool chooseStream(const QString& id, const QString& identity);
    // Seleção múltipla por identificador persistente.
    Q_INVOKABLE bool toggleMark(const QString& id);
    Q_INVOKABLE void clearMarks();
    Q_INVOKABLE void setReference(const QString& id);
    Q_INVOKABLE bool compareMarked();
    Q_INVOKABLE bool compareSession(const QString& id, const QString& stream);
    // Associação. Nada aqui altera processos ou streams gravados.
    Q_INVOKABLE QVariantList associationChoices(const QStringList& ids, const QString& filter) const;
    Q_INVOKABLE bool associate(const QStringList& ids, const QString& appId);
    Q_INVOKABLE bool dissociate(const QStringList& ids);
    Q_INVOKABLE bool addSecondary(const QString& id, const QString& appId);
    Q_INVOKABLE bool removeApplication(const QString& id, const QString& appId);
    Q_INVOKABLE bool promote(const QString& id, const QString& appId);
    Q_INVOKABLE bool restoreDeclared(const QString& id);
    Q_INVOKABLE bool saveMetadata(const QString& id, const QVariantMap& fields);
    Q_INVOKABLE bool remove(const QString& id);

signals:
    void stateChanged();
    void filterChanged();
    void detailChanged();
    void marksChanged();
    void comparisonRequested(const QStringList& ids, const QString& reference, const QVariantList& catalog,
                             const QString& stream);

private:
    QVariantList comparisonCatalog() const;
    struct Item {
        perflens::sessions::LibraryEntry entry;
        perflens::sessions::EffectiveApplications apps;
        perflens::sessions::LibraryGroup group;
        QString id, title, haystack, groupKey, groupName;
        bool custom_name{false};
    };
    struct Row {
        bool group{false};
        QString key; // chave do grupo ou id da sessão
        int item{-1};
        int count{0};
        qint64 latest{0};
    };
    struct Job {
        QString id;
        perflens::sessions::LibraryEntry entry;
        int priority{1};
    };

    void rebuild();
    void rebuildDetail();
    void notifySession(const QString& id);
    void applyEntries(std::vector<perflens::sessions::LibraryEntry> entries, bool ready, bool writable);
    void applySummary(const QString& id, perflens::sessions::PerformanceSummary summary, QString signature);
    void enqueue(const QString& id, int priority, bool force);
    void worker();
    bool matches(const Item& item) const;
    const Item* find(const QString& id) const;
    QString signature(const perflens::sessions::LibraryEntry& e) const;
    QString appName(const std::string& app_id) const;
    QVariantMap groupRow(const Row& row) const;
    QVariantMap sessionRow(const Item& item) const;
    QVariantMap summaryMap(const Item& item, bool full) const;
    QString number(double v, int decimals) const;
    QString dateText(qint64 unix, bool year) const;
    static QString durationText(qint64 ns);
    bool writeGuard();
    void afterWrite(bool ok, const std::string& error);

    SessionController& sessions_;
    CaptureHubModel& hub_;
    QLocale locale_;
    std::vector<Item> items_;
    std::vector<Row> rows_;
    QHash<QString, perflens::sessions::PerformanceSummary> summaries_;
    QHash<QString, QString> summary_signature_;
    QSet<QString> computing_;
    QSet<QString> collapsed_;
    QStringList marks_;
    QString reference_;
    QString current_;
    QVariantMap detail_;
    QVariantList application_filters_;
    QString query_, scope_{QStringLiteral("all")}, period_{QStringLiteral("all")}, application_,
        sort_{QStringLiteral("recent")};
    QString notice_, error_, stamp_;
    bool ready_{false}, writable_{false}, loading_{false}, loaded_{false};
    int applications_{0}, shown_{0};
    QTimer poll_;

    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::map<std::string, std::string> catalog_names_; // cópia para a thread
    QString running_;
    bool reload_{false}, stop_{false};
    std::atomic<bool> cancel_{false};
};
