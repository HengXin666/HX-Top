#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

#include <HxUi/HxUi.h>

#include "IconProvider.h"
#include "core/cli.h"
#include "hx_version.h"

int main(int argc, char **argv) {
    // The CLI never creates a GUI object, so it runs without a display
    if (auto code = hx::cli::tryRun(argc, argv))
        return *code;

    // Every control is our own; KDE/Breeze styles and GTK themes must not reach it
    qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("hx-top"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("HX-Top"));
    QGuiApplication::setApplicationVersion(QString::fromLatin1(hx::kVersion));
    QGuiApplication::setDesktopFileName(QString::fromLatin1(hx::kAppId));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/256x256/com.hengxin666.HXTop.png")));

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("icon"), new IconProvider);
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
        Qt::QueuedConnection);
    engine.loadFromModule("HXTop", "Main");
    return app.exec();
}
