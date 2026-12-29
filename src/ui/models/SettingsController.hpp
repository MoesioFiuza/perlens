#pragma once

#include <QObject>
#include <QSettings>
#include <QString>

class SettingsController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged)
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY reduceMotionChanged)
    Q_PROPERTY(bool demonstration READ demonstration NOTIFY demonstrationChanged)
    Q_PROPERTY(int intervalMs READ intervalMs WRITE setIntervalMs NOTIFY intervalMsChanged)
    Q_PROPERTY(bool graphicProfile READ graphicProfile WRITE setGraphicProfile NOTIFY graphicProfileChanged)
    Q_PROPERTY(bool backgroundCollection READ backgroundCollection WRITE setBackgroundCollection NOTIFY backgroundCollectionChanged)
    Q_PROPERTY(QString configPath READ configPath CONSTANT)

public:
    explicit SettingsController(QObject* parent = nullptr);

    [[nodiscard]] bool dark() const { return dark_; }
    void setDark(bool value);

    [[nodiscard]] bool reduceMotion() const { return reduce_motion_; }
    void setReduceMotion(bool value);

    [[nodiscard]] bool demonstration() const { return demonstration_; }
    void setDemonstration(bool value);

    [[nodiscard]] int intervalMs() const { return interval_ms_; }
    void setIntervalMs(int value);
    [[nodiscard]] bool graphicProfile() const { return graphic_profile_; }
    void setGraphicProfile(bool value);
    [[nodiscard]] int collectionIntervalMs() const { return graphic_profile_ ? 250 : interval_ms_; }

    [[nodiscard]] bool backgroundCollection() const { return background_collection_; }
    void setBackgroundCollection(bool value);

    [[nodiscard]] QString configPath() const { return config_path_; }

    Q_INVOKABLE void toggleTheme();

signals:
    void darkChanged();
    void reduceMotionChanged();
    void demonstrationChanged();
    void intervalMsChanged();
    void graphicProfileChanged();
    void backgroundCollectionChanged();

private:
    void load();
    void save();

    QSettings settings_;
    bool dark_{false};
    bool reduce_motion_{false};
    bool demonstration_{false};
    int interval_ms_{1000};
    bool graphic_profile_{false};
    bool background_collection_{true};
    QString config_path_;
};
