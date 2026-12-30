#include "app/MainWindow.h"
#include "core/Log.h"
#include <QApplication>
#include <QStandardPaths>
#include <QSettings>
#include <QTimer>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setOrganizationName("AIAnimationStudio");
    app.setApplicationName("AIAnimationStudio");
    app.setApplicationVersion("0.52.0");

    const auto log = aas::log::install(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    if (!log) qWarning("%s", qUtf8Printable(log.error()));

    applyTheme(QSettings().value("theme").toString() == "light");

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
