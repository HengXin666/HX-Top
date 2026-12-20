// Line chart over the last `points` samples of Hx history, built as scene-graph triangles on each tick while
// visible: no JavaScript, no raster and no texture upload per second, so a dozen live charts stay cheap. Lines
// get a one-device-pixel alpha edge instead of multisampling. plotLines: [{key, color, main, fill}];
// marks: [{v, color}] dashed level lines. With `axes` it also lays out y ticks in the main line's unit (cores,
// bytes, bytes/s, ...) and x ticks from the sample times; sampleAt(x) is the hover readout. Chart.qml maps theme
// series names to colours, draws the labels and the tooltip, and is what pages use
#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <deque>
#include <vector>

class Hx;

class SeriesPlot : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QObject *source READ source WRITE setSource NOTIFY changed)
    Q_PROPERTY(QVariantList plotLines MEMBER lines_ WRITE setLines NOTIFY changed)
    Q_PROPERTY(QVariantList marks MEMBER marks_ WRITE setMarks NOTIFY changed)
    Q_PROPERTY(qreal max MEMBER max_ WRITE setMax NOTIFY changed)
    Q_PROPERTY(bool showGrid MEMBER showGrid_ WRITE setShowGrid NOTIFY changed)
    Q_PROPERTY(qreal lineWidth MEMBER lineWidth_ WRITE setLineWidth NOTIFY changed)
    Q_PROPERTY(int points MEMBER points_ WRITE setPoints NOTIFY changed)
    Q_PROPERTY(QColor gridColor MEMBER gridColor_ WRITE setGridColor NOTIFY changed)
    Q_PROPERTY(qreal fillAlpha MEMBER fillAlpha_ WRITE setFillAlpha NOTIFY changed)
    Q_PROPERTY(bool axes MEMBER axes_ WRITE setAxes NOTIFY changed)
    // [{y, label}] in plot coordinates, bottom (0) first; [{x, label}] newest ("现在") first
    // separate signals: Chart.qml sizes its left gutter from the y labels, which moves this item and changes only
    // the x ticks; one shared signal fed that back into the gutter binding (a binding loop)
    Q_PROPERTY(QVariantList yTicks READ yTicks NOTIFY yTicksChanged)
    Q_PROPERTY(QVariantList xTicks READ xTicks NOTIFY xTicksChanged)
    // bumps on every repaint, so a hover readout bound to it follows new samples
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    explicit SeriesPlot(QQuickItem *parent = nullptr);

    QObject *source() const;
    void setSource(QObject *s);
    void setLines(const QVariantList &v);
    void setMarks(const QVariantList &v);
    void setMax(qreal v);
    void setShowGrid(bool v);
    void setLineWidth(qreal v);
    void setPoints(int v);
    void setGridColor(const QColor &c);
    void setFillAlpha(qreal v);
    void setAxes(bool v);
    QVariantList yTicks() const { return yTicks_; }
    QVariantList xTicks() const { return xTicks_; }
    int revision() const { return revision_; }

    // the sample nearest x: {x, title (clock time and how long ago), rows: [{name, color, value, y}]}; empty
    // when there is no sample yet. Pass `revision` so a QML binding re-reads it on every new sample
    Q_INVOKABLE QVariantMap sampleAt(qreal x, int revision = 0) const;

signals:
    void changed();
    void yTicksChanged();
    void xTicksChanged();
    void revisionChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;

private:
    struct Line {
        QString key, name;
        QColor color;
        bool main = false, fill = false;
    };
    struct Mark {
        double v = 0;
        QColor color;
    };
    void repaint();
    // the scale top and the tick lists for the current data (GUI thread)
    void layout();
    std::vector<const std::deque<double> *> series() const;
    double yOf(double v) const;

    QPointer<Hx> hx_;
    QMetaObject::Connection tick_;
    QVariantList lines_, marks_;
    std::vector<Line> parsedLines_;
    std::vector<Mark> parsedMarks_;
    qreal max_ = 100, lineWidth_ = 2, fillAlpha_ = 0.14;
    bool showGrid_ = true, axes_ = false;
    int points_ = 85, revision_ = 0;
    double top_ = 100;
    QVariantList yTicks_, xTicks_;
    std::vector<double> gridYs_;
    QColor gridColor_;
};
