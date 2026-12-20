#include "SeriesPlot.h"

#include <QDateTime>
#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>
#include <algorithm>
#include <cmath>

#include "Hx.h"
#include "util.h"

namespace {

QSGGeometryNode *flatNode(QSGGeometry *g, QColor c) {
    auto *n = new QSGGeometryNode;
    n->setGeometry(g);
    n->setFlag(QSGNode::OwnsGeometry);
    auto *m = new QSGFlatColorMaterial;
    m->setColor(c);
    n->setMaterial(m);
    n->setFlag(QSGNode::OwnsMaterial);
    return n;
}

// a dashed horizontal line one unit thick, as triangles
QSGGeometryNode *dashes(double y, double w, double on, double off, QColor c) {
    const int count = int(std::ceil(w / (on + off)));
    auto *g = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), count * 6);
    g->setDrawingMode(QSGGeometry::DrawTriangles);
    auto *v = g->vertexDataAsPoint2D();
    const float y0 = float(std::round(y)), y1 = y0 + 1;
    for (int i = 0; i < count; ++i) {
        const float a = float(i * (on + off)), b = float(std::min(i * (on + off) + on, w));
        v[i * 6 + 0].set(a, y0);
        v[i * 6 + 1].set(b, y0);
        v[i * 6 + 2].set(a, y1);
        v[i * 6 + 3].set(b, y0);
        v[i * 6 + 4].set(b, y1);
        v[i * 6 + 5].set(a, y1);
    }
    return flatNode(g, c);
}

// a polyline `width` wide with a `feather` wide edge fading to transparent on each side (four vertices a point)
QSGGeometryNode *stroke(const std::vector<QPointF> &pts, double width, double feather, QColor c) {
    const int n = int(pts.size());
    auto *g = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), n * 4, (n - 1) * 18);
    g->setDrawingMode(QSGGeometry::DrawTriangles);
    auto *v = g->vertexDataAsColoredPoint2D();
    const double inner = std::max(width - feather, 0.0) / 2, outer = inner + feather;
    const double a = c.alphaF() * std::min(1.0, width / feather);
    const auto r = uchar(c.redF() * a * 255), gr = uchar(c.greenF() * a * 255), b = uchar(c.blueF() * a * 255),
               al = uchar(a * 255);
    auto normal = [&](int i, int j) {
        const double dx = pts[j].x() - pts[i].x(), dy = pts[j].y() - pts[i].y(), len = std::hypot(dx, dy);
        return len > 0 ? QPointF(-dy / len, dx / len) : QPointF(0, -1);
    };
    for (int i = 0; i < n; ++i) {
        QPointF m;
        if (i == 0 || i == n - 1) {
            m = i == 0 ? normal(0, 1) : normal(n - 2, n - 1);
        } else {
            const QPointF p = normal(i - 1, i), q = normal(i, i + 1);
            m = p + q;
            const double len = std::hypot(m.x(), m.y());
            m = len > 1e-6 ? m / len : p;
            m /= std::max(QPointF::dotProduct(m, p), 0.25); // miter, capped at 4x for spikes
        }
        const QPointF o = m * outer, in = m * inner, p = pts[i];
        v[i * 4 + 0].set(float((p + o).x()), float((p + o).y()), 0, 0, 0, 0);
        v[i * 4 + 1].set(float((p + in).x()), float((p + in).y()), r, gr, b, al);
        v[i * 4 + 2].set(float((p - in).x()), float((p - in).y()), r, gr, b, al);
        v[i * 4 + 3].set(float((p - o).x()), float((p - o).y()), 0, 0, 0, 0);
    }
    auto *ix = g->indexDataAsUShort();
    for (int i = 0; i + 1 < n; ++i)
        for (int k = 0; k < 3; ++k) {
            const quint16 a0 = quint16(i * 4 + k), a1 = quint16(a0 + 1), b0 = quint16(a0 + 4), b1 = quint16(a1 + 4);
            quint16 *t = ix + (i * 3 + k) * 6;
            t[0] = a0;
            t[1] = a1;
            t[2] = b0;
            t[3] = a1;
            t[4] = b1;
            t[5] = b0;
        }
    auto *node = new QSGGeometryNode;
    node->setGeometry(g);
    node->setFlag(QSGNode::OwnsGeometry);
    node->setMaterial(new QSGVertexColorMaterial);
    node->setFlag(QSGNode::OwnsMaterial);
    return node;
}

// the area under a polyline down to `bottom`
QSGGeometryNode *area(const std::vector<QPointF> &pts, double bottom, QColor c) {
    auto *g = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), int(pts.size()) * 2);
    g->setDrawingMode(QSGGeometry::DrawTriangleStrip);
    auto *v = g->vertexDataAsPoint2D();
    for (std::size_t i = 0; i < pts.size(); ++i) {
        v[i * 2].set(float(pts[i].x()), float(pts[i].y()));
        v[i * 2 + 1].set(float(pts[i].x()), float(bottom));
    }
    return flatNode(g, c);
}

} // namespace

SeriesPlot::SeriesPlot(QQuickItem *parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    connect(this, &QQuickItem::visibleChanged, this, &SeriesPlot::repaint);
}

QObject *SeriesPlot::source() const {
    return hx_;
}

void SeriesPlot::setSource(QObject *s) {
    auto *hx = qobject_cast<Hx *>(s);
    if (hx == hx_)
        return;
    disconnect(tick_);
    hx_ = hx;
    if (hx)
        tick_ = connect(hx, &Hx::tick, this, &SeriesPlot::repaint);
    emit changed();
    repaint();
}

void SeriesPlot::setLines(const QVariantList &v) {
    lines_ = v;
    parsedLines_.clear();
    for (const auto &x : v) {
        const auto m = x.toMap();
        parsedLines_.push_back({m.value("key").toString(), m.value("name").toString(), m.value("color").value<QColor>(),
                                m.value("main").toBool(), m.value("fill").toBool()});
    }
    emit changed();
    repaint();
}

void SeriesPlot::setMarks(const QVariantList &v) {
    marks_ = v;
    parsedMarks_.clear();
    for (const auto &x : v) {
        const auto m = x.toMap();
        parsedMarks_.push_back({m.value("v").toDouble(), m.value("color").value<QColor>()});
    }
    emit changed();
    repaint();
}

#define HX_SETTER(name, member, type)                                                                                  \
    void SeriesPlot::name(type v) {                                                                                    \
        if (member == v)                                                                                               \
            return;                                                                                                    \
        member = v;                                                                                                    \
        emit changed();                                                                                                \
        repaint();                                                                                                     \
    }
HX_SETTER(setMax, max_, qreal)
HX_SETTER(setShowGrid, showGrid_, bool)
HX_SETTER(setLineWidth, lineWidth_, qreal)
HX_SETTER(setPoints, points_, int)
HX_SETTER(setGridColor, gridColor_, const QColor &)
HX_SETTER(setFillAlpha, fillAlpha_, qreal)
HX_SETTER(setAxes, axes_, bool)
#undef HX_SETTER

void SeriesPlot::geometryChange(const QRectF &now, const QRectF &before) {
    QQuickItem::geometryChange(now, before);
    repaint();
}

void SeriesPlot::repaint() {
    if (!isVisible() || width() <= 0 || height() <= 0)
        return;
    layout();
    update();
    ++revision_;
    emit revisionChanged();
}

std::vector<const std::deque<double> *> SeriesPlot::series() const {
    static const std::deque<double> none;
    std::vector<const std::deque<double> *> data;
    for (const auto &l : parsedLines_)
        data.push_back(hx_ ? &hx_->history(l.key) : &none);
    return data;
}

double SeriesPlot::yOf(double v) const {
    const double h = height();
    return h - std::min(std::max(v, 0.0) / top_, 1.0) * (h - 2) - 1;
}

void SeriesPlot::layout() {
    const auto data = series();
    const int n = std::max(points_, 2);
    double dataMax = 0;
    for (const auto *d : data)
        for (auto it = d->end() - std::min(d->size(), std::size_t(n)); it != d->end(); ++it)
            dataMax = std::max(dataMax, *it);
    QVariantList ys, xs;
    gridYs_.clear();
    QString key;
    for (const auto &l : parsedLines_)
        if (key.isEmpty() || l.main)
            key = l.key;
    if (!axes_ || !hx_ || key.isEmpty()) {
        top_ = max_ > 0 ? max_ : std::max(dataMax, 1.0) * 1.15;
        for (int i = 1; i < 4; ++i)
            gridYs_.push_back(height() * i / 4);
    } else {
        // nice steps in the unit the axis reads (cores, bytes, ...), mapped back to stored values
        const auto axis = hx_->axisFor(key);
        const double scale = axis.scale > 0 ? axis.scale : 1;
        QList<qreal> ticks;
        if (max_ > 0) {
            top_ = max_;
            for (double t : hxui::HxUtil::niceTicks(max_ * scale, 5, axis.base))
                if (t <= max_ * scale * 1.0001)
                    ticks << t;
        } else {
            const double floor = axis.base == 1024 ? 1024 : 1;
            ticks = hxui::HxUtil::niceTicks(std::max(dataMax * scale * 1.04, floor), 5, axis.base);
            top_ = ticks.isEmpty() ? std::max(dataMax, 1.0) : ticks.last() / scale;
        }
        for (double t : ticks) {
            const double y = yOf(t / scale);
            ys << QVariantMap{{"y", y}, {"label", t == 0 ? QStringLiteral("0") : hx_->formatAxis(key, t)}};
            if (t > 0)
                gridYs_.push_back(y);
        }
        // x: how long ago, at nice second or minute steps
        const auto &times = hx_->times();
        const std::size_t count = std::min(times.size(), std::size_t(n));
        if (count >= 2) {
            const double step = width() / (n - 1);
            const qint64 newest = times.back();
            const double span = double(newest - times[times.size() - count]) / 1000.0;
            const bool minutes = span > 150;
            const auto marks = hxui::HxUtil::niceTicks(minutes ? span / 60 : span, 4, 10);
            for (double m : marks) {
                const double secs = minutes ? m * 60 : m;
                if (secs > span * 1.0001)
                    continue;
                std::size_t age = 0;
                while (age + 1 < count && double(newest - times[times.size() - 1 - (age + 1)]) / 1000.0 <= secs)
                    ++age;
                const QString label = secs == 0 ? QStringLiteral("现在")
                                      : minutes ? QString::number(m) + QStringLiteral(" 分前")
                                                : QString::number(m) + QStringLiteral(" 秒前");
                // a label needs about 60 px; drop the ones that would overlap the previous (newer) one
                const double x = width() - double(age) * step;
                if (!xs.isEmpty() && xs.back().toMap().value("x").toDouble() - x < 60)
                    continue;
                xs << QVariantMap{{"x", x}, {"label", label}};
            }
        }
    }
    if (ys != yTicks_) {
        yTicks_ = ys;
        emit yTicksChanged();
    }
    if (xs != xTicks_) {
        xTicks_ = xs;
        emit xTicksChanged();
    }
}

QVariantMap SeriesPlot::sampleAt(qreal x, int) const {
    const auto data = series();
    const int n = std::max(points_, 2);
    const double step = width() / (n - 1);
    std::size_t count = 0;
    for (const auto *d : data)
        count = std::max(count, std::min(d->size(), std::size_t(n)));
    if (!hx_ || count == 0)
        return {};
    const auto age = std::size_t(std::clamp(std::round((width() - x) / step), 0.0, double(count - 1)));
    QVariantList rows;
    for (std::size_t k = 0; k < parsedLines_.size(); ++k) {
        const auto &d = *data[k];
        if (age >= std::min(d.size(), std::size_t(n)))
            continue;
        const double v = d[d.size() - 1 - age];
        const auto &l = parsedLines_[k];
        rows << QVariantMap{{"name", l.name.isEmpty() ? l.key : l.name},
                            {"color", l.color},
                            {"value", hx_->formatValue(l.key, v)},
                            {"y", yOf(v)}};
    }
    QString title;
    const auto &times = hx_->times();
    if (age < times.size()) {
        const qint64 t = times[times.size() - 1 - age];
        const qint64 ago = (times.back() - t + 500) / 1000;
        title = QDateTime::fromMSecsSinceEpoch(t).toString(QStringLiteral("HH:mm:ss")) +
                (ago == 0 ? QStringLiteral(" · 现在") : QStringLiteral(" · %1 秒前").arg(ago));
    }
    return {{"x", width() - double(age) * step}, {"title", title}, {"rows", rows}};
}

QSGNode *SeriesPlot::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    delete old;
    const double w = width(), h = height();
    if (w <= 0 || h <= 0)
        return nullptr;
    auto *root = new QSGNode;
    if (showGrid_)
        for (double y : gridYs_)
            root->appendChildNode(dashes(y, w, 3, 4, gridColor_));
    const auto data = series();
    const int n = std::max(points_, 2);
    for (const auto &m : parsedMarks_) {
        QColor c = m.color;
        c.setAlphaF(c.alphaF() * 0.7);
        root->appendChildNode(dashes(yOf(m.v), w, 4, 4, c));
    }
    const double feather = 1.0 / (window() ? window()->effectiveDevicePixelRatio() : 1.0);
    const double step = w / (n - 1);
    std::vector<QPointF> pts;
    for (std::size_t k = 0; k < parsedLines_.size(); ++k) {
        const auto &l = parsedLines_[k];
        const auto &d = *data[k];
        const std::size_t count = std::min(d.size(), std::size_t(n));
        if (count < 2)
            continue;
        const double x0 = w - double(count - 1) * step;
        pts.clear();
        auto it = d.end() - count;
        for (std::size_t i = 0; i < count; ++i, ++it)
            pts.emplace_back(x0 + double(i) * step, yOf(*it));
        if (l.fill) {
            QColor c = l.color;
            c.setAlphaF(fillAlpha_);
            root->appendChildNode(area(pts, h, c));
        }
        QColor c = l.color;
        if (!l.main)
            c.setAlphaF(0.75);
        root->appendChildNode(stroke(pts, l.main ? lineWidth_ : lineWidth_ * 0.75, feather, c));
    }
    return root;
}
