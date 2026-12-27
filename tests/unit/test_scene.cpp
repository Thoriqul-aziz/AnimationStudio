#include "app/Canvas.h"
#include <QtTest>
using namespace aas;

class TestScene : public QObject {
    Q_OBJECT
private slots:
    void interpolates() {
        Shape s;
        s.tracks[X] = {{0, {0, Interp::Linear}}, {10, {100, Interp::Linear}}};
        QCOMPARE(s.at(X, 5), 50.0);
        QCOMPARE(s.at(X, 20), 100.0);
        s.tracks[X][0].interp = Interp::EaseIn;
        QCOMPARE(s.at(X, 5), 25.0);
        s.tracks[X][0].interp = Interp::Constant;
        QCOMPARE(s.at(X, 9), 0.0);
    }
    void drawMoveUndoSaveLoad() {
        MainWindow w;
        w.show();
        auto* c = static_cast<Canvas*>(w.centralWidget());
        const auto drag = [&](QPoint a, QPoint b) {
            const QPoint p = c->view().map(a), q = c->view().map(b);
            QTest::mousePress(c, Qt::LeftButton, {}, p);
            QMouseEvent move(QEvent::MouseMove, q, c->mapToGlobal(q), Qt::NoButton, Qt::LeftButton, {});
            QCoreApplication::sendEvent(c, &move);
            QTest::mouseRelease(c, Qt::LeftButton, {}, q);
        };
        w.tool = MainWindow::Rectangle;
        drag({100, 100}, {300, 300});
        QCOMPARE(w.scene.shapes.size(), size_t(1));
        w.tool = MainWindow::Select;
        w.frame = 10;
        drag({200, 200}, {600, 200});
        const double x = w.scene.shapes[0].at(X, 10);
        QVERIFY(std::abs(x - 600) < 5);
        w.history.undo();
        QVERIFY(std::abs(w.scene.shapes[0].at(X, 10) - 200) < 5);
        w.history.redo();

        QTemporaryDir dir;
        const auto path = dir.filePath("a.animproj");
        QVERIFY(save(w.scene, path));
        const auto r = load(path);
        QVERIFY(r);
        QCOMPARE(r.value().shapes[0].at(X, 10), x);
        QImage image(1280, 720, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter p(&image);
        paint(p, r.value(), 10);
        p.end();
        QCOMPARE(image.pixelColor(600, 200), r.value().shapes[0].color);
        w.history.setClean();
    }
    void rejectsBadFile() {
        QTemporaryFile f;
        QVERIFY(f.open());
        f.write("{broken");
        f.close();
        QVERIFY(!load(f.fileName()));
    }
};
QTEST_MAIN(TestScene)
#include "test_scene.moc"
