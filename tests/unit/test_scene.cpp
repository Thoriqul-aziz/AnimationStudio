#include "app/Canvas.h"
#include "app/Shortcuts.h"
#include "plugins/Plugins.h"
#include "ai/GoogleImage.h"
#include "core/Svg.h"
#include "core/Characters.h"
#include "core/Storyboard.h"
#include "core/LipSync.h"
#include <QTcpServer>
#include <QTcpSocket>
#include "core/Wav.h"
#include "core/Video.h"
#include "core/Movie.h"
#include "app/CurveEditor.h"
#include "app/WaveView.h"
#include "app/TrackView.h"
#include <QtTest>
#include <QtWidgets>
using namespace aas;

class TestScene : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {  // Windows stores no settings without these names
        QCoreApplication::setOrganizationName("AIAnimationStudioTests");
        QCoreApplication::setApplicationName("AIAnimationStudioTests");
    }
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
    void pencilStrokeSurvivesSave() {
        MainWindow w;
        w.show();
        auto* c = static_cast<Canvas*>(w.centralWidget());
        w.tool = MainWindow::Pencil;
        const QPoint a = c->view().map(QPoint(100, 100)), b = c->view().map(QPoint(400, 100));
        QTest::mousePress(c, Qt::LeftButton, {}, a);
        QMouseEvent move(QEvent::MouseMove, b, c->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, {});
        QCoreApplication::sendEvent(c, &move);
        QTest::mouseRelease(c, Qt::LeftButton, {}, b);
        QCOMPARE(w.scene.shapes.size(), size_t(1));
        QTemporaryDir dir;
        QVERIFY(save(w.scene, dir.filePath("s.animproj")));
        const auto r = load(dir.filePath("s.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().shapes[0].stroke.size(), 2);
        w.history.setClean();
    }
    void propertyFieldAndPlayback() {
        MainWindow w;
        w.show();
        w.scene.shapes.push_back({});
        w.selected = 0;
        w.refresh();
        w.findChildren<QDoubleSpinBox*>().first()->setValue(50);
        QCOMPARE(w.scene.shapes[0].at(X, 0), 50.0);
        for (auto* button : w.findChildren<QPushButton*>())
            if (button->text() == "Play / Stop") button->click();
        QTRY_VERIFY(w.frame > 2);
        w.stop();
        w.history.setClean();
    }
    void exportsFrames() {
        Scene s;
        s.width = s.height = 16;
        s.frames = 3;
        QTemporaryDir dir;
        QCOMPARE(exportPng(s, dir.path()).value(), 3);
        QCOMPARE(QDir(dir.path()).entryList({"frame_*.png"}).size(), 3);
        QCOMPARE(exportPng(s, dir.path(), [](int) { return false; }).value(), 1);
        QVERIFY(!exportPng(s, dir.filePath("missing")));
    }
    void bezierAndColorKeys() {
        Scene sc;
        Shape s;
        s.color = Qt::black;
        s.tracks[X] = {{0, {0, Interp::Bezier, {0.5, 0, 0.5, 1}}}, {10, {100, Interp::Linear}}};
        s.rgb[0] = {{0, {0, Interp::Linear}}, {10, {200, Interp::Linear}}};
        QVERIFY(std::abs(s.at(X, 5) - 50) < 0.01);
        QVERIFY(s.at(X, 2) < 20);
        QCOMPARE(s.colorAt(5).red(), 100);
        sc.shapes.push_back(s);
        QTemporaryDir dir;
        QVERIFY(save(sc, dir.filePath("b.animproj")));
        const auto r = load(dir.filePath("b.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().shapes[0].at(X, 2), s.at(X, 2));
        QCOMPARE(r.value().shapes[0].colorAt(5), s.colorAt(5));
    }
    void timelineDragsKeys() {
        MainWindow w;
        w.show();
        Shape s;
        s.tracks[X] = {{0, {0, Interp::Linear}}, {10, {100, Interp::Linear}}};
        w.scene.shapes.push_back(s);
        w.refresh();
        TrackView* v = nullptr;  // by type: the window has more than one scroll area
        for (auto* child : w.findChildren<QWidget*>())
            if (auto* found = dynamic_cast<TrackView*>(child)) v = found;
        QVERIFY(v);
        const auto drag = [&](int a, int b) {
            const QPoint p(v->xOf(a), 10), q(v->xOf(b), 10);
            QTest::mousePress(v, Qt::LeftButton, {}, p);
            QMouseEvent move(QEvent::MouseMove, q, v->mapToGlobal(q), Qt::NoButton, Qt::LeftButton, {});
            QCoreApplication::sendEvent(v, &move);
            QTest::mouseRelease(v, Qt::LeftButton, {}, q);
        };
        drag(10, 20);
        QCOMPARE(w.scene.shapes[0].keyFrames(), (std::set<int>{0, 20}));
        QCOMPARE(w.selected, 0);
        drag(20, 0);  // occupied: nothing may be lost
        QCOMPARE(w.scene.shapes[0].keyFrames(), (std::set<int>{0, 20}));
        w.history.undo();
        QCOMPARE(w.scene.shapes[0].keyFrames(), (std::set<int>{0, 10}));
        w.history.setClean();
    }
    void groups() {
        Scene sc;
        for (int x : {100, 300}) {
            Shape s;
            s.tracks[X] = {{0, {double(x), Interp::Linear}}};
            sc.shapes.push_back(s);
        }
        const auto before = sc.bounds(0, 0);
        const int g = sc.group({0, 1}, 0);
        QCOMPARE(g, 2);
        QCOMPARE(sc.bounds(0, 0), before);  // grouping changes nothing visible
        sc.shapes[g].tracks[X] = {{0, {50, Interp::Linear}}};
        QCOMPARE(sc.bounds(0, 0), before.translated(50, 0));
        QVERIFY(!sc.ungroup(g));
        QTemporaryDir dir;
        QVERIFY(save(sc, dir.filePath("g.animproj")));
        const auto r = load(dir.filePath("g.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().bounds(g, 0), sc.bounds(g, 0));
        Scene flat = sc;
        flat.shapes[g].tracks[X].clear();
        QVERIFY(flat.ungroup(g));
        QCOMPARE(flat.bounds(0, 0), before);
        sc.remove(g);
        QVERIFY(sc.shapes.empty());
    }
    void penDrawEditSave() {
        MainWindow w;
        w.show();
        auto* c = static_cast<Canvas*>(w.centralWidget());
        const auto at = [&](int x, int y) { return c->view().map(QPoint(x, y)); };
        w.tool = MainWindow::Pen;
        QTest::mouseClick(c, Qt::LeftButton, {}, at(200, 200));
        QTest::mouseClick(c, Qt::LeftButton, {}, at(600, 200));
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(w.scene.shapes.size(), size_t(1));
        w.tool = MainWindow::Select;
        const QPoint from = at(600, 200), to = at(600, 400);
        QTest::mousePress(c, Qt::LeftButton, {}, from);
        QMouseEvent move(QEvent::MouseMove, to, c->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
        QCoreApplication::sendEvent(c, &move);
        QTest::mouseRelease(c, Qt::LeftButton, {}, to);
        Shape s = w.scene.shapes[0];
        QVERIFY(std::abs(s.nodes[1].p.y() - s.nodes[0].p.y() - 200) < 5);
        const QPointF middle = s.path().pointAtPercent(0.5);
        QVERIFY(s.insertNode(middle, 2));
        QCOMPARE(s.nodes.size(), size_t(3));
        QVERIFY(QLineF(s.nodes[1].p, middle).length() < 3);
        QTemporaryDir dir;
        QVERIFY(save(w.scene, dir.filePath("p.animproj")));
        const auto r = load(dir.filePath("p.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().shapes[0].path(), w.scene.shapes[0].path());
        w.history.setClean();
    }
    void curveEditorDrags() {
        MainWindow w;
        Shape s;
        s.tracks[X] = {{0, {0, Interp::Bezier}}, {20, {100, Interp::Linear}}};
        w.scene.shapes.push_back(s);
        w.selected = 0;
        w.refresh();
        CurveEditor c(w);
        c.resize(600, 200);
        const auto drag = [&](QPointF from, QPointF to) {
            const auto send = [&](QEvent::Type type, QPointF p, Qt::MouseButtons held) {
                QMouseEvent e(type, p, p, Qt::LeftButton, held, {});
                QCoreApplication::sendEvent(&c, &e);
            };
            send(QEvent::MouseButtonPress, from, Qt::LeftButton);
            send(QEvent::MouseMove, to, Qt::LeftButton);
            send(QEvent::MouseButtonRelease, to, Qt::NoButton);
        };
        const QPointF h = c.handle(0, 1);
        drag(h, h + QPointF(0, -30));
        QVERIFY(w.scene.shapes[0].tracks[X][0].handles[1] > 0.1);
        const QPointF k = c.toScreen(20, 100);
        drag(k, k + QPointF(0, 30));
        QVERIFY(w.scene.shapes[0].tracks[X][20].value < 100);
        w.history.undo();
        QCOMPARE(w.scene.shapes[0].tracks[X][20].value, 100.0);
        w.history.setClean();
    }
    void bonesFkIkAttach() {
        MainWindow w;
        w.show();
        auto* c = static_cast<Canvas*>(w.centralWidget());
        const auto drag = [&](QPointF a, QPointF b) {
            const QPoint p = c->view().map(a).toPoint(), q = c->view().map(b).toPoint();
            QTest::mousePress(c, Qt::LeftButton, {}, p);
            QMouseEvent move(QEvent::MouseMove, q, c->mapToGlobal(q), Qt::NoButton, Qt::LeftButton, {});
            QCoreApplication::sendEvent(c, &move);
            QTest::mouseRelease(c, Qt::LeftButton, {}, q);
        };
        w.tool = MainWindow::Bone;
        drag({200, 300}, {400, 300});
        drag({400, 300}, {600, 300});
        QCOMPARE(w.scene.shapes.size(), size_t(2));
        QCOMPARE(w.scene.parentIndex(1), 0);
        const QPointF rest = w.scene.shapes[1].pivot + w.scene.shapes[1].tip;
        Shape art;
        art.tracks[X] = {{0, {rest.x(), Interp::Linear}}};
        art.tracks[Y] = {{0, {rest.y(), Interp::Linear}}};
        w.scene.shapes.insert(w.scene.shapes.begin(), art);  // drawn below the bones
        QVERIFY(w.scene.attach(0, 2, 0));
        const auto tip = [&] { return w.scene.world(2, w.frame).map(w.scene.shapes[2].pivot + w.scene.shapes[2].tip); };
        const auto [r1, r2] = w.scene.ik(2, {400, 450}, 0);
        Scene posed = w.scene;
        posed.shapes[1].tracks[Rotation][0] = {r1, Interp::Linear};
        posed.shapes[2].tracks[Rotation][0] = {r2, Interp::Linear};
        const QPointF reached = posed.world(2, 0).map(posed.shapes[2].pivot + posed.shapes[2].tip);
        QVERIFY(QLineF(reached, {400, 450}).length() < 0.01);
        QVERIFY(QLineF(posed.world(0, 0).map(QPointF(0, 0)), reached).length() < 0.01);
        w.tool = MainWindow::Select;
        w.frame = 10;
        drag({300, 300}, {200, 400});  // FK: turn the root a quarter turn
        QVERIFY(QLineF(tip(), {200, 700}).length() < 5);
        QTemporaryDir dir;
        QVERIFY(save(w.scene, dir.filePath("r.animproj")));
        const auto r = load(dir.filePath("r.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().world(2, 10), w.scene.world(2, 10));
        w.scene.remove(1);  // root bone: child bone goes, artwork stays
        QCOMPARE(w.scene.shapes.size(), size_t(1));
        w.history.setClean();
    }
    void jointLimits() {
        Scene sc;
        Shape upper, lower;
        upper.bone = lower.bone = true;
        upper.id = 1;
        upper.tip = {100, 0};
        lower.id = 2;
        lower.parent = 1;
        lower.pivot = {100, 0};
        lower.tip = {100, 0};
        sc.shapes = {upper, lower};
        const auto reach = [&](QPointF target) {
            Scene posed = sc;
            const auto [r1, r2] = sc.ik(1, target, 0);
            posed.shapes[0].tracks[Rotation][0] = {r1, Interp::Linear};
            posed.shapes[1].tracks[Rotation][0] = {r2, Interp::Linear};
            return std::pair(r2, posed.world(1, 0).map(QPointF(200, 0)));
        };
        for (const auto& [lo, hi] : {std::pair(0.0, 150.0), std::pair(-150.0, 0.0)}) {
            sc.shapes[1].limited = true;
            sc.shapes[1].minAngle = lo;
            sc.shapes[1].maxAngle = hi;
            const auto [elbow, tip] = reach({100, 100});
            QVERIFY(elbow >= lo && elbow <= hi);
            QVERIFY(QLineF(tip, {100, 100}).length() < 0.01);
        }
        sc.shapes[1].tracks[Rotation][0] = {90, Interp::Linear};
        QCOMPARE(sc.shapes[1].at(Rotation, 0), 0.0);  // held at the limit
        QTemporaryDir dir;
        QVERIFY(save(sc, dir.filePath("l.animproj")));
        const auto r = load(dir.filePath("l.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().shapes[1].at(Rotation, 0), 0.0);
    }
    void svgImportExport() {
        QTemporaryDir dir;
        const auto write = [&](const char* name, const QByteArray& text) {
            QFile f(dir.filePath(name));
            if (f.open(QIODevice::WriteOnly)) f.write(text);
            return f.fileName();
        };
        const auto r = importSvg(write("in.svg",
            "<svg><g transform='translate(10,20)' fill='#ff0000'>"
            "<rect width='40' height='20'/><path d='m100 100 h50 v50 h-50 z'/></g><text>hi</text></svg>"));
        QVERIFY(r);
        QCOMPARE(r.value().shapes.size(), size_t(2));
        QCOMPARE(r.value().shapes[0].color, QColor(Qt::red));
        QCOMPARE(r.value().shapes[0].at(X, 0), 30.0);
        QCOMPARE(r.value().shapes[1].nodes.size(), size_t(4));
        QCOMPARE(r.value().shapes[1].at(Y, 0), 145.0);
        QVERIFY(r.value().warnings.join(' ').contains("text"));
        Scene sc;
        sc.shapes = r.value().shapes;
        QVERIFY(exportSvg(sc, 0, dir.filePath("out.svg")));
        const auto again = importSvg(dir.filePath("out.svg"));
        QVERIFY(again);
        QCOMPARE(again.value().shapes.size(), size_t(2));
        QCOMPARE(again.value().shapes[1].at(X, 0), sc.shapes[1].at(X, 0));
        QVERIFY(!importSvg(write("bad.svg", "<svg><rect")));
    }
    void masks() {
        Scene sc;
        sc.width = sc.height = 100;
        Shape art, hole;
        art.color = Qt::red;
        art.size = {80, 80};
        hole.size = {20, 20};
        art.pivot = hole.pivot = {0, 0};
        for (Shape* s : {&art, &hole}) {
            s->tracks[X] = {{0, {50, Interp::Linear}}};
            s->tracks[Y] = {{0, {50, Interp::Linear}}};
        }
        sc.shapes = {art, hole};
        sc.group({0, 1}, 0);
        sc.shapes[1].mask = true;
        const auto pixel = [](const Scene& scene, int x) {
            QImage image(100, 100, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter p(&image);
            paint(p, scene, 0);
            p.end();
            return image.pixelColor(x, 50);
        };
        QCOMPARE(pixel(sc, 50), QColor(Qt::red));
        QCOMPARE(pixel(sc, 20), QColor(Qt::white));
        QTemporaryDir dir;
        QVERIFY(save(sc, dir.filePath("m.animproj")));
        const auto r = load(dir.filePath("m.animproj"));
        QVERIFY(r);
        QCOMPARE(pixel(r.value(), 20), QColor(Qt::white));
        QVERIFY(exportSvg(sc, 0, dir.filePath("m.svg")));
        QFile svg(dir.filePath("m.svg"));
        QVERIFY(svg.open(QIODevice::ReadOnly));
        QVERIFY(svg.readAll().contains("clip-path"));
        QVERIFY(sc.ungroup(2));
        QCOMPARE(pixel(sc, 20), QColor(Qt::red));  // ungrouped mask is inert
    }
    void duplicateCopyPaste() {
        MainWindow w;
        Shape a, b;
        a.name = "A";
        a.tracks[X] = {{0, {10, Interp::Linear}}};
        b.tracks[X] = {{0, {90, Interp::Linear}}};
        w.scene.shapes = {a, b};
        w.selected = w.scene.group({0, 1}, 0);
        w.refresh();
        w.duplicate();
        QCOMPARE(w.scene.shapes.size(), size_t(6));
        QCOMPARE(w.selected, 5);
        QCOMPARE(w.scene.subtree(5), (std::vector<int>{3, 4, 5}));
        QCOMPARE(w.scene.subtree(2), (std::vector<int>{0, 1, 2}));
        QCOMPARE(w.scene.bounds(5, 0), w.scene.bounds(2, 0));
        w.copy();
        w.cut();
        QCOMPARE(w.scene.shapes.size(), size_t(3));
        w.paste();
        w.paste();
        QCOMPARE(w.scene.shapes.size(), size_t(9));
        QCOMPARE(w.scene.subtree(8), (std::vector<int>{6, 7, 8}));
        QTemporaryDir dir;
        QVERIFY(save(w.scene, dir.filePath("d.animproj")));
        QVERIFY(load(dir.filePath("d.animproj")));  // ids stay unique
        w.history.undo();
        QCOMPARE(w.scene.shapes.size(), size_t(6));
        w.history.setClean();
    }
    void multipleScenes() {
        MainWindow w;
        const auto click = [&](const QString& text) {
            for (auto* b : w.findChildren<QPushButton*>())
                if (b->text() == text) b->click();
        };
        const auto edit = [&](int frames) {
            const auto before = w.scene;
            w.scene.frames = frames;
            w.commit(before, "Length");
        };
        edit(10);
        click("Add scene");
        QCOMPARE(w.current, 1);
        edit(20);
        w.switchTo(0);
        QCOMPARE(w.scene.frames, 10);
        w.history.undo();  // returns to the scene that was edited
        QCOMPARE(w.current, 1);
        QCOMPARE(w.scene.frames, 48);
        w.history.redo();
        QTemporaryDir dir;
        const auto path = dir.filePath("two.animproj");
        QVERIFY(saveProject(w.project(), path));
        QVERIFY(w.openFile(path));
        QCOMPARE(w.project().size(), size_t(2));
        QCOMPARE(w.project()[1].frames, 20);
        click("Delete scene");
        QCOMPARE(w.project().size(), size_t(1));
        w.history.undo();
        QCOMPARE(w.project()[0].frames, 10);
        QFile old(dir.filePath("old.animproj"));
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("{\"version\":1,\"width\":10,\"height\":10,\"fps\":24,\"frames\":5,\"shapes\":[]}");
        old.close();
        QCOMPARE(load(old.fileName()).value().frames, 5);
        w.history.setClean();
    }
    void filters() {
        Scene sc;
        sc.width = sc.height = 100;
        Shape s;
        s.size = {40, 40};
        s.color = Qt::red;
        s.tracks[X] = s.tracks[Y] = {{0, {50, Interp::Linear}}};
        sc.shapes = {s};
        const auto pixel = [&](int x) {
            QImage image(100, 100, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter p(&image);
            paint(p, sc, 0);
            p.end();
            return image.pixelColor(x, x);
        };
        QCOMPARE(pixel(73), QColor(Qt::white));
        sc.shapes[0].tracks[Shadow] = {{0, {1, Interp::Linear}}};
        QVERIFY(pixel(73).green() < 200);  // shadow below and right
        QCOMPARE(pixel(50), QColor(Qt::red));
        sc.shapes[0].tracks[Shadow].clear();
        sc.shapes[0].tracks[Blur] = {{0, {12, Interp::Linear}}};
        QVERIFY(pixel(72).green() < 255);  // soft edge spills outward
        QVERIFY(pixel(32).green() > 0);
        QTemporaryDir dir;
        QVERIFY(save(sc, dir.filePath("f.animproj")));
        QCOMPARE(load(dir.filePath("f.animproj")).value().shapes[0].at(Blur, 0), 12.0);
    }
    void skinning() {
        Scene sc;
        Shape art, upper, lower;
        art.nodes = {{{0, -10}, {}, {}}, {{200, -10}, {}, {}}, {{200, 10}, {}, {}}, {{0, 10}, {}, {}}};
        art.closed = true;
        upper.bone = lower.bone = true;
        upper.id = 1;
        upper.tip = lower.tip = {100, 0};
        lower.id = 2;
        lower.parent = 1;
        lower.pivot = {100, 0};
        sc.shapes = {art, upper, lower};
        QVERIFY(sc.bind(0, {1, 2}, 0));
        sc.shapes[2].tracks[Rotation][0] = {90, Interp::Linear};
        const auto path = sc.canvasPath(0, 0);
        QVERIFY(QLineF(path.elementAt(0), QPointF(0, -10)).length() < 0.1);   // stays with upper
        QVERIFY(QLineF(path.elementAt(3 * 1), QPointF(110, 100)).length() < 0.5);  // follows lower
        QTemporaryDir dir;
        QVERIFY(save(sc, dir.filePath("s.animproj")));
        const auto r = load(dir.filePath("s.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().canvasPath(0, 0), path);
        QVERIFY(!sc.bind(0, {2}, 0));  // posed bone
        sc.remove(1);
        QVERIFY(!sc.skinned(0));
    }
    void wavAudio() {
        QTemporaryDir dir;
        QByteArray wav;
        QDataStream out(&wav, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("RIFF", 4); out << quint32(36 + 16000); out.writeRawData("WAVEfmt ", 8);
        out << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(16000)
            << quint16(2) << quint16(16);
        out.writeRawData("data", 4); out << quint32(16000);
        for (int i = 0; i < 8000; ++i) out << qint16(i < 4000 ? 0 : -16384);
        QFile f(dir.filePath("v.wav"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(wav);
        f.close();
        const auto r = readWav(f.fileName());
        QVERIFY(r);
        QCOMPARE(r.value().seconds, 1.0);
        QCOMPARE(r.value().peaks[10], 0.f);
        QCOMPARE(r.value().peaks[150], 0.5f);
        Scene sc;
        sc.audio = {{f.fileName()}};
        const auto project = dir.filePath("a.animproj");
        QVERIFY(save(sc, project));
        QFile saved(project);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(saved.readAll().contains("\"v.wav\""));  // stored relative
        QCOMPARE(load(project).value().audio[0].path, f.fileName());
        QVERIFY(!readWav(project));
    }
    void playbackWithAudioLoops() {
        MainWindow w;
        w.scene.frames = 24;
        w.scene.audio = {{"missing.wav"}};  // a bad file must not freeze the animation
        w.refresh();
        for (auto* button : w.findChildren<QPushButton*>())
            if (button->text() == "Play / Stop") button->click();
        QTRY_VERIFY(w.frame > 16);
        QTRY_VERIFY(w.frame < 8);  // wide windows: polling can miss single frames
        QVERIFY(w.playing());
        w.stop();
        QVERIFY(!w.playing());
    }
    void mp4Export() {
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        const auto ffprobe = QStandardPaths::findExecutable("ffprobe");
        if (ffmpeg.isEmpty() || ffprobe.isEmpty()) QSKIP("FFmpeg not installed");
        QTemporaryDir dir;
        const auto wav = dir.filePath("tone.wav"), out = dir.filePath("out 100%.mp4");
        QCOMPARE(QProcess::execute(ffmpeg, {"-loglevel", "error", "-f", "lavfi", "-i", "sine=duration=3", wav}), 0);
        Scene sc;
        sc.width = 65;  // odd sizes must still encode
        sc.height = 48;
        sc.frames = 24;
        sc.audio = {{wav}};
        const auto r = encodeVideo(sc, ffmpeg, out);
        QVERIFY2(r, qPrintable(r ? QString() : r.error()));
        QProcess probe;
        probe.start(ffprobe, {"-v", "error", "-show_entries", "stream=codec_name:format=duration", "-of", "csv=p=0", out});
        QVERIFY(probe.waitForFinished());
        const auto info = QString::fromUtf8(probe.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(info.size(), 3);
        QCOMPARE(info[0].trimmed(), QString("h264"));
        QCOMPARE(info[1].trimmed(), QString("aac"));
        QVERIFY(std::abs(info[2].toDouble() - 1.0) < 0.1);  // long audio is cut
        const qint64 size = QFileInfo(out).size();
        QVERIFY(!encodeVideo(sc, ffmpeg, out, [](int) { return false; }));
        QCOMPARE(QFileInfo(out).size(), size);  // cancel keeps the old video
        sc.audio = {{dir.filePath("gone.wav")}};
        QVERIFY(!encodeVideo(sc, ffmpeg, out));
    }
    void audioStartAndVolume() {
        MainWindow window;
        window.scene.audio = {{"x.wav"}};
        WaveView view(window);
        view.resize(TrackView::kLabel + 16 + 470, 32);  // 10 px per frame
        const auto send = [&](QEvent::Type type, double x) {
            QMouseEvent e(type, {x, 16}, {x, 16}, Qt::LeftButton, Qt::LeftButton, {});
            QCoreApplication::sendEvent(&view, &e);
        };
        send(QEvent::MouseButtonPress, 200);
        send(QEvent::MouseMove, 320);
        send(QEvent::MouseButtonRelease, 320);
        QCOMPARE(window.scene.audio[0].start, 12);
        window.history.undo();
        QCOMPARE(window.scene.audio[0].start, 0);
        window.history.setClean();

        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg not installed");
        QTemporaryDir dir;
        const auto wav = dir.filePath("tone.wav"), mp4 = dir.filePath("o.mp4"), back = dir.filePath("b.wav");
        QCOMPARE(QProcess::execute(ffmpeg, {"-loglevel", "error", "-f", "lavfi", "-i", "sine=duration=1", wav}), 0);
        Scene sc;
        sc.width = sc.height = 32;
        sc.frames = 24;
        sc.audio = {{wav}};
        sc.audio[0].start = 12;
        sc.audio[0].volume = 0.5;
        QVERIFY(encodeVideo(sc, ffmpeg, mp4));
        QCOMPARE(QProcess::execute(ffmpeg, {"-loglevel", "error", "-i", mp4, back}), 0);
        const auto r = readWav(back);
        QVERIFY(r);
        QVERIFY(r.value().peaks[40] < 0.01f);  // silent before frame 12
        QVERIFY(r.value().peaks[150] > 0.04f && r.value().peaks[150] < 0.09f);  // half of 1/8
        QVERIFY(save(sc, dir.filePath("v.animproj")));
        const auto loaded = load(dir.filePath("v.animproj"));
        QCOMPARE(loaded.value().audio[0].start, 12);
        QCOMPARE(loaded.value().audio[0].volume, 0.5);
    }
    void twoTracksMixAndOldFilesOpen() {
        QTemporaryDir dir;
        QFile old(dir.filePath("old.animproj"));
        QVERIFY(old.open(QIODevice::WriteOnly));
        old.write("{\"version\":13,\"scenes\":[{\"width\":8,\"height\":8,\"fps\":24,\"frames\":2,"
                  "\"audio\":\"a.wav\",\"audioStart\":3,\"volume\":0.5,\"shapes\":[]}]}");
        old.close();
        const auto r = load(old.fileName());
        QVERIFY(r);
        QCOMPARE(r.value().audio.size(), size_t(1));
        QCOMPARE(r.value().audio[0].start, 3);
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg not installed");
        const auto wav = dir.filePath("t.wav"), mp4 = dir.filePath("o.mp4"), back = dir.filePath("b.wav");
        QCOMPARE(QProcess::execute(ffmpeg, {"-loglevel", "error", "-f", "lavfi", "-i", "sine=duration=0.4", wav}), 0);
        Scene sc;
        sc.width = sc.height = 32;
        sc.frames = 24;
        sc.audio = {{wav, 0, 1.0}, {wav, 12, 0.5}};
        QVERIFY(encodeVideo(sc, ffmpeg, mp4));
        QCOMPARE(QProcess::execute(ffmpeg, {"-loglevel", "error", "-i", mp4, back}), 0);
        const auto peaks = readWav(back).value().peaks;
        QVERIFY(peaks[40] > 0.09f);                        // first track, full volume
        QVERIFY(peaks[95] < 0.01f);                        // gap between them
        QVERIFY(peaks[130] > 0.04f && peaks[130] < 0.09f);  // second, delayed and quieter
    }
    void trimAndFades() {
        AudioTrack a;
        a.trimIn = 0.25;
        a.trimOut = 0.75;
        a.fadeIn = a.fadeOut = 0.2;
        QCOMPARE(a.length(1.0), 0.5);
        QCOMPARE(a.gain(0.1, 0.5), 0.5);
        QCOMPARE(a.gain(0.25, 0.5), 1.0);
        QCOMPARE(a.gain(0.5, 0.5), 0.0);
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg not installed");
        QTemporaryDir dir;
        const auto wav = dir.filePath("t.wav"), mp4 = dir.filePath("o.mp4"), back = dir.filePath("b.wav");
        QCOMPARE(QProcess::execute(ffmpeg, {"-loglevel", "error", "-f", "lavfi", "-i", "sine=duration=1", wav}), 0);
        Scene sc;
        sc.width = sc.height = 32;
        sc.frames = 24;
        a.path = wav;
        sc.audio = {a};
        QVERIFY(encodeVideo(sc, ffmpeg, mp4));
        QCOMPARE(QProcess::execute(ffmpeg, {"-loglevel", "error", "-i", mp4, back}), 0);
        const auto peaks = readWav(back).value().peaks;
        QVERIFY(peaks[4] < 0.04f);    // fading in
        QVERIFY(peaks[50] > 0.09f);   // full level
        QVERIFY(peaks[97] < 0.04f);   // fading out
        QVERIFY(peaks[140] < 0.01f);  // trimmed away
        QVERIFY(save(sc, dir.filePath("a.animproj")));
        const auto r = load(dir.filePath("a.animproj"));
        QCOMPARE(r.value().audio[0].trimOut, 0.75);
        QCOMPARE(r.value().audio[0].fadeIn, 0.2);
    }
    void batchRender() {
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg not installed");
        Scene good;
        good.width = good.height = 32;
        good.frames = 4;
        good.name = "a/b:c";
        Scene broken = good;
        broken.audio = {{"/no/such.wav"}};
        QTemporaryDir dir;
        auto jobs = queueScenes({good, broken, good}, dir.path());
        QCOMPARE(QFileInfo(jobs[0].output).fileName(), QString("01 - a_b_c.mp4"));
        QCOMPARE(renderQueue(jobs, ffmpeg), 2);  // the failure does not stop the third
        QCOMPARE(jobs[2].status, QString("Done"));
        QVERIFY(jobs[1].status.contains("missing"));
        auto again = queueScenes({good, good}, dir.filePath(""));
        QCOMPARE(renderQueue(again, ffmpeg, [](int, int) { return false; }), 0);
        QCOMPARE(again[1].status, QString("Not rendered"));
    }
    void googleImageAgainstFakeServer() {
        QImage red(4, 4, QImage::Format_RGB32);
        red.fill(Qt::red);
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        red.save(&buffer, "PNG");
        QByteArray status = "200 OK", body = "{\"candidates\":[{\"content\":{\"parts\":[{\"inlineData\":"
            "{\"data\":\"" + png.toBase64() + "\"}}]}}]}";
        QByteArray seen;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, this, [&] {
            auto* socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                seen += socket->readAll();
                const bool complete = seen.endsWith("}}") || (seen.startsWith("GET") && seen.endsWith("\r\n\r\n"));
                if (!complete || status.isEmpty()) return;  // empty status: stay silent
                socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
        ai::ImageRequest request;
        request.prompt = "a fox";
        request.apiKey = "test-key";
        request.base = QUrl(QString("http://127.0.0.1:%1/v1beta/").arg(server.serverPort()));
        QNetworkAccessManager network;
        const auto run = [&] {
            seen.clear();
            auto* reply = ai::requestImage(network, request);
            if (status.isEmpty()) QTimer::singleShot(200, reply, &QNetworkReply::abort);
            QSignalSpy done(reply, &QNetworkReply::finished);
            done.wait(5000);
            const auto result = ai::readImage(*reply);
            delete reply;
            return result;
        };
        const auto good = run();
        QVERIFY(good);
        QCOMPARE(good.value().pixelColor(1, 1), QColor(Qt::red));
        QVERIFY(seen.startsWith("POST /v1beta/models/gemini-3.1-flash-image:generateContent "));
        QVERIFY(seen.contains("x-goog-api-key: test-key"));
        QVERIFY(!seen.contains("inlineData"));
        request.references = QList<QImage>(6, red);
        QVERIFY(run());
        QCOMPARE(seen.count("\"mimeType\":\"image/png\""), ai::ImageRequest::kMaxReferences);
        QVERIFY(seen.contains(png.toBase64().left(20)));
        request.references.clear();
        status = "429 Too Many Requests";
        body = "{\"error\":{\"message\":\"Quota used up\"}}";
        QVERIFY(run().error().contains("Quota used up"));
        status.clear();
        QVERIFY(run().error().contains("Cancelled"));
        ai::SpeechRequest speech;
        speech.text = "Hello";
        speech.style = "calm";
        speech.apiKey = "test-key";
        speech.base = request.base;
        const auto say = [&] {
            seen.clear();
            auto* reply = ai::requestSpeech(network, speech);
            QSignalSpy done(reply, &QNetworkReply::finished);
            done.wait(5000);
            const auto result = ai::readSpeech(*reply);
            delete reply;
            return result;
        };
        status = "200 OK";
        body = "{\"candidates\":[{\"content\":{\"parts\":[{\"inlineData\":{\"data\":\""
            + QByteArray("RIFFfake").toBase64() + "\"}}]}}]}";
        QCOMPARE(say().value(), QByteArray("RIFFfake"));
        QVERIFY(seen.contains("gemini-3.8-flash-tts:generateContent"));
        QVERIFY(seen.contains("\"speech_metadata\":{\"style\":\"calm\"}"));
        QVERIFY(seen.contains("\"voiceConfig\":{\"voice\":\"Kore\"}"));
        body = "{}";
        QVERIFY(!say());
        ai::StoryboardRequest board;
        board.script = "A fox waves.";
        board.apiKey = "test-key";
        board.base = request.base;
        const auto analyse = [&] {
            seen.clear();
            auto* reply = ai::requestStoryboard(network, board);
            QSignalSpy done(reply, &QNetworkReply::finished);
            done.wait(5000);
            const auto result = ai::readStoryboard(*reply);
            delete reply;
            return result;
        };
        body = "{\"candidates\":[{\"content\":{\"parts\":[{\"text\":"
               "\"[{\\\"title\\\":\\\"Wave\\\",\\\"seconds\\\":2}]\"}]}}]}";
        const auto panels = analyse();
        QVERIFY(panels);
        QCOMPARE(panelsFromJson(panels.value())[0].title, QString("Wave"));
        QVERIFY(seen.contains("\"responseMimeType\":\"application/json\""));
        QVERIFY(seen.contains("A fox waves."));
        QVERIFY(seen.contains("\"thinkingConfig\":{\"thinkingLevel\":\"low\"}"));
        body = "{\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"sorry\"}]}}]}";
        QVERIFY(!analyse());
        const auto ask = [&](QNetworkReply* reply) {
            QSignalSpy done(reply, &QNetworkReply::finished);
            done.wait(5000);
            return std::unique_ptr<QNetworkReply>(reply);
        };
        seen.clear();
        body = "{\"models\":[{\"name\":\"models/gemini-3.8-flash\"}]}";
        const auto listed = ai::readModels(*ask(ai::requestModels(network, "test-key", request.base)));
        QVERIFY(listed);
        QCOMPARE(listed.value(), QStringList{"gemini-3.8-flash"});
        QVERIFY(seen.startsWith("GET /v1beta/models?pageSize=1000 "));
        seen.clear();
        body = "{\"candidates\":[{\"content\":{\"parts\":[{\"inlineData\":{\"mimeType\":"
               "\"audio/L16;codec=pcm;rate=16000\",\"data\":\"" + QByteArray(32000, 1).toBase64() + "\"}}]}}]}";
        const auto raw = ai::readSpeech(*ask(ai::requestSpeech(network, speech)));
        QVERIFY(raw);
        QTemporaryDir audio;
        QFile wav(audio.filePath("p.wav"));
        QVERIFY(wav.open(QIODevice::WriteOnly));
        wav.write(raw.value());
        wav.close();
        QCOMPARE(readWav(wav.fileName()).value().seconds, 1.0);
        seen.clear();
        board.fromIdea = true;
        body = "{}";
        ai::readStoryboard(*ask(ai::requestStoryboard(network, board)));
        QVERIFY(seen.contains("Invent a short animated story"));
        request.base = QUrl("http://example.com/");
        QVERIFY(!ai::requestImage(network, request));  // no key over plain HTTP
    }
    void imageLayerSavesRelative() {
        QTemporaryDir dir;
        QImage red(20, 20, QImage::Format_RGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(dir.filePath("r.png")));
        Scene sc;
        Shape s;
        s.image = dir.filePath("r.png");
        sc.shapes = {s};
        QVERIFY(save(sc, dir.filePath("i.animproj")));
        const auto r = load(dir.filePath("i.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().shapes[0].image, s.image);
        QCOMPARE(r.value().shapes[0].pixels.pixelColor(0, 0), QColor(Qt::red));
    }
    void characterLibrary() {
        QTemporaryDir source, project;
        QImage red(4, 4, QImage::Format_RGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(source.filePath("fox.png")));
        QVERIFY(loadCharacters(project.path()).value().empty());
        Character c{"Fox", "small", "blue scarf", "", "", "flat", {source.filePath("fox.png")}, {"waving"}};
        QVERIFY(saveCharacters(project.path(), {c}));
        const auto r = loadCharacters(project.path());
        QVERIFY(r);
        const auto& back = r.value()[0];
        QVERIFY(back.images[0].startsWith(QDir::cleanPath(project.path())));  // copied in
        QCOMPARE(QImage(back.images[0]).pixelColor(0, 0), QColor(Qt::red));
        QCOMPARE(back.history, c.history);
        QCOMPARE(back.promptText(), QString("Character: Fox\nDescription: small\nClothing: blue scarf\nArt style: flat"));
        QVERIFY(saveCharacters(project.path(), r.value()));  // no second copy
        QCOMPARE(loadCharacters(project.path()).value()[0].images, back.images);
        QFile file(project.filePath("assets/characters/characters.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{oops");
        file.close();
        QVERIFY(!loadCharacters(project.path()));
    }
    void storyboardKeepsApproved() {
        Storyboard board{"script", {}};
        board.merge({Panel{"A"}, Panel{"B"}});
        board.panels[1].approved = true;
        board.merge({Panel{"C"}});
        QCOMPARE(board.panels.size(), size_t(2));
        QCOMPARE(board.panels[0].title, QString("B"));
        QTemporaryDir dir;
        QVERIFY(saveStoryboard(dir.path(), board));
        const auto r = loadStoryboard(dir.path());
        QVERIFY(r);
        QVERIFY(r.value().panels[0].approved);
        QCOMPARE(r.value().script, board.script);
        QFile file(dir.filePath("storyboard.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{bad");
        file.close();
        QVERIFY(!loadStoryboard(dir.path()));
    }
    void storyboardIllustrations() {
        Panel p;
        p.imagePrompt = "A fox waves";
        p.characters = "fox, Owl";
        p.seconds = 2;
        QStringList references;
        const std::vector<Character> library{{"Fox", "", "blue scarf", "", "", "", {"f.png"}, {}},
                                             {"Cat", "", "", "", "", "", {"c.png"}, {}}};
        const auto prompt = illustrationPrompt(p, library, references);
        QVERIFY(prompt.contains("blue scarf") && !prompt.contains("Cat"));
        QCOMPARE(references, QStringList{"f.png"});
        QTemporaryDir dir;
        QImage art(160, 90, QImage::Format_RGB32);
        art.fill(Qt::red);
        p.image = dir.filePath("a.png");
        QVERIFY(art.save(p.image));
        QVERIFY(saveStoryboard(dir.path(), {"s", {p}}));
        QCOMPARE(loadStoryboard(dir.path()).value().panels[0].image, p.image);
        const auto scene = sceneFromPanel(p, Scene{});
        QCOMPARE(scene.frames, 48);
        QCOMPARE(scene.shapes[0].size, QSizeF(1280, 720));
        p.image.clear();
        QVERIFY(sceneFromPanel(p, Scene{}).shapes.empty());
    }
    void lipSyncFromLoudness() {
        Waveform wave;
        wave.seconds = 1;
        wave.peaks.assign(201, 0);
        for (int i = 50; i < 100; ++i) wave.peaks[i] = 0.3f;   // 0.25–0.5 s soft
        for (int i = 100; i < 150; ++i) wave.peaks[i] = 0.9f;  // 0.5–0.75 s loud
        AudioTrack track;
        track.start = 10;
        const auto levels = mouthLevels(wave, track, 20, 40, 3);
        QCOMPARE(levels[9], 0);
        QCOMPARE(levels[12], 0);
        QCOMPARE(levels[17], 1);
        QCOMPARE(levels[22], 2);
        QCOMPARE(levels[28], 0);
        Scene sc;
        sc.shapes = {Shape{}, Shape{}, Shape{}};
        const int group = sc.group({0, 1, 2}, 0);
        QVERIFY(applyLipSync(sc, group, levels));
        for (int f = 0; f < 40; ++f)
            for (int n = 0; n < 3; ++n)
                QCOMPARE(sc.shapes[n].at(Opacity, f), levels[f] == n ? 1.0 : 0.0);  // one at a time
        QVERIFY(!applyLipSync(sc, 0, levels));  // not a group
    }
    void rhubarbLipSync() {
        Scene sc;
        sc.frames = 24;
        for (const char* name : {"A", "B", "C", "D wide"}) {
            Shape s;
            s.name = name;
            sc.shapes.push_back(s);
        }
        const int group = sc.group({0, 1, 2, 3}, 0);
        AudioTrack track;
        track.start = 6;
        std::vector<Cue> cues{{0, 0.25, 'D'}, {0.25, 0.5, 'E'}, {0.5, 1, 'X'}};
#ifndef Q_OS_WIN
        QTemporaryDir dir;  // a stand-in program that writes what Rhubarb writes
        QFile script(dir.filePath("rhubarb"));
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\n[ \"$2\" = phonetic ] || exit 2\n"
                     "echo '{\"mouthCues\":[{\"start\":0,\"end\":0.25,\"value\":\"D\"}]}' > \"$6\"\n");
        script.close();
        script.setPermissions(script.permissions() | QFile::ExeOwner);
        const auto ran = runRhubarb(script.fileName(), "x.wav", false);
        QVERIFY2(ran, qPrintable(ran ? QString() : ran.error()));
        QCOMPARE(ran.value()[0].shape, QChar('D'));
        QVERIFY(!runRhubarb(script.fileName(), "x.wav", true));
#endif
        const auto levels = cueLevels(sc, group, cues, track);
        QVERIFY(levels);
        QCOMPARE(levels.value()[0], 0);   // before the audio: X falls back to A
        QCOMPARE(levels.value()[7], 3);   // D
        QCOMPARE(levels.value()[13], 2);  // E falls back to C
        QCOMPARE(levels.value()[20], 0);
        sc.shapes[3].name = "Dot";
        QVERIFY(!cueLevels(sc, group, cues, track));
    }
    void recoveryAndBackups() {
        QTemporaryDir dir;
        const auto folder = dir.filePath("recovery");
        Scene sc;
        sc.frames = 7;
        {
            RecoveryStore crashed(folder);
            QVERIFY(crashed.write({sc}, "/x/film.animproj"));
            QVERIFY(RecoveryStore(folder).orphans().empty());  // still owned
        }  // gone without discard(), like a crash
        const auto left = RecoveryStore(folder).orphans();
        QCOMPARE(left.size(), size_t(1));
        QCOMPARE(left[0].original, QString("/x/film.animproj"));
        QCOMPARE(load(left[0].file).value().frames, 7);
        RecoveryStore::remove(left[0]);
        QVERIFY(RecoveryStore(folder).orphans().empty());

        const auto path = dir.filePath("p.animproj");
        for (int frames = 1; frames <= 5; ++frames) {
            rotateBackups(path);
            sc.frames = frames;
            QVERIFY(save(sc, path));
        }
        QCOMPARE(load(path + ".bak1").value().frames, 4);
        QCOMPARE(load(path + ".bak3").value().frames, 2);
        QVERIFY(!QFile::exists(path + ".bak4"));
    }
    void polygonStarText() {
        QCOMPARE(regularNodes(6, 10).size(), size_t(6));
        QCOMPARE(regularNodes(5, 10, 0.45).size(), size_t(10));
        MainWindow w;
        w.show();
        auto* c = static_cast<Canvas*>(w.centralWidget());
        w.tool = MainWindow::Star;
        const QPoint a = c->view().map(QPoint(300, 300)), b = c->view().map(QPoint(400, 300));
        QTest::mousePress(c, Qt::LeftButton, {}, a);
        QMouseEvent move(QEvent::MouseMove, b, c->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, {});
        QCoreApplication::sendEvent(c, &move);
        QTest::mouseRelease(c, Qt::LeftButton, {}, b);
        QCOMPARE(w.scene.shapes[0].nodes.size(), size_t(10));
        QVERIFY(std::abs(w.scene.shapes[0].at(X, 0) - 300) < 5);
        w.addText("Halo", {600, 300});
        QVERIFY(w.scene.shapes[1].localRect().width() > 50);
        QTemporaryDir dir;
        QVERIFY(save(w.scene, dir.filePath("t.animproj")));
        const auto r = load(dir.filePath("t.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().shapes[1].text, QString("Halo"));
        QCOMPARE(r.value().shapes[1].outline(), w.scene.shapes[1].outline());
        w.history.setClean();
    }
    void gradientFill() {
        Scene sc;
        sc.width = sc.height = 100;
        Shape s;
        s.color = Qt::red;
        s.color2 = Qt::blue;
        s.tracks[X] = s.tracks[Y] = {{0, {50, Interp::Linear}}};
        sc.shapes = {s};
        QImage image(100, 100, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter p(&image);
        paint(p, sc, 0);
        p.end();
        QVERIFY(image.pixelColor(50, 3).red() > 220);
        QVERIFY(image.pixelColor(50, 96).blue() > 220);
        QTemporaryDir dir;
        QVERIFY(save(sc, dir.filePath("g.animproj")));
        QCOMPARE(load(dir.filePath("g.animproj")).value().shapes[0].color2, QColor(Qt::blue));
        QVERIFY(exportSvg(sc, 0, dir.filePath("g.svg")));
        QFile svg(dir.filePath("g.svg"));
        QVERIFY(svg.open(QIODevice::ReadOnly));
        QVERIFY(svg.readAll().contains("linearGradient"));
    }
    void sceneSettingsAndTheme() {
        MainWindow w;
        w.setSceneSettings(1920, 1080, 30, 90);
        QCOMPARE(w.scene.width, 1920);
        QCOMPARE(w.scene.fps, 30);
        w.history.undo();
        QCOMPARE(w.scene.width, 1280);
        w.history.setClean();
        applyTheme(true);
        QVERIFY(QApplication::palette().color(QPalette::Window).lightness() > 200);
        applyTheme(false);
        QVERIFY(QApplication::palette().color(QPalette::Window).lightness() < 80);
    }
    void onionHideLock() {
        MainWindow w;
        w.show();
        auto* c = static_cast<Canvas*>(w.centralWidget());
        Shape s;
        s.color = Qt::black;
        s.tracks[X] = {{0, {300, Interp::Linear}}, {1, {900, Interp::Linear}}};
        s.tracks[Y] = {{0, {300, Interp::Linear}}};
        w.scene.shapes = {s};
        w.frame = 1;
        const auto pixel = [&](int x) { return c->grab().toImage().pixelColor(c->view().map(QPoint(x, 300))); };
        QCOMPARE(pixel(300), QColor(Qt::white));
        w.onion = true;
        w.onionFrames = 1;
        QVERIFY(pixel(300).green() < 240 && pixel(300).red() > pixel(300).green());  // red ghost
        w.onion = false;
        w.selected = 0;
        w.toggleLocked();
        QTest::mouseClick(c, Qt::LeftButton, {}, c->view().map(QPoint(900, 300)));
        QCOMPARE(w.selected, -1);
        w.selected = 0;
        w.toggleHidden();
        QCOMPARE(pixel(900), QColor(Qt::white));
        QTemporaryDir dir;
        QVERIFY(save(w.scene, dir.filePath("h.animproj")));
        const auto r = load(dir.filePath("h.animproj"));
        QVERIFY(r.value().shapes[0].hidden && r.value().shapes[0].locked);
        w.history.setClean();
    }
    void reorderAndBlend() {
        Scene sc;
        for (const char* name : {"a", "b", "c"}) {
            Shape s;
            s.name = name;
            sc.shapes.push_back(s);
        }
        sc.group({0, 1}, 0);  // a, b, group, c
        const auto names = [&] {
            QStringList out;
            for (const auto& s : sc.shapes) out << s.name;
            return out.join(',');
        };
        QCOMPARE(sc.reorder(2, 1), 3);  // the group moves with its children
        QCOMPARE(names(), QString("c,a,b,Group 1"));
        QCOMPARE(sc.reorder(3, -1), 2);
        QCOMPARE(names(), QString("a,b,Group 1,c"));
        QCOMPARE(sc.reorder(0, -1), 0);  // already at the back
        QCOMPARE(sc.reorder(0, 1), 1);   // inside the group
        QCOMPARE(sc.parentIndex(1), 2);

        Scene mix;
        mix.width = mix.height = 20;
        Shape under, over;
        under.color = QColor(200, 100, 0);
        over.color = QColor(128, 128, 128);
        over.blend = Blend::Multiply;
        under.tracks[X] = under.tracks[Y] = over.tracks[X] = over.tracks[Y] = {{0, {10, Interp::Linear}}};
        mix.shapes = {under, over};
        QImage image(20, 20, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter p(&image);
        paint(p, mix, 0);
        p.end();
        QVERIFY(std::abs(image.pixelColor(10, 10).red() - 100) <= 2);
        QTemporaryDir dir;
        QVERIFY(save(mix, dir.filePath("b.animproj")));
        QCOMPARE(load(dir.filePath("b.animproj")).value().shapes[1].blend, Blend::Multiply);
    }
    void customShortcuts() {
        QSettings().setValue("shortcuts/Duplicate", "Ctrl+Alt+D");
        MainWindow w;
        QSettings().remove("shortcuts/Duplicate");
        QList<QKeySequence> defaults;
        QStringList ids;
        for (auto* a : shortcuts::commands(w)) {
            ids << shortcuts::id(a);
            defaults << QKeySequence(a->property("defaultKey").toString(), QKeySequence::PortableText);
            if (shortcuts::id(a) == "Duplicate") QCOMPARE(a->shortcut(), QKeySequence("Ctrl+Alt+D"));
        }
        QVERIFY(ids.contains("Duplicate") && ids.contains("Undo") && ids.contains("Rectangle"));
        QCOMPARE(ids.removeDuplicates(), 0);                  // every command has its own name
        QCOMPARE(shortcuts::conflict(defaults), QString());  // no clashing defaults
        QVERIFY(!shortcuts::conflict({QKeySequence("A"), QKeySequence("A")}).isEmpty());
    }
    void pluginsRunAndValidate() {
        const auto read = plugins::read(QString(EXAMPLES_DIR) + "/plugins/bounce");
        QVERIFY(read);
        auto p = read.value();
        Scene sc;
        sc.shapes = {Shape{}};
        if (QStandardPaths::findExecutable("python3").isEmpty() && QStandardPaths::findExecutable("python").isEmpty())
            QSKIP("Python not installed");
        const auto reply = plugins::run(p, "bounce", sc);
        QVERIFY2(reply, qPrintable(reply ? QString() : reply.error()));
        const auto next = plugins::apply(p, sc, reply.value());
        QVERIFY(next);
        QCOMPARE(next.value().shapes.size(), size_t(2));
        QVERIFY(next.value().shapes[1].tracks[Y].size() > 10);
        const auto bad = QJsonDocument::fromJson("{\"changes\":[{\"op\":\"deleteEverything\"}]}").object();
        QVERIFY(!plugins::apply(p, sc, bad));
        sc.shapes[0].locked = true;
        const auto locked = QJsonDocument::fromJson("{\"changes\":[{\"op\":\"setKeys\",\"shape\":0,"
            "\"property\":\"x\",\"keys\":[[0,5]]}]}").object();
        QVERIFY(!plugins::apply(p, sc, locked));
        p.permissions = {"read-scene"};
        QVERIFY(!plugins::apply(p, sc, reply.value()));

        QTemporaryDir dir;  // a plugin that never answers is stopped; edits revoke approval
        const auto write = [&](const char* name, const QByteArray& text) {
            QFile f(dir.filePath(name));
            if (f.open(QIODevice::WriteOnly)) f.write(text);
        };
        write("plugin.json", "{\"apiVersion\":1,\"name\":\"slow\",\"version\":\"1\",\"program\":"
              "[\"python\",\"s.py\"],\"commands\":[{\"id\":\"a\",\"title\":\"A\"}]}");
        write("s.py", "import time\ntime.sleep(20)\n");
        const auto slow = plugins::read(dir.path()).value();
        QVERIFY(plugins::run(slow, "a", sc, {}, 300).error().contains("too long"));
        write("s.py", "print(1)\n");
        QVERIFY(plugins::read(dir.path()).value().fingerprint != slow.fingerprint);
        QVERIFY(plugins::run(slow, "a", sc).error().contains("changed"));
    }
    void cameraPanZoom() {
        Scene sc;
        sc.width = sc.height = 100;
        Shape s;
        s.size = {10, 10};
        s.color = Qt::red;
        s.tracks[X] = {{0, {150, Interp::Linear}}};  // outside the page
        s.tracks[Y] = {{0, {50, Interp::Linear}}};
        sc.shapes = {s};
        sc.frames = 2;
        sc.cameraTracks[0] = {{0, {0, Interp::Linear}}, {1, {100, Interp::Linear}}};
        QTemporaryDir dir;
        QCOMPARE(exportPng(sc, dir.path()).value(), 2);
        QCOMPARE(QImage(dir.filePath("frame_00000.png")).pixelColor(50, 50), QColor(Qt::white));
        QCOMPARE(QImage(dir.filePath("frame_00001.png")).pixelColor(50, 50), QColor(Qt::red));
        sc.cameraTracks[2] = {{1, {2, Interp::Linear}}};
        QCOMPARE(sc.camera(1).map(QPointF(150, 50)), QPointF(50, 50));
        QCOMPARE(sc.camera(1).map(QPointF(160, 50)), QPointF(70, 50));
        QVERIFY(save(sc, dir.filePath("c.animproj")));
        QCOMPARE(load(dir.filePath("c.animproj")).value().camera(1), sc.camera(1));
        QVERIFY(!sc.moveCameraKeys(0, 1));
        QVERIFY(sc.moveCameraKeys(1, 5));
        QCOMPARE(sc.cameraKeys(), (std::set<int>{0, 5}));

        MainWindow w;
        w.show();
        auto* c = static_cast<Canvas*>(w.centralWidget());
        w.tool = MainWindow::Camera;
        const QPoint a = c->view().map(QPoint(400, 300)), b = c->view().map(QPoint(600, 300));
        QTest::mousePress(c, Qt::LeftButton, {}, a);
        QMouseEvent move(QEvent::MouseMove, b, c->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, {});
        QCoreApplication::sendEvent(c, &move);
        QTest::mouseRelease(c, Qt::LeftButton, {}, b);
        QVERIFY(std::abs(w.scene.cameraPan(0).x() - 200) < 5);
        w.history.undo();
        QVERIFY(w.scene.cameraKeys().empty());
        w.history.setClean();
    }
    void oldAndSparseFilesDoNotCrash() {
        QTemporaryDir dir;  // version 1: no color keys, camera or other later fields
        QFile f(dir.filePath("v1.animproj"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"version\":1,\"width\":10,\"height\":10,\"fps\":24,\"frames\":2,\"shapes\":"
                "[{\"name\":\"old\",\"color\":\"#ff0000\",\"w\":4,\"h\":4,\"stroke\":[[]],"
                "\"tracks\":[[],[],[],[],[]]}]}");
        f.close();
        const auto r = load(f.fileName());
        QVERIFY(r);
        QCOMPARE(r.value().shapes.size(), size_t(1));
    }
    void poseAndFrames() {
        MainWindow w;
        Shape a, b;
        a.tracks[X] = {{0, {10, Interp::Linear}}, {10, {110, Interp::Linear}}};
        b.tracks[Rotation] = {{5, {45, Interp::Linear}}};
        w.scene.shapes = {a, b};
        w.selected = w.scene.group({0, 1}, 0);
        w.frame = 5;
        w.copyPose();  // X is between keys: its current value is captured
        w.frame = 20;
        w.pastePose();
        QCOMPARE(w.scene.shapes[0].tracks[X][20].value, 60.0);
        QCOMPARE(w.scene.shapes[1].tracks[Rotation][20].value, 45.0);
        w.selected = 0;  // different structure: refused
        const int steps = w.history.count();
        w.pastePose();
        QCOMPARE(w.history.count(), steps);
        w.history.setClean();

        Scene sc;
        sc.shapes = {a};
        sc.audio = {{"x.wav", 12}};
        sc.insertFrames(5, 4);
        QCOMPARE(sc.frames, 52);
        QCOMPARE(sc.shapes[0].keyFrames(), (std::set<int>{0, 14}));
        QCOMPARE(sc.audio[0].start, 16);
        sc.removeFrames(5, 4);
        QCOMPARE(sc.shapes[0].keyFrames(), (std::set<int>{0, 10}));
        QCOMPARE(sc.audio[0].start, 12);
        sc.removeFrames(0, 11);  // every key deleted: the shape must not jump
        QCOMPARE(sc.shapes[0].at(X, 0), 10.0);
    }
    void otherVideoFormats() {
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg not installed");
        QTemporaryDir dir;
        const auto wav = dir.filePath("t.wav");
        QCOMPARE(QProcess::execute(ffmpeg, {"-loglevel", "error", "-f", "lavfi", "-i", "sine=duration=1", wav}), 0);
        Scene sc;
        sc.width = sc.height = 32;
        sc.frames = 4;
        sc.audio = {{wav}};
        for (const QString kind : {"webm", "mov", "gif"}) {
            const auto out = dir.filePath("v." + kind), first = dir.filePath(kind + ".png");
            const auto r = encodeVideo(sc, ffmpeg, out, {}, true);
            QVERIFY2(r, qPrintable(r ? QString() : r.error()));
            QStringList args{"-loglevel", "error"};
            if (kind == "webm") args << "-c:v" << "libvpx-vp9";  // this decoder reads the alpha
            QCOMPARE(QProcess::execute(ffmpeg, args << "-i" << out << "-frames:v" << "1" << first), 0);
            QCOMPARE(QImage(first).pixelColor(1, 1).alpha(), 0);
        }
        QVERIFY(!encodeVideo(sc, ffmpeg, dir.filePath("v.avi")));
    }
    void glowAndColorCorrection() {
        Scene sc;
        sc.width = sc.height = 100;
        Shape s;
        s.size = {40, 40};
        s.color = Qt::red;
        s.tracks[X] = s.tracks[Y] = {{0, {50, Interp::Linear}}};
        sc.shapes = {s};
        const auto pixel = [&](int x) {
            QImage image(100, 100, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter p(&image);
            paint(p, sc, 0);
            p.end();
            return image.pixelColor(x, 50);
        };
        const auto only = [&](Prop prop, double value) {
            sc.shapes[0].tracks[prop] = {{0, {value, Interp::Linear}}};
            const QColor out = pixel(50);
            sc.shapes[0].tracks[prop].clear();
            return out;
        };
        const QColor grey = only(Saturation, -1);
        QVERIFY(grey.red() == grey.green() && grey.green() == grey.blue());
        QCOMPARE(only(Brightness, 1), QColor(Qt::white));
        const QColor turned = only(Hue, 120);
        QVERIFY(turned.green() > turned.red() + 50);
        QCOMPARE(pixel(74), QColor(Qt::white));
        sc.shapes[0].tracks[Glow] = {{0, {1, Interp::Linear}}};
        QVERIFY(pixel(74).green() < 240);  // halo outside the edge
        QTemporaryDir dir;
        QVERIFY(save(sc, dir.filePath("e.animproj")));
        QCOMPARE(load(dir.filePath("e.animproj")).value().shapes[0].at(Glow, 0), 1.0);
    }
    void missingFilesAndRecent() {
        QTemporaryDir dir;
        QImage red(4, 4, QImage::Format_RGB32);
        red.fill(Qt::red);
        QVERIFY(QDir(dir.path()).mkpath("moved/deep"));
        QVERIFY(red.save(dir.filePath("moved/deep/Face.png")));
        Scene sc;
        Shape s;
        s.image = dir.filePath("gone/face.png");
        sc.shapes = {s};
        sc.audio = {{dir.filePath("gone/voice.wav")}};
        std::vector<Scene> scenes{sc, sc};
        QCOMPARE(missingAssets(scenes).size(), 2);
        QCOMPARE(relinkAssets(scenes, dir.filePath("moved")), 1);
        QCOMPARE(scenes[1].shapes[0].pixels.pixelColor(0, 0), QColor(Qt::red));
        QCOMPARE(missingAssets(scenes).size(), 1);  // the sound is still missing

        QSettings().remove("recent");
        MainWindow w;
        for (int i = 0; i < 10; ++i) w.rememberFile(dir.filePath(QString("%1.animproj").arg(i)));
        w.rememberFile(dir.filePath("5.animproj"));
        const auto recent = QSettings().value("recent").toStringList();
        QCOMPARE(recent.size(), 8);
        QVERIFY(recent[0].endsWith("5.animproj") && recent[1].endsWith("9.animproj"));
        QSettings().remove("recent");
    }
    void playbackCacheAndSpeed() {
        MainWindow w;
        w.show();
        auto* c = static_cast<Canvas*>(w.centralWidget());
        Shape s;
        s.size = {400, 400};
        s.tracks[X] = {{0, {640, Interp::Linear}}};
        s.tracks[Y] = {{0, {360, Interp::Linear}}};
        w.scene.shapes = {s};
        w.scene.frames = 6;
        w.refresh();
        for (auto* button : w.findChildren<QPushButton*>())
            if (button->text() == "Play / Stop") button->click();
        QTRY_VERIFY(c->cachedFrames() >= 3);
        w.stop();
        const auto before = w.scene;
        w.scene.shapes[0].color = Qt::red;
        w.commit(before, "Color");
        QCOMPARE(c->cachedFrames(), 0);  // an edit discards old pictures
        w.history.setClean();

        // Timing report (not a pass/fail check): 10 shapes on a 1920x1080 page.
        Scene sc;
        sc.width = 1920;
        sc.height = 1080;
        for (int i = 0; i < 10; ++i) {
            s.tracks[X] = {{0, {200.0 + 150 * i, Interp::Linear}}};
            sc.shapes.push_back(s);
        }
        QImage image(sc.width, sc.height, QImage::Format_ARGB32_Premultiplied);
        const auto time = [&] {
            QElapsedTimer timer;
            timer.start();
            QPainter p(&image);
            paint(p, sc, 0);
            p.end();
            return timer.elapsed();
        };
        const auto plain = time();
        for (auto& shape : sc.shapes) shape.tracks[Glow] = {{0, {1, Interp::Linear}}};
        const auto full = time();
        QImage small(sc.width / 2, sc.height / 2, QImage::Format_ARGB32_Premultiplied);
        QElapsedTimer timer;
        timer.start();
        QPainter p(&small);
        p.scale(0.5, 0.5);
        paint(p, sc, 0);
        p.end();
        qInfo("RENDER plain=%lld ms glow=%lld ms half=%lld ms", plain, full, timer.elapsed());
    }
    void halfSizeEffectsLookAlike() {
        Scene sc;
        sc.width = sc.height = 200;
        Shape s;
        s.size = {80, 80};
        s.color = Qt::red;
        s.tracks[X] = s.tracks[Y] = {{0, {100, Interp::Linear}}};
        s.tracks[Glow] = {{0, {1, Interp::Linear}}};
        s.tracks[Shadow] = {{0, {1, Interp::Linear}}};
        sc.shapes = {s};
        const auto render = [&](int size) {
            QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter p(&image);
            p.scale(size / 200.0, size / 200.0);
            paint(p, sc, 0);
            p.end();
            return image;
        };
        const QImage full = render(200), half = render(100);
        for (const QPoint at : {QPoint(100, 100), QPoint(146, 100), QPoint(150, 150), QPoint(180, 180)}) {
            const QColor a = full.pixelColor(at), b = half.pixelColor(at / 2);
            QVERIFY2(std::abs(a.red() - b.red()) < 40 && std::abs(a.green() - b.green()) < 40,
                     qPrintable(QString("at %1: %2 vs %3").arg(at.x()).arg(a.name(), b.name())));
        }
    }
    void gridGuidesFillEraser() {
        MainWindow w;
        w.show();
        auto* c = static_cast<Canvas*>(w.centralWidget());
        const auto drag = [&](QPointF a, QPointF b) {
            const QPoint p = c->view().map(a).toPoint(), q = c->view().map(b).toPoint();
            QTest::mousePress(c, Qt::LeftButton, {}, p);
            QMouseEvent move(QEvent::MouseMove, q, c->mapToGlobal(q), Qt::NoButton, Qt::LeftButton, {});
            QCoreApplication::sendEvent(c, &move);
            QTest::mouseRelease(c, Qt::LeftButton, {}, q);
        };
        w.snapping = true;
        w.gridSpacing = 100;
        w.tool = MainWindow::Rectangle;
        drag({112, 88}, {492, 409});
        QCOMPARE(w.scene.shapes[0].size, QSizeF(400, 300));  // snapped to 100..500, 100..400
        w.tool = MainWindow::Fill;
        w.fillColor = Qt::green;
        drag({300, 200}, {300, 200});
        QCOMPARE(w.scene.shapes[0].color, QColor(Qt::green));
        const auto pixel = [&] {
            QImage image(1280, 720, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter p(&image);
            paint(p, w.scene, 0);
            p.end();
            return image.pixelColor(300, 250);
        };
        w.tool = MainWindow::Eraser;
        w.eraserSize = 60;
        drag({150, 250}, {450, 250});
        QCOMPARE(pixel(), QColor(Qt::white));
        QTemporaryDir dir;
        w.addGuide(true, 640);
        QVERIFY(save(w.scene, dir.filePath("g.animproj")));
        const auto r = load(dir.filePath("g.animproj"));
        QVERIFY(r);
        QCOMPARE(r.value().shapes[0].erased.size(), size_t(1));
        QCOMPARE(r.value().verticalGuides, std::vector<double>{640});
        w.history.undo();  // guide
        w.history.undo();  // eraser
        QCOMPARE(pixel(), QColor(Qt::green));
        w.history.redo();
        w.history.redo();
        w.tool = MainWindow::Select;
        drag({640, 600}, {1400, 600});  // drag the guide off the page
        QVERIFY(w.scene.verticalGuides.empty());
        w.history.setClean();
    }
    void expressionsAndRigs() {
        Scene sc;
        Shape closed, open;
        open.tracks[Opacity] = {{0, {0, Interp::Linear}}};
        sc.shapes = {closed, open};
        const int face = sc.group({0, 1}, 0);
        sc.saveExpression(face, "Neutral", 0);
        sc.shapes[0].tracks[Opacity] = {{0, {0, Interp::Linear}}};
        sc.shapes[1].tracks[Opacity] = {{0, {1, Interp::Linear}}};
        sc.saveExpression(face, "Open", 0);
        QVERIFY(sc.applyExpression(face, "Neutral", 10));
        QCOMPARE(sc.shapes[0].at(Opacity, 10), 1.0);
        QCOMPARE(sc.shapes[1].at(Opacity, 10), 0.0);
        QCOMPARE(sc.shapes[0].at(Opacity, 0), 0.0);  // earlier frames untouched
        QVERIFY(sc.shapes[0].tracks[X].empty());     // unchanged values add no keys
        QVERIFY(!sc.applyExpression(face, "Missing", 10));

        Shape art, bone;
        art.nodes = {{{0, -10}, {}, {}}, {{100, -10}, {}, {}}, {{100, 10}, {}, {}}};
        art.closed = true;
        bone.bone = true;
        bone.id = 50;
        bone.tip = {100, 0};
        sc.shapes.push_back(art);
        sc.shapes.push_back(bone);
        QVERIFY(sc.bind(3, {4}, 0));
        sc.shapes[4].tracks[Rotation] = {{0, {0, Interp::Linear}}, {8, {90, Interp::Linear}}};
        const auto parts = sc.rig(4, 8);
        QCOMPARE(parts.size(), size_t(2));  // bone plus the artwork it bends
        QTemporaryDir dir;
        QVERIFY(saveRig(parts, dir.filePath("arm.rig")));
        const auto r = load(dir.filePath("arm.rig"));
        QVERIFY(r);
        Scene other;
        other.shapes = {bone};  // same id already in use
        const int root = other.insert(r.value().shapes, 1);
        QVERIFY(other.shapes[root].id != 50 || root == 0);
        QCOMPARE(other.shapes[1].skin, std::vector<int>{other.shapes[root].id});
        QCOMPARE(other.canvasPath(1, 0), sc.canvasPath(3, 8));  // posed as saved
        QCOMPARE(other.shapes[root].keyFrames(), std::set<int>{0});
        QVERIFY(save(sc, dir.filePath("e.animproj")));
        Scene back = load(dir.filePath("e.animproj")).value();
        QCOMPARE(back.shapes[face].expressions.size(), size_t(2));
        QVERIFY(back.applyExpression(face, "Open", 20));
        QCOMPARE(back.shapes[1].at(Opacity, 20), 1.0);
    }
    void converters() {
        Shape s;
        s.tracks[X] = {{0, {100, Interp::Linear}}, {10, {200, Interp::Linear}}};
        s.converters[Y] = {Converter::Sine, 10, 24, 0};
        QCOMPARE(s.at(Y, 6), 10.0);
        QCOMPARE(s.at(Y, 18), -10.0);
        s.converters[X] = {Converter::Loop, 0, 20, 0};
        QCOMPARE(s.at(X, 25), 150.0);
        s.converters[X] = {Converter::Step, 5, 0, 0};
        QCOMPARE(s.at(X, 9), 150.0);
        s.converters[X] = {Converter::Linear, 2, 0, 0};
        QCOMPARE(s.at(X, 10), 220.0);
        QCOMPARE(s.base(X, 10), 200.0);
        s.converters[Rotation] = {Converter::Random, 30, 4, 7};
        std::set<double> seen;
        for (int f = 0; f < 40; ++f) {
            QVERIFY(std::abs(s.at(Rotation, f)) <= 30);
            seen.insert(s.at(Rotation, f));
        }
        QVERIFY(seen.size() > 10);
        Scene sc;
        sc.shapes = {s};
        QTemporaryDir dir;
        QVERIFY(save(sc, dir.filePath("c.animproj")));
        Shape back = load(dir.filePath("c.animproj")).value().shapes[0];
        QCOMPARE(back.at(Rotation, 13), s.at(Rotation, 13));
        const double y = back.at(Y, 18), x = back.at(X, 10);
        back.bakeConverters(48);
        QVERIFY(back.converters.empty());
        QCOMPARE(back.at(Y, 18), y);
        QCOMPARE(back.at(X, 10), x);
    }
    void movieTransitions() {
        Scene a;
        a.width = a.height = 32;
        a.frames = 20;
        Scene b = a;
        Shape black;
        black.color = Qt::black;
        black.tracks[X] = black.tracks[Y] = {{0, {16, Interp::Linear}}};
        b.shapes = {black};
        b.transition = Transition::Dissolve;
        b.transitionFrames = 4;
        b.notes = "night";
        b.audio = {{"v.wav", 2}};
        auto plan = planMovie({a, b}).value();
        QCOMPARE(plan.frames, 36);
        QCOMPARE(plan.audio[0].start, 18);
        QCOMPARE(plan.audio[0].trimOut, 18.0 / 24);  // ends with its scene
        QCOMPARE(movieFrame({a, b}, plan, 15).pixelColor(16, 16), QColor(Qt::white));
        const int mixed = movieFrame({a, b}, plan, 17).pixelColor(16, 16).red();
        QVERIFY(mixed > 40 && mixed < 220);
        b.transition = Transition::Fade;
        plan = planMovie({a, b}).value();
        QCOMPARE(plan.frames, 40);
        QCOMPARE(movieFrame({a, b}, plan, 19).pixelColor(2, 2), QColor(Qt::black));
        QCOMPARE(movieFrame({a, b}, plan, 20).pixelColor(2, 2), QColor(Qt::black));
        QCOMPARE(movieFrame({a, b}, plan, 10).pixelColor(2, 2), QColor(Qt::white));
        Scene fast = a;
        fast.fps = 30;
        QVERIFY(!planMovie({a, fast}));
        QTemporaryDir dir;
        QVERIFY(saveProject({a, b}, dir.filePath("m.animproj")));
        const auto back = loadProject(dir.filePath("m.animproj")).value();
        QCOMPARE(back[1].notes, QString("night"));
        QCOMPARE(back[1].transition, Transition::Fade);
        const auto ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty()) QSKIP("FFmpeg not installed");
        b.audio.clear();
        const auto r = encodeMovie({a, b}, ffmpeg, dir.filePath("m.mp4"));
        QVERIFY2(r, qPrintable(r ? QString() : r.error()));
        QVERIFY(QFileInfo(dir.filePath("m.mp4")).size() > 0);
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
