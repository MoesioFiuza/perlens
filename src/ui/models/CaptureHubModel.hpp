#pragma once

#include "apps/Applications.hpp"
#include "apps/CaptureStatus.hpp"
#include "SessionController.hpp"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <vector>

class CaptureHubModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList applications READ applications NOTIFY applicationsChanged)
    Q_PROPERTY(QVariantMap selected READ selected NOTIFY selectedChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(bool showComponents READ showComponents WRITE setShowComponents NOTIFY showComponentsChanged)
    Q_PROPERTY(int componentCount READ componentCount NOTIFY applicationsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString status READ status NOTIFY busyChanged)
    Q_PROPERTY(QVariantMap receiver READ receiver NOTIFY receiverChanged)
    Q_PROPERTY(QString copied READ copied NOTIFY copiedChanged)
    Q_PROPERTY(QString launcherPath READ launcherPath NOTIFY receiverChanged)
    Q_PROPERTY(bool launcherStable READ launcherStable NOTIFY receiverChanged)
    Q_PROPERTY(QVariantMap heroic READ heroic NOTIFY heroicChanged)
    Q_PROPERTY(QVariantMap capture READ capture NOTIFY liveChanged)
    Q_PROPERTY(QVariantMap diagnosis READ diagnosis NOTIFY liveChanged)

public:
    explicit CaptureHubModel(SessionController& sessions, QObject* parent = nullptr);
    ~CaptureHubModel() override;

    QVariantList applications() const { return visible_; }
    QVariantMap selected() const { return selected_; }
    QString query() const { return query_; }
    bool showComponents() const { return show_components_; }
    void setShowComponents(bool on);
    int componentCount() const { return components_; }
    bool busy() const { return busy_; }
    QString status() const { return status_; }
    QVariantMap receiver() const;
    QString copied() const { return copied_; }
    QString launcherPath() const { return launcher_; }
    bool launcherStable() const { return launcher_stable_; }
    // Catálogo único de aplicações; a Session Library lê daqui.
    const std::vector<perflens::apps::Application>& catalog() const { return apps_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void select(const QString& id);
    Q_INVOKABLE void setQuery(const QString& q);
    Q_INVOKABLE void setLaunchOptions(const QString& text);
    Q_INVOKABLE void setGamemode(bool on);
    Q_INVOKABLE void setProfile(const QString& profile);
    Q_INVOKABLE QString compose() const;
    Q_INVOKABLE bool copyCommand();
    Q_INVOKABLE bool copyText(const QString& text);
    Q_INVOKABLE bool addNative(const QString& name, const QString& path, const QString& notes);
    Q_INVOKABLE bool installHeroic();
    Q_INVOKABLE bool repairHeroic();
    Q_INVOKABLE bool removeHeroic();
    Q_INVOKABLE void selectStream(const QString& key);
    Q_INVOKABLE bool startCaptureRecording();
    QVariantMap heroic() const { return heroic_; }
    QVariantMap capture() const { return capture_; }
    QVariantMap diagnosis() const { return diagnosis_; }

signals:
    void applicationsChanged();
    void selectedChanged();
    void queryChanged();
    void showComponentsChanged();
    void busyChanged();
    void receiverChanged();
    void copiedChanged();
    void heroicChanged();
    void liveChanged();

private:
    void apply(std::vector<perflens::apps::Application> apps);
    void filter();
    void updateStatus();
    void persistSelected();
    void describeSelected();
    void applyHeroic(const perflens::apps::HeroicIntegration& state);
    void refreshLive();
    void publishLive();
    QVariantMap toVariant(const perflens::apps::Application& a) const;
    perflens::apps::CaptureEvidence evidence(const perflens::apps::Application& a) const;
    SessionController& sessions_;
    std::vector<perflens::apps::Application> apps_;
    QVariantList visible_;
    QVariantMap selected_;
    QString query_;
    QString status_;
    QString copied_;
    QString launcher_;
    QVariantMap heroic_;
    std::set<std::string> live_ids_;
    std::map<std::string, QVariantMap> live_by_id_;
    std::map<std::string, QString> stream_choice_;
    QVariantMap capture_;
    QVariantMap diagnosis_;
    QTimer live_;
    bool launcher_stable_{false};
    bool busy_{false};
    bool show_components_{false};
    int components_{0};
    using Catalog = std::pair<std::vector<perflens::apps::Application>, perflens::apps::HeroicIntegration>;
    std::future<Catalog> task_;
    QTimer poll_;
};
