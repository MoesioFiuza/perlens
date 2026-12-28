#pragma once

#include <QColor>
#include <QObject>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QtQml/qqmlregistration.h>

class LuaHighlighter : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument* document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(bool followTheme READ followTheme WRITE setFollowTheme NOTIFY followThemeChanged)
    Q_PROPERTY(QColor textColor READ textColor WRITE setTextColor NOTIFY textColorChanged)

public:
    explicit LuaHighlighter(QObject* parent = nullptr);

    [[nodiscard]] QQuickTextDocument* document() const { return document_; }
    void setDocument(QQuickTextDocument* document);
    [[nodiscard]] bool followTheme() const { return follow_theme_; }
    void setFollowTheme(bool on);
    [[nodiscard]] QColor textColor() const { return text_color_; }
    void setTextColor(const QColor& color);

signals:
    void documentChanged();
    void followThemeChanged();
    void textColorChanged();

private:
    class Engine;
    QQuickTextDocument* document_{nullptr};
    Engine* engine_{nullptr};
    bool follow_theme_{false};
    QColor text_color_{QColor(QStringLiteral("#E8E4DC"))};
};
