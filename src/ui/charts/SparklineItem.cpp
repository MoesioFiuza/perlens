#include "SparklineItem.hpp"

#include <QSGFlatColorMaterial>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGNode>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {

QVector<qreal> fromVariantList(const QVariantList& list, bool keepGaps = false) {
    QVector<qreal> out;
    out.reserve(list.size());
    for (const auto& item : list) {
        bool ok = false;
        const qreal v = item.toReal(&ok);
        if (ok && std::isfinite(v)) {
            out.push_back(v);
        } else if (keepGaps) {
            out.push_back(std::numeric_limits<qreal>::quiet_NaN());
        }
    }
    return out;
}

QSGGeometryNode* makeLineNode(const QVector<QPointF>& points, const QColor& color, qreal width) {
    auto* node = new QSGGeometryNode();
    auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), points.size());
    geometry->setDrawingMode(QSGGeometry::DrawLineStrip);
    geometry->setLineWidth(float(width));
    auto* verts = geometry->vertexDataAsPoint2D();
    for (int i = 0; i < points.size(); ++i) {
        verts[i].set(float(points[i].x()), float(points[i].y()));
    }
    auto* material = new QSGFlatColorMaterial();
    material->setColor(color);
    node->setGeometry(geometry);
    node->setFlag(QSGNode::OwnsGeometry);
    node->setMaterial(material);
    node->setFlag(QSGNode::OwnsMaterial);
    return node;
}

} // namespace

SparklineItem::SparklineItem(QQuickItem* parent)
    : QQuickItem(parent) {
    setFlag(ItemHasContents, true);
    setAntialiasing(true);
}

QVariantList SparklineItem::values() const {
    QVariantList list;
    for (qreal v : values_) {
        list.push_back(v);
    }
    return list;
}

void SparklineItem::setValues(const QVariantList& values) {
    values_ = fromVariantList(values, true);
    emit valuesChanged();
    update();
}

QVariantList SparklineItem::valuesBelow() const {
    QVariantList list;
    for (qreal v : values_below_) {
        list.push_back(v);
    }
    return list;
}

void SparklineItem::setValuesBelow(const QVariantList& values) {
    values_below_ = fromVariantList(values, true);
    emit valuesBelowChanged();
    update();
}

QVariantList SparklineItem::timestamps() const {
    QVariantList list;
    for (qreal v : timestamps_) {
        list.push_back(v);
    }
    return list;
}

void SparklineItem::setTimestamps(const QVariantList& values) {
    timestamps_ = fromVariantList(values);
    emit timestampsChanged();
    update();
}

QVariantList SparklineItem::timestampsBelow() const {
    return QVariantList(timestamps_below_.cbegin(), timestamps_below_.cend());
}

void SparklineItem::setTimestampsBelow(const QVariantList& values) {
    timestamps_below_ = fromVariantList(values);
    emit timestampsBelowChanged();
    update();
}

QVariantList SparklineItem::markers() const {
    QVariantList list;
    for (qreal v : markers_) {
        list.push_back(v);
    }
    return list;
}

void SparklineItem::setMarkers(const QVariantList& values) {
    markers_ = fromVariantList(values);
    emit appearanceChanged();
    update();
}

void SparklineItem::setCursorTime(qreal value) {
    if (qFuzzyCompare(cursor_time_, value)) {
        return;
    }
    cursor_time_ = value;
    emit appearanceChanged();
    update();
}

void SparklineItem::setDomainStart(qreal value) {
    if (qFuzzyCompare(domain_start_, value)) {
        return;
    }
    domain_start_ = value;
    emit appearanceChanged();
    update();
}

void SparklineItem::setDomainEnd(qreal value) {
    if (qFuzzyCompare(domain_end_, value)) {
        return;
    }
    domain_end_ = value;
    emit appearanceChanged();
    update();
}

void SparklineItem::setShowCursor(bool value) {
    if (show_cursor_ == value) {
        return;
    }
    show_cursor_ = value;
    emit appearanceChanged();
    update();
}

void SparklineItem::setGapNs(qreal value) {
    if (qFuzzyCompare(gap_ns_, value)) {
        return;
    }
    gap_ns_ = value;
    emit appearanceChanged();
    update();
}

void SparklineItem::setCursorColor(const QColor& color) {
    if (cursor_color_ == color) {
        return;
    }
    cursor_color_ = color;
    emit appearanceChanged();
    update();
}

void SparklineItem::setStroke(const QColor& color) {
    if (stroke_ == color) {
        return;
    }
    stroke_ = color;
    emit appearanceChanged();
    update();
}

void SparklineItem::setStrokeBelow(const QColor& color) {
    if (stroke_below_ == color) {
        return;
    }
    stroke_below_ = color;
    emit appearanceChanged();
    update();
}

void SparklineItem::setAxisColor(const QColor& color) {
    if (axis_ == color) {
        return;
    }
    axis_ = color;
    emit appearanceChanged();
    update();
}

void SparklineItem::setLineWidth(qreal width) {
    if (qFuzzyCompare(line_width_, width)) {
        return;
    }
    line_width_ = width;
    emit appearanceChanged();
    update();
}

void SparklineItem::setMinimum(qreal value) {
    if (qFuzzyCompare(min_, value)) {
        return;
    }
    min_ = value;
    emit appearanceChanged();
    update();
}

void SparklineItem::setMaximum(qreal value) {
    if (qFuzzyCompare(max_, value)) {
        return;
    }
    max_ = value;
    emit appearanceChanged();
    update();
}

void SparklineItem::setAutoRange(bool value) {
    if (auto_range_ == value) {
        return;
    }
    auto_range_ = value;
    emit appearanceChanged();
    update();
}

void SparklineItem::setBidirectional(bool value) {
    if (bidirectional_ == value) {
        return;
    }
    bidirectional_ = value;
    emit appearanceChanged();
    update();
}

QSGNode* SparklineItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
    delete oldNode;
    auto* root = new QSGNode();

    const qreal w = width();
    const qreal h = height();
    if (w < 2 || h < 2) {
        return root;
    }

    qreal minv = min_;
    qreal maxv = max_;
    if (auto_range_) {
        minv = 0;
        maxv = 1;
        auto consider = [&](const QVector<qreal>& series) {
            for (qreal v : series) {
                if (!std::isfinite(v)) continue;
                minv = std::min(minv, v);
                maxv = std::max(maxv, v);
            }
        };
        consider(values_);
        consider(values_below_);
        if (maxv - minv < 1e-6) {
            maxv = minv + 1.0;
        }
    }

    const auto& lower_times = timestamps_below_.isEmpty() ? timestamps_ : timestamps_below_;
    const auto has_times = [](const auto& times, const auto& series) {
        return times.size() == series.size() && times.size() >= 2 && times.last() > times.first();
    };
    const bool timed = has_times(timestamps_, values_);
    const bool below_timed = bidirectional_ && has_times(lower_times, values_below_);
    const bool domain = domain_end_ > domain_start_;
    qreal t0 = timed ? timestamps_.first() : 0;
    qreal t1 = timed ? timestamps_.last() : 1;
    if (below_timed) {
        t0 = timed ? std::min(t0, lower_times.first()) : lower_times.first();
        t1 = timed ? std::max(t1, lower_times.last()) : lower_times.last();
    }
    if (domain) {
        t0 = domain_start_;
        t1 = domain_end_;
    }
    const qreal span_t = t1 - t0;
    const qreal span = std::max(1e-6, maxv - minv);

    const auto y_at = [&](qreal v, qreal y0, qreal y1, bool invert) {
        qreal n = (v - minv) / span;
        n = std::clamp(n, 0.0, 1.0);
        return invert ? (y0 + n * (y1 - y0)) : (y1 - n * (y1 - y0));
    };

    const auto append_segments = [&](const QVector<qreal>& series, qreal y0, qreal y1, bool invert,
                                     const QColor& color) {
        if (series.size() < 2) {
            return;
        }
        const auto& times = invert ? lower_times : timestamps_;
        const bool use_times = invert ? below_timed : timed;
        QVector<QPointF> seg;
        auto flush = [&] {
            if (seg.size() == 1) {
                // An isolated extremum is still visible, without crossing the gap.
                const auto point = seg.front();
                seg.front().setX(point.x() - 0.75);
                seg.push_back({point.x() + 0.75, point.y()});
            }
            if (seg.size() >= 2) {
                root->appendChildNode(makeLineNode(seg, color, line_width_));
            }
            seg.clear();
        };
        for (int i = 0; i < series.size(); ++i) {
            if (!std::isfinite(series[i])) {
                flush();
                continue;
            }
            if (use_times && i > 0 && times.at(i) - times.at(i - 1) > gap_ns_) {
                flush();
            }
            const qreal x = use_times ? (times.at(i) - t0) / span_t : qreal(i) / qreal(series.size() - 1);
            seg.push_back(QPointF(x * w, y_at(series[i], y0, y1, invert)));
        }
        flush();
    };

    if (bidirectional_) {
        const qreal mid = h * 0.5;
        QVector<QPointF> axis{{0, mid}, {w, mid}};
        root->appendChildNode(makeLineNode(axis, axis_, 1.0));
        append_segments(values_, 4, mid - 4, false, stroke_);
        append_segments(values_below_, mid + 4, h - 4, true, stroke_below_);
    } else {
        append_segments(values_, 4, h - 4, false, stroke_);
    }

    if (timed) {
        for (qreal marker : markers_) {
            if (marker < t0 || marker > timestamps_.last()) {
                continue;
            }
            const qreal x = ((marker - t0) / span_t) * w;
            root->appendChildNode(makeLineNode(QVector<QPointF>{{x, 0}, {x, h}}, cursor_color_, 1.0));
        }
        if (show_cursor_ && cursor_time_ >= t0 && cursor_time_ <= t1) {
            const qreal x = ((cursor_time_ - t0) / span_t) * w;
            root->appendChildNode(makeLineNode(QVector<QPointF>{{x, 0}, {x, h}}, cursor_color_, 1.2));
        }
    }
    return root;
}
