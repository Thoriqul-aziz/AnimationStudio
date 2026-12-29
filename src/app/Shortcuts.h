#pragma once
#include <QtWidgets>

// Custom keyboard shortcuts for every menu and toolbar command, kept in QSettings.
namespace shortcuts {
inline QString id(const QAction* a) {
    const QString name = a->objectName().isEmpty() ? a->text() : a->objectName();
    return QString(name).remove('&').remove(QChar(0x2026)).remove('/');
}
inline QList<QAction*> commands(const QMainWindow& window) {
    QList<QAction*> out;
    const auto add = [&](const QList<QAction*>& actions) {
        for (auto* a : actions)
            if (!a->isSeparator() && !a->menu() && !a->text().isEmpty() && !out.contains(a)) out << a;
    };
    for (auto* top : window.menuBar()->actions())
        if (top->menu()) add(top->menu()->actions());
    for (auto* bar : window.findChildren<QToolBar*>()) add(bar->actions());
    return out;
}
// Call once after the menus exist: remembers defaults, then applies saved keys.
inline void load(const QMainWindow& window) {
    QSettings settings;
    for (auto* a : commands(window)) {
        a->setProperty("defaultKey", a->shortcut().toString(QKeySequence::PortableText));
        const auto key = "shortcuts/" + id(a);
        if (settings.contains(key))
            a->setShortcut(QKeySequence(settings.value(key).toString(), QKeySequence::PortableText));
    }
}
// The first key used twice, or empty.
inline QString conflict(const QList<QKeySequence>& keys) {
    QSet<QString> seen;
    for (const auto& k : keys) {
        if (k.isEmpty()) continue;
        const auto text = k.toString(QKeySequence::PortableText);
        if (seen.contains(text)) return k.toString(QKeySequence::NativeText);
        seen.insert(text);
    }
    return {};
}
inline void edit(QMainWindow& window) {
    const auto actions = commands(window);
    QDialog dialog(&window);
    dialog.setWindowTitle("Keyboard shortcuts");
    dialog.resize(460, 600);
    auto* layout = new QVBoxLayout(&dialog);
    auto* table = new QTableWidget(actions.size(), 2);
    table->setHorizontalHeaderLabels({"Command", "Shortcut"});
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 220);
    QList<QKeySequenceEdit*> editors;
    for (int i = 0; i < actions.size(); ++i) {
        auto* name = new QTableWidgetItem(id(actions[i]));
        name->setFlags(Qt::ItemIsEnabled);
        table->setItem(i, 0, name);
        editors << new QKeySequenceEdit(actions[i]->shortcut());
        table->setCellWidget(i, 1, editors.last());
    }
    layout->addWidget(table);
    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults);
    layout->addWidget(buttons);
    QObject::connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dialog, [&] {
        for (int i = 0; i < actions.size(); ++i)
            editors[i]->setKeySequence(QKeySequence(actions[i]->property("defaultKey").toString(),
                                                    QKeySequence::PortableText));
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QList<QKeySequence> keys;
        for (auto* e : editors) keys << e->keySequence();
        if (const auto twice = conflict(keys); !twice.isEmpty())
            QMessageBox::warning(&dialog, "Shortcuts", twice + " is used twice.");
        else dialog.accept();
    });
    if (!dialog.exec()) return;
    QSettings settings;
    for (int i = 0; i < actions.size(); ++i) {
        const auto key = editors[i]->keySequence();
        if (key != actions[i]->shortcut()) actions[i]->setShortcut(key);  // keeps alternate keys
        const auto text = key.toString(QKeySequence::PortableText);
        if (text == actions[i]->property("defaultKey").toString()) settings.remove("shortcuts/" + id(actions[i]));
        else settings.setValue("shortcuts/" + id(actions[i]), text);
    }
}
}
