#include "app/MainWindow.h"
#include "app/Shortcuts.h"
#include <QtTest>
using namespace aas;

// Runs `act` on the next modal dialog that opens.
static void onDialog(std::function<void(QDialog*)> act) {
    auto* timer = new QTimer(qApp);
    QObject::connect(timer, &QTimer::timeout, qApp, [timer, act] {
        if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            timer->stop();
            timer->deleteLater();
            act(d);
        }
    });
    timer->start(10);
}
static QAction* command(MainWindow& w, const QString& id) {
    for (auto* a : shortcuts::commands(w))
        if (shortcuts::id(a) == id) return a;
    return nullptr;
}

class TestDialogs : public QObject {
    Q_OBJECT
private slots:
    void sceneSettingsAndPreferences() {
        MainWindow w;
        onDialog([](QDialog* d) { d->findChildren<QSpinBox*>()[0]->setValue(640); d->accept(); });
        command(w, "Scene settings")->trigger();
        QCOMPARE(w.scene.width, 640);
        onDialog([](QDialog* d) { d->findChild<QComboBox*>()->setCurrentIndex(1); d->accept(); });
        command(w, "Preferences")->trigger();
        QVERIFY(QApplication::palette().color(QPalette::Window).lightness() > 200);
        QSettings().clear();
        applyTheme(false);
        w.history.setClean();
    }
    void layerCommands() {
        MainWindow w;
        w.scene.shapes = {Shape{}};
        w.selected = 0;
        w.refresh();
        onDialog([](QDialog* d) { d->findChild<QLineEdit*>()->setText("Arm"); d->accept(); });
        command(w, "Rename layer")->trigger();
        QCOMPARE(w.scene.shapes[0].name, QString("Arm"));
        onDialog([](QDialog* d) { d->findChild<QComboBox*>()->setCurrentText("Screen"); d->accept(); });
        command(w, "Blend mode")->trigger();
        QCOMPARE(w.scene.shapes[0].blend, Blend::Screen);
        onDialog([](QDialog* d) { d->reject(); });  // cancel changes nothing
        command(w, "Rename layer")->trigger();
        QCOMPARE(w.history.count(), 2);
        onDialog([](QDialog* d) { d->findChild<QLineEdit*>()->setText("Leg"); d->accept(); });
        auto* list = w.findChildren<QListWidget*>().first();
        for (auto* other : w.findChildren<QListWidget*>())
            if (other->count() && other->item(0)->text().startsWith("Arm")) list = other;
        emit list->itemDoubleClicked(list->item(0));
        QTRY_COMPARE(w.scene.shapes[0].name, QString("Leg"));
        w.history.setClean();
    }
    void textDialog() {
        MainWindow w;
        Shape s;
        onDialog([](QDialog* d) {
            d->findChild<QPlainTextEdit*>()->setPlainText("Hi");
            d->findChild<QSpinBox*>()->setValue(40);
            d->accept();
        });
        QVERIFY(w.askText(s));
        QCOMPARE(s.text, QString("Hi"));
        QCOMPARE(s.textSize, 40);
        onDialog([](QDialog* d) { d->accept(); });  // empty words are refused
        Shape empty;
        QVERIFY(!w.askText(empty));
    }
    void unchangedShortcutsKeepAlternateKeys() {
        MainWindow w;
        auto* redo = command(w, "Redo");
        const QList<QKeySequence> both{QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")};
        redo->setShortcuts(both);
        redo->setProperty("defaultKey", both[0].toString(QKeySequence::PortableText));
        onDialog([](QDialog* d) { d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click(); });
        shortcuts::edit(w);
        QCOMPARE(redo->shortcuts(), both);
    }
};
QTEST_MAIN(TestDialogs)
#include "test_dialogs.moc"
