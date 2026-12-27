#include "app/Canvas.h"
#include <QtWidgets>

namespace {
// Snapshot undo: simple and safe at this scene size.
class Edit : public QUndoCommand {
public:
    Edit(MainWindow& w, aas::Scene b, const QString& what)
        : QUndoCommand(what), win(w), before(std::move(b)), after(w.scene) {}
    void undo() override { win.scene = before; win.refresh(); }
    void redo() override { win.scene = after; win.refresh(); }
private:
    MainWindow& win;
    aas::Scene before, after;
};
}

MainWindow::MainWindow() {
    resize(1280, 800);
    canvas = new Canvas(*this);
    setCentralWidget(canvas);
    layers = new QListWidget;
    slider = new QSlider(Qt::Horizontal);
    frameLabel = new QLabel;
    interpBox = new QComboBox;
    interpBox->addItems({"Constant", "Linear", "Ease in", "Ease out", "Ease in-out"});
    interpBox->setCurrentIndex(1);

    const auto dock = [this](const QString& name, Qt::DockWidgetArea area, QWidget* w) {
        auto* d = new QDockWidget(name, this);
        d->setObjectName(name);
        d->setWidget(w);
        addDockWidget(area, d);
    };
    dock("Layers", Qt::LeftDockWidgetArea, layers);

    auto* props = new QWidget;
    auto* form = new QFormLayout(props);
    const char* names[] = {"X", "Y", "Rotation", "Scale", "Opacity"};
    for (int i = 0; i < aas::PropCount; ++i) {
        auto* f = fields[i] = new QDoubleSpinBox;
        f->setRange(i == aas::Opacity || i == aas::Scale ? 0 : -100000, i == aas::Opacity ? 1 : 100000);
        f->setSingleStep(i == aas::Opacity || i == aas::Scale ? 0.1 : 1);
        f->setKeyboardTracking(false);
        form->addRow(names[i], f);
        connect(f, &QDoubleSpinBox::valueChanged, this, [this, i](double v) {
            if (selected < 0) return;
            const auto before = scene;
            scene.shapes[selected].tracks[i][frame] = {v, interp()};
            commit(before, "Set key");
        });
    }
    form->addRow("Easing for new keys", interpBox);
    auto* removeKey = new QPushButton("Remove keys at this frame");
    form->addRow(removeKey);
    connect(removeKey, &QPushButton::clicked, this, [this] {
        if (selected < 0) return;
        const auto before = scene;
        size_t n = 0;
        for (auto& t : scene.shapes[selected].tracks) n += t.erase(frame);
        if (n) commit(before, "Remove keys");
    });
    dock("Properties", Qt::RightDockWidgetArea, props);

    auto* line = new QWidget;
    auto* row = new QHBoxLayout(line);
    auto* play = new QPushButton("Play / Stop");
    row->addWidget(play);
    row->addWidget(slider, 1);
    row->addWidget(frameLabel);
    dock("Timeline", Qt::BottomDockWidgetArea, line);

    connect(play, &QPushButton::clicked, this, [this] {
        if (timer.isActive()) return stop();
        startFrame = frame;
        clock.start();
        timer.start(1000 / scene.fps);
    });
    connect(&timer, &QTimer::timeout, this, [this] {  // clock based, so slow frames are skipped
        frame = int((startFrame + clock.elapsed() * scene.fps / 1000) % scene.frames);
        refresh();
    });
    connect(slider, &QSlider::valueChanged, this, [this](int v) { stop(); frame = v; refresh(); });
    connect(layers, &QListWidget::currentRowChanged, this, [this](int r) {
        selected = r < 0 ? -1 : int(scene.shapes.size()) - 1 - r;
        refresh();
    }, Qt::QueuedConnection);  // refresh() rebuilds the list, so not inside its own signal

    auto* file = menuBar()->addMenu("&File");
    file->addAction("New", QKeySequence::New, this, [this] { if (maybeSave()) reset({}, {}); });
    file->addAction("Open…", QKeySequence::Open, this, [this] {
        if (!maybeSave()) return;
        const auto p = QFileDialog::getOpenFileName(this, "Open", {}, "Projects (*.animproj)");
        if (!p.isEmpty()) openFile(p);
    });
    file->addAction("Save", QKeySequence::Save, this, [this] { saveFile(false); });
    file->addAction("Save as…", QKeySequence::SaveAs, this, [this] { saveFile(true); });
    file->addAction("Export PNG sequence…", this, [this] { exportFrames(); });
    file->addAction("Exit", QKeySequence::Quit, this, &QWidget::close);

    auto* edit = menuBar()->addMenu("&Edit");
    auto* undo = history.createUndoAction(this);
    undo->setShortcut(QKeySequence::Undo);
    auto* redo = history.createRedoAction(this);
    redo->setShortcut(QKeySequence::Redo);
    edit->addActions({undo, redo});
    edit->addAction("Delete shape", QKeySequence::Delete, this, [this] {
        if (selected < 0) return;
        const auto before = scene;
        scene.shapes.erase(scene.shapes.begin() + selected);
        selected = -1;
        commit(before, "Delete");
    });
    edit->addAction("Fill color…", this, [this] {
        if (selected < 0) return;
        const auto c = QColorDialog::getColor(scene.shapes[selected].color, this);
        if (!c.isValid()) return;
        const auto before = scene;
        scene.shapes[selected].color = c;
        commit(before, "Color");
    });
    edit->addAction("Animation length…", this, [this] {
        const auto before = scene;
        bool ok = false;
        const int n = QInputDialog::getInt(this, "Length", "Frames", scene.frames, 1, 100000, 1, &ok);
        if (!ok) return;
        scene.frames = n;
        commit(before, "Length");
    });

    auto* bar = addToolBar("Tools");
    bar->setObjectName("Tools");
    auto* group = new QActionGroup(this);
    const char* tools[] = {"Select", "Rectangle", "Ellipse"};
    for (int i = 0; i < 3; ++i) {
        auto* a = group->addAction(bar->addAction(tools[i], this, [this, i] { tool = Tool(i); }));
        a->setCheckable(true);
        a->setChecked(i == 0);
    }
    auto* view = createPopupMenu();  // show/hide panels and toolbar
    view->setTitle("&View");
    menuBar()->addMenu(view);
    menuBar()->addMenu("&Help")->addAction("&About", this, [this] {
        QMessageBox::about(this, "About", "AI Animation Studio " + QApplication::applicationVersion());
    });
    connect(&history, &QUndoStack::cleanChanged, this, [this](bool clean) { setWindowModified(!clean); });
    setWindowTitle("AI Animation Studio[*]");
    restoreGeometry(QSettings().value("window/geometry").toByteArray());
    restoreState(QSettings().value("window/state").toByteArray());
    refresh();
}

aas::Interp MainWindow::interp() const { return aas::Interp(interpBox->currentIndex()); }

void MainWindow::commit(const aas::Scene& before, const QString& what) {
    history.push(new Edit(*this, before, what));
}

void MainWindow::refresh() {
    const int n = int(scene.shapes.size());
    if (selected >= n) selected = -1;
    frame = std::min(frame, scene.frames - 1);
    const QSignalBlocker a(layers), b(slider);
    layers->clear();
    for (int i = n - 1; i >= 0; --i) layers->addItem(scene.shapes[i].name);
    layers->setCurrentRow(selected < 0 ? -1 : n - 1 - selected);
    slider->setRange(0, scene.frames - 1);
    slider->setValue(frame);
    bool keyed = false;
    for (int i = 0; i < aas::PropCount; ++i) {
        const QSignalBlocker block(fields[i]);
        fields[i]->setEnabled(selected >= 0);
        if (selected < 0) continue;
        fields[i]->setValue(scene.shapes[selected].at(aas::Prop(i), frame));
        keyed |= scene.shapes[selected].tracks[i].count(frame) > 0;
    }
    frameLabel->setText(QString("Frame %1 / %2%3").arg(frame).arg(scene.frames - 1).arg(keyed ? " (key)" : ""));
    canvas->update();
}

void MainWindow::reset(aas::Scene next, const QString& path) {
    stop();
    scene = std::move(next);
    filePath = path;
    frame = 0;
    selected = -1;
    history.clear();
    setWindowModified(false);
    refresh();
}

bool MainWindow::openFile(const QString& path) {
    auto r = aas::load(path);
    if (!r) { QMessageBox::warning(this, "Open failed", r.error()); return false; }
    reset(r.value(), path);
    return true;
}

bool MainWindow::saveFile(bool askPath) {
    QString path = filePath;
    if (askPath || path.isEmpty()) {
        QFileDialog d(this, "Save", {}, "Projects (*.animproj)");
        d.setAcceptMode(QFileDialog::AcceptSave);
        d.setDefaultSuffix("animproj");
        if (!d.exec()) return false;
        path = d.selectedFiles().value(0);
    }
    const auto r = aas::save(scene, path);
    if (!r) { QMessageBox::warning(this, "Save failed", r.error()); return false; }
    filePath = path;
    history.setClean();
    return true;
}

bool MainWindow::maybeSave() {
    if (history.isClean()) return true;
    const auto b = QMessageBox::question(this, "Unsaved changes", "Save your changes?",
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    return b == QMessageBox::Save ? saveFile(false) : b == QMessageBox::Discard;
}

void MainWindow::exportFrames() {
    stop();
    const QDir dir(QFileDialog::getExistingDirectory(this, "Export to"));
    if (dir.path() == ".") return;
    if (!dir.entryList({"frame_*.png"}).isEmpty()
        && QMessageBox::question(this, "Export", "Overwrite existing frames?") != QMessageBox::Yes) return;
    QProgressDialog progress("Rendering…", "Cancel", 0, scene.frames, this);
    progress.setWindowModality(Qt::WindowModal);
    for (int f = 0; f < scene.frames && !progress.wasCanceled(); ++f) {
        QImage image(scene.width, scene.height, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter p(&image);
        aas::paint(p, scene, f);
        p.end();
        const auto path = dir.filePath(QString("frame_%1.png").arg(f, 5, 10, QChar('0')));
        if (!image.save(path)) { QMessageBox::warning(this, "Export failed", path); return; }
        progress.setValue(f + 1);
    }
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (!maybeSave()) return e->ignore();
    QSettings().setValue("window/geometry", saveGeometry());
    QSettings().setValue("window/state", saveState());
    e->accept();
}
