#pragma once

#include <QColor>
#include <QQuickItem>
#include <QtQml>
#include <QVariantList>
#include <QVector>

class SparklineItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList values READ values WRITE setValues NOTIFY valuesChanged)
    Q_PROPERTY(QVariantList valuesBelow READ valuesBelow WRITE setValuesBelow NOTIFY valuesBelowChanged)
    Q_PROPERTY(QVariantList timestamps READ timestamps WRITE setTimestamps NOTIFY timestampsChanged)
    Q_PROPERTY(QVariantList timestampsBelow READ timestampsBelow WRITE setTimestampsBelow NOTIFY timestampsBelowChanged)
    Q_PROPERTY(QVariantList markers READ markers WRITE setMarkers NOTIFY appearanceChanged)
    Q_PROPERTY(qreal cursorTime READ cursorTime WRITE setCursorTime NOTIFY appearanceChanged)
    Q_PROPERTY(qreal domainStart READ domainStart WRITE setDomainStart NOTIFY appearanceChanged)
    Q_PROPERTY(qreal domainEnd READ domainEnd WRITE setDomainEnd NOTIFY appearanceChanged)
    Q_PROPERTY(bool showCursor READ showCursor WRITE setShowCursor NOTIFY appearanceChanged)
    Q_PROPERTY(qreal gapNs READ gapNs WRITE setGapNs NOTIFY appearanceChanged)
    Q_PROPERTY(QColor cursorColor READ cursorColor WRITE setCursorColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor stroke READ stroke WRITE setStroke NOTIFY appearanceChanged)
    Q_PROPERTY(QColor strokeBelow READ strokeBelow WRITE setStrokeBelow NOTIFY appearanceChanged)
    Q_PROPERTY(QColor axisColor READ axisColor WRITE setAxisColor NOTIFY appearanceChanged)
    Q_PROPERTY(qreal lineWidth READ lineWidth WRITE setLineWidth NOTIFY appearanceChanged)
    Q_PROPERTY(qreal minimum READ minimum WRITE setMinimum NOTIFY appearanceChanged)
    Q_PROPERTY(qreal maximum READ maximum WRITE setMaximum NOTIFY appearanceChanged)
    Q_PROPERTY(bool autoRange READ autoRange WRITE setAutoRange NOTIFY appearanceChanged)
    Q_PROPERTY(bool bidirectional READ bidirectional WRITE setBidirectional NOTIFY appearanceChanged)

public:
    explicit SparklineItem(QQuickItem* parent = nullptr);

    [[nodiscard]] QVariantList values() const;
    void setValues(const QVariantList& values);

    [[nodiscard]] QVariantList valuesBelow() const;
    void setValuesBelow(const QVariantList& values);

    [[nodiscard]] QVariantList timestamps() const;
    void setTimestamps(const QVariantList& values);
    [[nodiscard]] QVariantList timestampsBelow() const;
    void setTimestampsBelow(const QVariantList& values);

    [[nodiscard]] QVariantList markers() const;
    void setMarkers(const QVariantList& values);

    [[nodiscard]] qreal cursorTime() const { return cursor_time_; }
    void setCursorTime(qreal value);
    [[nodiscard]] qreal domainStart() const { return domain_start_; }
    void setDomainStart(qreal value);
    [[nodiscard]] qreal domainEnd() const { return domain_end_; }
    void setDomainEnd(qreal value);

    [[nodiscard]] bool showCursor() const { return show_cursor_; }
    void setShowCursor(bool value);

    [[nodiscard]] qreal gapNs() const { return gap_ns_; }
    void setGapNs(qreal value);

    [[nodiscard]] QColor cursorColor() const { return cursor_color_; }
    void setCursorColor(const QColor& color);

    [[nodiscard]] QColor stroke() const { return stroke_; }
    void setStroke(const QColor& color);

    [[nodiscard]] QColor strokeBelow() const { return stroke_below_; }
    void setStrokeBelow(const QColor& color);

    [[nodiscard]] QColor axisColor() const { return axis_; }
    void setAxisColor(const QColor& color);

    [[nodiscard]] qreal lineWidth() const { return line_width_; }
    void setLineWidth(qreal width);

    [[nodiscard]] qreal minimum() const { return min_; }
    void setMinimum(qreal value);

    [[nodiscard]] qreal maximum() const { return max_; }
    void setMaximum(qreal value);

    [[nodiscard]] bool autoRange() const { return auto_range_; }
    void setAutoRange(bool value);

    [[nodiscard]] bool bidirectional() const { return bidirectional_; }
    void setBidirectional(bool value);

signals:
    void valuesChanged();
    void valuesBelowChanged();
    void timestampsChanged();
    void timestampsBelowChanged();
    void appearanceChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) override;

private:

    QVector<qreal> values_;
    QVector<qreal> values_below_;
    QVector<qreal> timestamps_;
    QVector<qreal> timestamps_below_;
    QVector<qreal> markers_;
    qreal cursor_time_{-1.0};
    qreal domain_start_{0};
    qreal domain_end_{0};
    qreal gap_ns_{2.5e9};
    bool show_cursor_{false};
    QColor cursor_color_{QColor(0xC9, 0x24, 0x2E)};
    QColor stroke_{QColor(0xC9, 0x24, 0x2E)};
    QColor stroke_below_{QColor(0x19, 0x19, 0x19)};
    QColor axis_{QColor(0xA5, 0xA3, 0x9E)};
    qreal line_width_{1.5};
    qreal min_{0.0};
    qreal max_{100.0};
    bool auto_range_{false};
    bool bidirectional_{false};
};
