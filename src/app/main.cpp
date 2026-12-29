#include "app/MainWindow.h"
#include "core/Log.h"
#include <QApplication>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QTimer>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setOrganizationName("AIAnimationStudio");
    app.setApplicationName("AIAnimationStudio");
    app.setApplicationVersion("0.33.0");

    const auto log = aas::log::install(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    if (!log) qWarning("%s", qUtf8Printable(log.error()));

    app.setStyle(QStyleFactory::create("Fusion"));
    QPalette p(QColor(52, 55, 61), QColor(37, 39, 44));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(role, QColor(226, 228, 232));
    p.setColor(QPalette::Base, QColor(28, 30, 34));
    p.setColor(QPalette::Highlight, QColor(72, 126, 190));
    app.setPalette(p);

    MainWindow window;
    window.show();
    if (!app.arguments().contains("--screenshot")) {
        window.offerRecovery();
        const auto file = app.arguments().value(1);
        if (file.endsWith(".animproj") && !window.isWindowModified()) window.openFile(file);
    }
    // --screenshot <file>: render once and exit (launch check).
    const auto args = app.arguments();
    const auto i = args.indexOf("--screenshot");
    if (i >= 0 && i + 1 < args.size())
        QTimer::singleShot(300, &app, [&] { app.exit(window.grab().save(args[i + 1]) ? 0 : 1); });
    return app.exec();
}
