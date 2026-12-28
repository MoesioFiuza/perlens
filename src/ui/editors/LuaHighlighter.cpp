#include "LuaHighlighter.hpp"

#include <QRegularExpression>
#include <QTextDocument>

class LuaHighlighter::Engine final : public QSyntaxHighlighter {
public:
    explicit Engine(QTextDocument* parent)
        : QSyntaxHighlighter(parent) {
        applyColors(QColor(QStringLiteral("#E8E4DC")));
    }

    void applyColors(const QColor& text) {
        default_.setForeground(text.isValid() ? text : QColor(QStringLiteral("#E8E4DC")));
        keyword_.setForeground(QColor(QStringLiteral("#E85D4C")));
        keyword_.setFontWeight(QFont::DemiBold);
        string_.setForeground(QColor(QStringLiteral("#C4A574")));
        comment_.setForeground(QColor(QStringLiteral("#6B6B6B")));
        number_.setForeground(text.isValid() ? text : QColor(QStringLiteral("#D4D4D4")));
        api_.setForeground(QColor(QStringLiteral("#8AA8C7")));
        rehighlight();
    }

    void highlightBlock(const QString& text) override {
        setFormat(0, text.length(), default_);
        static const QRegularExpression kw(
            QStringLiteral(R"(\b(and|break|do|else|elseif|end|false|for|function|goto|if|in|local|nil|not|or|repeat|return|then|true|until|while)\b)"));
        static const QRegularExpression api(
            QStringLiteral(R"(\b(ctx|metric|stats|events|correlation|available|coverage|entities|instrumentation|processes|storage)\b)"));
        static const QRegularExpression num(QStringLiteral(R"(\b\d+(\.\d+)?\b)"));
        static const QRegularExpression str(QStringLiteral(R"("([^"\\]|\\.)*"|'([^'\\]|\\.)*')"));
        static const QRegularExpression com(QStringLiteral(R"(--[^\n]*)"));

        auto apply = [&](const QRegularExpression& re, const QTextCharFormat& fmt) {
            auto it = re.globalMatch(text);
            while (it.hasNext()) {
                const auto m = it.next();
                setFormat(m.capturedStart(), m.capturedLength(), fmt);
            }
        };
        apply(kw, keyword_);
        apply(api, api_);
        apply(num, number_);
        apply(str, string_);
        apply(com, comment_);
    }

    QTextCharFormat default_;
    QTextCharFormat keyword_;
    QTextCharFormat string_;
    QTextCharFormat comment_;
    QTextCharFormat number_;
    QTextCharFormat api_;
};

LuaHighlighter::LuaHighlighter(QObject* parent)
    : QObject(parent) {}

void LuaHighlighter::setDocument(QQuickTextDocument* document) {
    if (document_ == document) {
        return;
    }
    document_ = document;
    delete engine_;
    engine_ = nullptr;
    if (document_ && document_->textDocument()) {
        engine_ = new Engine(document_->textDocument());
        engine_->applyColors(text_color_);
    }
    emit documentChanged();
}

void LuaHighlighter::setFollowTheme(bool on) {
    if (follow_theme_ == on) {
        return;
    }
    follow_theme_ = on;
    emit followThemeChanged();
}

void LuaHighlighter::setTextColor(const QColor& color) {
    if (text_color_ == color) {
        return;
    }
    text_color_ = color;
    if (engine_) {
        engine_->applyColors(text_color_);
    }
    emit textColorChanged();
}
