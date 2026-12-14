// image://icon/<theme name or absolute path>: app icons from the icon theme, drawn at the requested size
#pragma once

#include <QIcon>
#include <QQuickImageProvider>

class IconProvider : public QQuickImageProvider {
public:
    IconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}
    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requested) override {
        QSize want = requested.isValid() && !requested.isEmpty() ? requested : QSize(64, 64);
        QIcon icon = id.startsWith('/') ? QIcon(id) : QIcon::fromTheme(id);
        QPixmap pm = icon.pixmap(want);
        if (size)
            *size = pm.size();
        return pm;
    }
};
