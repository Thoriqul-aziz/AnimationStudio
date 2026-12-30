#include "app/MainWindow.h"
#include "app/Shortcuts.h"
#include "app/StoryboardDialog.h"
#include "app/WaveView.h"
#include "core/Storyboard.h"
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

// Chooses entry `index` in the next context menu.
static void onMenu(int index) {
    auto* timer = new QTimer(qApp);
    QObject::connect(timer, &QTimer::timeout, qApp, [timer, index] {
        if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
            timer->stop();
            timer->deleteLater();
            menu->setActiveAction(menu->actions()[index]);
            QTest::keyClick(menu, Qt::Key_Return);
        }
    });
    timer->start(10);
}
// One second of loud 16-bit mono sound.
static void writeWav(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    QDataStream out(&f);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4); out << quint32(36 + 16000); out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4); out << quint32(16000);
    for (int i = 0; i < 8000; ++i) out << qint16(16000);
}

class TestDialogs : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {  // Windows stores no settings without these names
        QCoreApplication::setOrganizationName("AIAnimationStudioTests");
        QCoreApplication::setApplicationName("AIAnimationStudioTests");
    }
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
    void audioTrackMenu() {
        QTemporaryDir dir;
        writeWav(dir.filePath("v.wav"));
        MainWindow w;
        w.scene.audio = {{dir.filePath("v.wav")}};
        w.refresh();
        WaveView* view = nullptr;
        for (auto* child : w.findChildren<QWidget*>())
            if (auto* found = dynamic_cast<WaveView*>(child)) view = found;
        QVERIFY(view);
        const auto open = [&](int entry) {
            onMenu(entry);
            QContextMenuEvent e(QContextMenuEvent::Mouse, {200, 10}, view->mapToGlobal(QPoint(200, 10)));
            QCoreApplication::sendEvent(view, &e);
        };
        onDialog([](QDialog* d) {
            const auto boxes = d->findChildren<QDoubleSpinBox*>();
            boxes[0]->setValue(6);    // start frame
            boxes[1]->setValue(50);   // volume
            boxes[4]->setValue(0.5);  // fade in
            d->accept();
        });
        open(0);
        QCOMPARE(w.scene.audio[0].start, 6);
        QCOMPARE(w.scene.audio[0].volume, 0.5);
        QCOMPARE(w.scene.audio[0].fadeIn, 0.5);
        open(1);
        QVERIFY(w.scene.audio.empty());
        w.history.undo();
        QCOMPARE(w.scene.audio.size(), size_t(1));
        w.history.setClean();
    }
    void lipSyncWindow() {
        QTemporaryDir dir;
        writeWav(dir.filePath("v.wav"));
        MainWindow w;
        w.scene.shapes = {Shape{}, Shape{}};
        w.selected = w.scene.group({0, 1}, 0);
        w.scene.audio = {{dir.filePath("v.wav")}};
        w.refresh();
        onDialog([](QDialog* d) { d->accept(); });  // keep the loudness method
        command(w, "Lip-sync mouth group (offline)")->trigger();
        QCOMPARE(w.scene.shapes[1].at(Opacity, 5), 1.0);   // open while there is sound
        QCOMPARE(w.scene.shapes[1].at(Opacity, 40), 0.0);  // closed after it ends
        w.history.setClean();
    }
    void storyboardCreatesScenesOnce() {
        QTemporaryDir dir;
        const auto project = dir.filePath("s.animproj");
        QVERIFY(save(Scene{}, project));
        QVERIFY(saveStoryboard(dir.path(), {"script", {Panel{"Wave"}}}));
        MainWindow w;
        QVERIFY(w.openFile(project));
        const auto run = [&](bool approve) {
            onDialog([approve](QDialog* d) {
                if (approve) d->findChild<QTableWidget*>()->item(0, 0)->setCheckState(Qt::Checked);
                d->accept();
            });
            command(w, "Storyboard")->trigger();
        };
        run(false);
        QCOMPARE(w.project().size(), size_t(1));  // nothing approved
        run(true);
        QCOMPARE(w.project().size(), size_t(2));
        run(true);
        QCOMPARE(w.project().size(), size_t(2));  // no duplicate
        QVERIFY(loadStoryboard(dir.path()).value().panels[0].approved);
        w.history.setClean();
    }
    void convertWindow() {
        MainWindow w;
        w.scene.shapes = {Shape{}};
        w.selected = 0;
        w.refresh();
        onDialog([](QDialog* dialog) {
            const auto combos = dialog->findChildren<QComboBox*>();
            combos[0]->setCurrentText("Rotation");
            combos[1]->setCurrentText("Sine wave");
            dialog->findChildren<QDoubleSpinBox*>()[0]->setValue(45);
            dialog->accept();
        });
        command(w, "Convert property")->trigger();
        QCOMPARE(w.scene.shapes[0].converters.at(Rotation).a, 45.0);
        command(w, "Bake converters to keys")->trigger();
        QVERIFY(w.scene.shapes[0].converters.empty());
        QCOMPARE(int(w.scene.shapes[0].tracks[Rotation].size()), w.scene.frames);
        w.history.setClean();
    }
    void storyboardFromAnIdea() {
        Storyboard board;
        QString sent;
        bool idea = false;
        StoryboardDialog dialog(board, [&](const QString& text, bool fromIdea) {
            sent = text;
            idea = fromIdea;
            return std::vector<Panel>{Panel{"Wake up", "", "", "The fox yawns"}};
        }, [](const Panel&) { return QString(); }, nullptr);
        onDialog([](QDialog* first) {
            first->findChild<QPlainTextEdit*>()->setPlainText("A sleepy fox");
            onDialog([](QDialog* second) { second->findChild<QSpinBox*>()->setValue(3); second->accept(); });
            first->accept();
        });
        for (auto* button : dialog.findChildren<QPushButton*>())
            if (button->text().startsWith("Suggest")) button->click();
        QVERIFY(idea);
        QVERIFY(sent.startsWith("A sleepy fox") && sent.contains("3 panels"));
        QCOMPARE(board.panels.size(), size_t(1));
        QVERIFY(board.script.contains("The fox yawns"));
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
