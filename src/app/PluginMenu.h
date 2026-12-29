#pragma once
#include "app/MainWindow.h"
#include "plugins/Plugins.h"
#include <QtWidgets>

// Plugins menu: approval dialog and one entry per command of each approved plugin.
namespace pluginui {
inline QString root() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/plugins"; }
inline bool approved(const aas::plugins::Plugin& p) {
    return QSettings().value("plugins/" + p.name).toByteArray() == p.fingerprint;
}
inline void runCommand(MainWindow& w, const aas::plugins::Plugin& p, const QString& command) {
    w.stop();
    QProgressDialog progress("Running " + p.name + "…", "Cancel", 0, 0, &w);
    progress.setWindowModality(Qt::WindowModal);
    progress.show();
    const auto reply = aas::plugins::run(p, command, w.scene, [&] {
        QApplication::processEvents();
        return !progress.wasCanceled();
    });
    const bool cancelled = progress.wasCanceled();
    progress.close();
    if (cancelled) return;
    const auto next = reply ? aas::plugins::apply(p, w.scene, reply.value())
                            : aas::Result<aas::Scene>::fail(reply.error());
    if (!next) { QMessageBox::warning(&w, p.name, next.error()); return; }
    const auto before = w.scene;
    w.scene = next.value();
    w.commit(before, "Plugin: " + p.name);
}
inline void fill(MainWindow& w, QMenu* menu);
inline void manage(MainWindow& w, QMenu* menu) {
    QDir().mkpath(root());
    const auto found = aas::plugins::scan(root());
    QDialog dialog(&w);
    dialog.setWindowTitle("Plugins");
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel("Tick only plugins you trust: they run with your Windows rights."));
    auto* list = new QListWidget;
    for (const auto& p : found) {
        auto* item = new QListWidgetItem(QString("%1 %2\nAsks to: %3\nRuns: %4")
            .arg(p.name, p.version, p.permissions.join(", "), p.program.join(' ')), list);
        item->setCheckState(approved(p) ? Qt::Checked : Qt::Unchecked);
    }
    layout->addWidget(list);
    auto* open = new QPushButton("Open plugins folder");
    layout->addWidget(open);
    QObject::connect(open, &QPushButton::clicked, &dialog, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(root()));
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec()) return;
    for (int i = 0; i < found.size(); ++i) {
        if (list->item(i)->checkState() == Qt::Checked)
            QSettings().setValue("plugins/" + found[i].name, found[i].fingerprint);
        else QSettings().remove("plugins/" + found[i].name);
    }
    fill(w, menu);
}
inline void fill(MainWindow& w, QMenu* menu) {
    menu->clear();
    QObject::connect(menu->addAction("Manage plugins…"), &QAction::triggered, &w,
                     [&w, menu] { manage(w, menu); }, Qt::QueuedConnection);  // rebuilds this menu
    menu->addSeparator();
    const auto found = aas::plugins::scan(root());
    QStringList enabled;
    for (const auto& p : found) if (approved(p)) enabled << p.name;
    for (const auto& p : found) {
        const bool ready = std::all_of(p.requires_.begin(), p.requires_.end(),
            [&](const QString& name) { return enabled.contains(name); });
        if (!approved(p)) continue;
        for (const auto& [id, title] : p.commands) {
            auto* action = menu->addAction(ready ? title : title + " (needs " + p.requires_.join(", ") + ")");
            action->setEnabled(ready);
            QObject::connect(action, &QAction::triggered, &w, [&w, p, id] { runCommand(w, p, id); });
        }
    }
}
}
