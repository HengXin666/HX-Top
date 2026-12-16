// Line chart over the last `points` samples of Hx history, built as scene-graph triangles on each tick while
// visible: no JavaScript, no raster and no texture upload per second, so a dozen live charts stay cheap. Lines
// get a one-device-pixel alpha edge instead of multisampling. plotLines: [{key, color, main, fill}];
// marks: [{v, color}] dashed level lines. Chart.qml maps theme series names to colours and is what pages use
#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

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

signals:
    void changed();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;

private:
    struct Line {
        QString key;
        QColor color;
        bool main = false, fill = false;
    };
    struct Mark {
        double v = 0;
        QColor color;
    };
    void repaint();

    QPointer<Hx> hx_;
    QMetaObject::Connection tick_;
    QVariantList lines_, marks_;
    std::vector<Line> parsedLines_;
    std::vector<Mark> parsedMarks_;
    qreal max_ = 100, lineWidth_ = 2, fillAlpha_ = 0.14;
    bool showGrid_ = true;
    int points_ = 85;
    QColor gridColor_;
};
