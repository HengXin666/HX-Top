#include "SeriesPlot.h"

#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>
#include <algorithm>
#include <cmath>

#include "Hx.h"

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
        parsedLines_.push_back({m.value("key").toString(), m.value("color").value<QColor>(), m.value("main").toBool(),
                                m.value("fill").toBool()});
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
#undef HX_SETTER

void SeriesPlot::geometryChange(const QRectF &now, const QRectF &before) {
    QQuickItem::geometryChange(now, before);
    repaint();
}

void SeriesPlot::repaint() {
    if (isVisible() && width() > 0 && height() > 0)
        update();
}

QSGNode *SeriesPlot::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    delete old;
    const double w = width(), h = height();
    if (w <= 0 || h <= 0)
        return nullptr;
    auto *root = new QSGNode;
    if (showGrid_)
        for (int i = 1; i < 4; ++i)
            root->appendChildNode(dashes(h * i / 4, w, 3, 4, gridColor_));
    static const std::deque<double> none;
    std::vector<const std::deque<double> *> data;
    for (const auto &l : parsedLines_)
        data.push_back(hx_ ? &hx_->history(l.key) : &none);
    const int n = std::max(points_, 2);
    double top = max_;
    if (top <= 0) {
        top = 1;
        for (const auto *d : data)
            for (auto it = d->end() - std::min(d->size(), std::size_t(n)); it != d->end(); ++it)
                top = std::max(top, *it);
        top *= 1.15;
    }
    auto yOf = [&](double v) { return h - std::min(std::max(v, 0.0) / top, 1.0) * (h - 2) - 1; };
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
