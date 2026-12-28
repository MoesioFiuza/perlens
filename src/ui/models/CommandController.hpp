#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

class SettingsController;
class SessionController;
class ScriptStudioController;
class TelemetryController;

class CommandController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool coreOpen READ coreOpen WRITE setCoreOpen NOTIFY coreOpenChanged)
    Q_PROPERTY(bool paletteOpen READ paletteOpen WRITE setPaletteOpen NOTIFY paletteOpenChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QVariantList matches READ matches NOTIFY matchesChanged)
    Q_PROPERTY(QVariantList catalog READ catalog NOTIFY matchesChanged)
    Q_PROPERTY(int highlight READ highlight WRITE setHighlight NOTIFY highlightChanged)

public:
    explicit CommandController(QObject* parent = nullptr);

    void bind(SettingsController* settings, SessionController* sessions, TelemetryController* telemetry,
              ScriptStudioController* lua);

    [[nodiscard]] bool coreOpen() const { return core_open_; }
    void setCoreOpen(bool on);
    [[nodiscard]] bool paletteOpen() const { return palette_open_; }
    void setPaletteOpen(bool on);
    [[nodiscard]] QString query() const { return query_; }
    void setQuery(const QString& q);
    [[nodiscard]] QVariantList matches() const { return matches_; }
    [[nodiscard]] int highlight() const { return highlight_; }
    void setHighlight(int i);

    Q_INVOKABLE void execute(const QString& id);
    Q_INVOKABLE void executeHighlighted();
    Q_INVOKABLE void moveHighlight(int delta);
    [[nodiscard]] QVariantList catalog() const { return catalog_; }

signals:
    void coreOpenChanged();
    void paletteOpenChanged();
    void queryChanged();
    void matchesChanged();
    void highlightChanged();
    void requestPanel(int index);

private:
    void rebuild();
    void refreshMatches();
    [[nodiscard]] QVariantMap make(const QString& id, const QString& title, const QString& category,
                                   const QString& shortcut, bool enabled) const;

    SettingsController* settings_{nullptr};
    SessionController* sessions_{nullptr};
    TelemetryController* telemetry_{nullptr};
    ScriptStudioController* lua_{nullptr};
    bool core_open_{false};
    bool palette_open_{false};
    QString query_;
    QVariantList catalog_;
    QVariantList matches_;
    int highlight_{0};
};
