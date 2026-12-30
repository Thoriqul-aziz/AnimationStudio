#include "app/Canvas.h"
#include "app/TrackView.h"
#include "app/CurveEditor.h"
#include "app/WaveView.h"
#include "app/Shortcuts.h"
#include "app/PluginMenu.h"
#include "ai/GoogleImage.h"
#include "core/Characters.h"
#include "core/LipSync.h"
#include "app/StoryboardDialog.h"
#include "core/Svg.h"
#include "core/Video.h"
#include "core/Movie.h"
#include <QtWidgets>
#include <QAudioOutput>
#include <QMediaPlayer>

namespace {
// Snapshot undo: simple and safe at this scene size.
class Edit : public QUndoCommand {
public:
    Edit(MainWindow& w, aas::Scene b, const QString& what)
        : QUndoCommand(what), win(w), index(w.current), before(std::move(b)), after(w.scene) {}
    void undo() override { apply(before); }
    void redo() override { apply(after); }
private:
    void apply(const aas::Scene& state) {
        win.switchTo(index);
        win.scene = state;
        win.refresh();
    }
    MainWindow& win;
    int index;
    aas::Scene before, after;
};
// Adding, deleting or reordering scenes.
class ProjectEdit : public QUndoCommand {
public:
    ProjectEdit(MainWindow& w, std::vector<aas::Scene> next, int to, const QString& what)
        : QUndoCommand(what), win(w), before(w.project()), after(std::move(next)), from(w.current), to(to) {}
    void undo() override { win.setProject(before, from); }
    void redo() override { win.setProject(after, to); }
private:
    MainWindow& win;
    std::vector<aas::Scene> before, after;
    int from, to;
};
}

void applyTheme(bool light) {
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QPalette p(light ? QColor(232, 233, 236) : QColor(52, 55, 61),
               light ? QColor(244, 245, 247) : QColor(37, 39, 44));
    const QColor text = light ? QColor(28, 30, 34) : QColor(226, 228, 232);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(role, text);
    p.setColor(QPalette::Base, light ? QColor(Qt::white) : QColor(28, 30, 34));
    p.setColor(QPalette::Highlight, QColor(72, 126, 190));
    QApplication::setPalette(p);
}

void MainWindow::showPreferences() {
    QSettings settings;
    QDialog dialog(this);
    dialog.setWindowTitle("Preferences");
    auto* form = new QFormLayout(&dialog);
    auto* theme = new QComboBox;
    theme->addItems({"Dark", "Light"});
    theme->setCurrentIndex(settings.value("theme").toString() == "light");
    auto* minutes = new QSpinBox;
    minutes->setRange(1, 30);
    minutes->setValue(autosaveTimer.interval() / 60000);
    auto* neighbours = new QSpinBox;
    neighbours->setRange(1, 5);
    neighbours->setValue(onionFrames);
    form->addRow("Theme", theme);
    form->addRow("Onion skin frames each side", neighbours);
    form->addRow("Autosave every (minutes)", minutes);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec()) return;
    const bool light = theme->currentIndex() == 1;
    settings.setValue("theme", light ? "light" : "dark");
    settings.setValue("autosaveMinutes", minutes->value());
    onionFrames = neighbours->value();
    settings.setValue("onionFrames", onionFrames);
    canvas->update();
    autosaveTimer.start(minutes->value() * 60000);
    applyTheme(light);
}

void MainWindow::setSceneSettings(int width, int height, int fps, int frames) {
    if (width == scene.width && height == scene.height && fps == scene.fps && frames == scene.frames) return;
    stop();
    const auto before = scene;
    scene.width = std::clamp(width, 1, 8192);
    scene.height = std::clamp(height, 1, 8192);
    scene.fps = std::clamp(fps, 1, 240);
    scene.frames = std::clamp(frames, 1, 100000);
    commit(before, "Scene settings");
}

void MainWindow::showSceneSettings() {
    QDialog dialog(this);
    dialog.setWindowTitle("Scene settings");
    auto* form = new QFormLayout(&dialog);
    const auto box = [&](const char* label, int value, int max) {
        auto* spin = new QSpinBox;
        spin->setRange(1, max);
        spin->setValue(value);
        form->addRow(label, spin);
        return spin;
    };
    auto* width = box("Width (pixels)", scene.width, 8192);
    auto* height = box("Height (pixels)", scene.height, 8192);
    auto* fps = box("Frames per second", scene.fps, 240);
    auto* frames = box("Length (frames)", scene.frames, 100000);
    form->addRow(new QLabel("Keyframes keep their frame numbers when the frame rate changes."));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec()) setSceneSettings(width->value(), height->value(), fps->value(), frames->value());
}

MainWindow::MainWindow() {
    resize(1280, 800);
    canvas = new Canvas(*this);
    setCentralWidget(canvas);
    layers = new QListWidget;
    slider = new QSlider(Qt::Horizontal);
    frameLabel = new QLabel;
    interpBox = new QComboBox;
    interpBox->addItems({"Constant", "Linear", "Ease in", "Ease out", "Ease in-out", "Custom Bezier"});
    interpBox->setCurrentIndex(1);

    const auto dock = [this](const QString& name, Qt::DockWidgetArea area, QWidget* w) {
        auto* d = new QDockWidget(name, this);
        d->setObjectName(name);
        d->setWidget(w);
        addDockWidget(area, d);
    };
    layers->setSelectionMode(QAbstractItemView::ExtendedSelection);
    dock("Layers", Qt::LeftDockWidgetArea, layers);

    sceneList = new QListWidget;
    auto* scenesPanel = new QWidget;
    auto* scenesLayout = new QVBoxLayout(scenesPanel);
    scenesLayout->addWidget(sceneList);
    const auto sceneButton = [&](const QString& text, auto action) {
        auto* b = new QPushButton(text);
        scenesLayout->addWidget(b);
        connect(b, &QPushButton::clicked, this, action);
    };
    sceneButton("Add scene", [this] {
        auto all = project();
        aas::Scene next;
        next.width = scene.width;
        next.height = scene.height;
        next.fps = scene.fps;
        all.insert(all.begin() + current + 1, next);
        changeScenes(all, current + 1, "Add scene");
    });
    sceneButton("Duplicate scene", [this] {
        auto all = project();
        all.insert(all.begin() + current + 1, scene);
        if (!scene.name.isEmpty()) all[current + 1].name += " copy";
        changeScenes(all, current + 1, "Duplicate scene");
    });
    sceneButton("Rename…", [this] {
        bool ok = false;
        const auto name = QInputDialog::getText(this, "Rename scene", "Name", QLineEdit::Normal, scene.name, &ok);
        if (!ok) return;
        const auto before = scene;
        scene.name = name.trimmed();
        commit(before, "Rename scene");
    });
    sceneButton("Move up", [this] {
        if (current == 0) return;
        auto all = project();
        std::swap(all[current], all[current - 1]);
        changeScenes(all, current - 1, "Move scene");
    });
    sceneButton("Delete scene", [this] {
        auto all = project();
        if (all.size() < 2) return;
        all.erase(all.begin() + current);
        changeScenes(all, std::min(current, int(all.size()) - 1), "Delete scene");
    });
    sceneButton("Transition and notes…", [this] { editTransition(); });
    dock("Scenes", Qt::LeftDockWidgetArea, scenesPanel);
    connect(sceneList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0) switchTo(row);
    }, Qt::QueuedConnection);

    auto* props = new QWidget;
    auto* form = new QFormLayout(props);
    const char* names[] = {"X", "Y", "Rotation", "Scale", "Opacity", "Blur", "Shadow", "Glow", "Brightness", "Contrast", "Saturation", "Hue"};
    for (int i = 0; i < aas::PropCount; ++i) {
        auto* f = fields[i] = new QDoubleSpinBox;
        // Minimum, maximum and step for each property, in enum order.
        constexpr double limits[aas::PropCount][3]{{-100000, 100000, 1}, {-100000, 100000, 1},
            {-100000, 100000, 1}, {0, 100000, 0.1}, {0, 1, 0.1}, {0, 100, 1}, {0, 1, 0.1}, {0, 1, 0.1},
            {-1, 1, 0.1}, {-1, 1, 0.1}, {-1, 1, 0.1}, {-180, 180, 10}};
        f->setRange(limits[i][0], limits[i][1]);
        f->setSingleStep(limits[i][2]);
        f->setKeyboardTracking(false);
        form->addRow(names[i], f);
        connect(f, &QDoubleSpinBox::valueChanged, this, [this, i](double v) {
            if (selected < 0) return;
            const auto before = scene;
            scene.shapes[selected].tracks[i][frame] = key(v);
            commit(before, "Set key");
        });
    }
    form->addRow("Easing for new keys", interpBox);
    auto* handles = new QHBoxLayout;
    for (int i = 0; i < 4; ++i) {
        auto* f = handleBoxes[i] = new QDoubleSpinBox;
        f->setRange(i % 2 ? -2 : 0, i % 2 ? 3 : 1);
        f->setSingleStep(0.05);
        f->setValue(aas::Key{}.handles[i]);
        f->setEnabled(false);
        handles->addWidget(f);
    }
    form->addRow("x1 y1 x2 y2", handles);
    connect(interpBox, &QComboBox::currentIndexChanged, this, [this](int i) {
        for (auto* f : handleBoxes) f->setEnabled(i == int(aas::Interp::Bezier));
    });
    auto* apply = new QPushButton("Apply easing to keys at this frame");
    form->addRow(apply);
    connect(apply, &QPushButton::clicked, this, [this] {
        if (selected < 0) return;
        const auto before = scene;
        bool changed = false;
        auto& s = scene.shapes[selected];
        const auto ease = [&](aas::Track& t) {
            const auto it = t.find(frame);
            if (it == t.end()) return;
            it->second = key(it->second.value);
            changed = true;
        };
        for (auto& t : s.tracks) ease(t);
        for (auto& t : s.rgb) ease(t);
        if (changed) commit(before, "Easing");
    });
    auto* colorKey = new QPushButton("Set color key…");
    form->addRow(colorKey);
    connect(colorKey, &QPushButton::clicked, this, [this] {
        if (selected < 0) return;
        const auto c = QColorDialog::getColor(scene.shapes[selected].colorAt(frame), this);
        if (c.isValid()) keyColor(c);
    });
    auto* convert = new QPushButton("Convert property…");
    form->addRow(convert);
    connect(convert, &QPushButton::clicked, this, [this] { convertProperty(); });
    auto* removeKey = new QPushButton("Remove keys at this frame");
    form->addRow(removeKey);
    connect(removeKey, &QPushButton::clicked, this, [this] {
        if (selected < 0) return;
        const auto before = scene;
        size_t n = 0;
        for (auto& t : scene.shapes[selected].tracks) n += t.erase(frame);
        for (auto& t : scene.shapes[selected].rgb) n += t.erase(frame);
        if (n) commit(before, "Remove keys");
    });
    auto* propsScroll = new QScrollArea;  // the list is taller than small screens
    propsScroll->setWidgetResizable(true);
    propsScroll->setWidget(props);
    dock("Properties", Qt::RightDockWidgetArea, propsScroll);

    auto* line = new QWidget;
    auto* column = new QVBoxLayout(line);
    auto* row = new QHBoxLayout;
    column->addLayout(row);
    trackView = new TrackView(*this);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setWidget(trackView);
    scroll->setMinimumHeight(100);
    waveView = new WaveView(*this);
    column->addWidget(waveView);
    column->addWidget(scroll);
    auto* play = new QPushButton("Play / Stop");
    row->addWidget(play);
    row->addWidget(slider, 1);
    row->addWidget(frameLabel);
    dock("Timeline", Qt::BottomDockWidgetArea, line);

    auto* graph = new QWidget;
    auto* graphLayout = new QVBoxLayout(graph);
    auto* which = new QComboBox;
    which->addItems({"X", "Y", "Rotation", "Scale", "Opacity", "Blur", "Shadow", "Glow", "Brightness", "Contrast", "Saturation", "Hue"});
    curve = new CurveEditor(*this);
    graphLayout->addWidget(which);
    graphLayout->addWidget(curve, 1);
    dock("Curves", Qt::BottomDockWidgetArea, graph);
    auto* timelineDock = findChild<QDockWidget*>("Timeline");
    tabifyDockWidget(timelineDock, findChild<QDockWidget*>("Curves"));
    timelineDock->raise();
    connect(which, &QComboBox::currentIndexChanged, this, [this](int i) {
        curve->prop = aas::Prop(i);
        curve->update();
    });

    connect(play, &QPushButton::clicked, this, [this] {
        if (timer.isActive()) return stop();
        startPlayback(frame);
    });
    connect(&timer, &QTimer::timeout, this, &MainWindow::tick);
    connect(slider, &QSlider::valueChanged, this, [this](int v) { stop(); frame = v; refresh(); });
    connect(layers, &QListWidget::currentRowChanged, this, [this](int r) {
        selected = r < 0 ? -1 : int(scene.shapes.size()) - 1 - r;
        refresh();
    }, Qt::QueuedConnection);  // refresh() rebuilds the list, so not inside its own signal

    auto* file = menuBar()->addMenu("&File");
    file->addAction("New", QKeySequence::New, this, [this] { if (maybeSave()) reset({aas::Scene{}}, {}); });
    file->addAction("Open…", QKeySequence::Open, this, [this] {
        if (!maybeSave()) return;
        const auto p = QFileDialog::getOpenFileName(this, "Open", {}, "Projects (*.animproj);;Backups (*.bak1 *.bak2 *.bak3)");
        if (!p.isEmpty()) openFile(p);
    });
    auto* recentMenu = file->addMenu("Open recent");
    connect(recentMenu, &QMenu::aboutToShow, this, [this, recentMenu] {
        recentMenu->clear();
        const auto recent = QSettings().value("recent").toStringList();
        for (const auto& path : recent) {
            auto* action = recentMenu->addAction(QDir::toNativeSeparators(path).replace("&", "&&"));
            action->setEnabled(QFile::exists(path));
            connect(action, &QAction::triggered, this, [this, path] { if (maybeSave()) openFile(path); },
                    Qt::QueuedConnection);
        }
        if (recent.isEmpty()) recentMenu->addAction("(none)")->setEnabled(false);
    });
    file->addAction("Find missing files…", this, [this] { findMissing(); });
    file->addAction("Save", QKeySequence::Save, this, [this] { saveFile(false); });
    file->addAction("Save as…", QKeySequence::SaveAs, this, [this] { saveFile(true); });
    file->addAction("Import SVG…", this, [this] {
        const auto p = QFileDialog::getOpenFileName(this, "Import SVG", {}, "SVG (*.svg)");
        if (p.isEmpty()) return;
        const auto r = aas::importSvg(p);
        if (!r) { QMessageBox::warning(this, "Import failed", r.error()); return; }
        stop();
        const auto before = scene;
        std::set<int> added;
        for (auto s : r.value().shapes) {
            added.insert(int(scene.shapes.size()));
            scene.shapes.push_back(std::move(s));
        }
        selected = added.size() > 1 ? scene.group(added, frame) : *added.begin();
        commit(before, "Import SVG");
        if (!r.value().warnings.isEmpty())
            QMessageBox::information(this, "Imported with changes", r.value().warnings.join("\n"));
    });
    file->addAction("Export frame as SVG…", this, [this] {
        const auto p = QFileDialog::getSaveFileName(this, "Export SVG", {}, "SVG (*.svg)");
        if (p.isEmpty()) return;
        const auto r = aas::exportSvg(scene, frame, p);
        if (!r) QMessageBox::warning(this, "Export failed", r.error());
    });
    file->addAction("Import audio (WAV)…", this, [this] {
        const auto p = QFileDialog::getOpenFileName(this, "Import audio", {}, "WAV (*.wav)");
        if (p.isEmpty()) return;
        const auto r = aas::readWav(p);
        if (!r) { QMessageBox::warning(this, "Import failed", r.error()); return; }
        if (scene.audio.size() >= 8) { statusBar()->showMessage("Eight tracks at most", 5000); return; }
        const auto before = scene;
        scene.audio.push_back({p});
        commit(before, "Import audio");
        statusBar()->showMessage(QString("Audio lasts %1 frames.")
            .arg(qCeil(r.value().seconds * scene.fps)), 8000);
    });
    file->addAction("Export video…", this, [this] { exportVideo(); });
    file->addAction("Export whole movie…", this, [this] { exportVideo(true); });
    file->addAction("Render all scenes to MP4…", this, [this] { renderAll(); });
    file->addAction("Export PNG sequence…", this, [this] { exportFrames(); });
    file->addAction("Exit", QKeySequence::Quit, this, &QWidget::close);

    file->insertAction(file->actions().last(), file->addAction("Import image…", this, [this] {
        const auto p = QFileDialog::getOpenFileName(this, "Import image", {}, "Images (*.png *.jpg *.jpeg)");
        if (p.isEmpty()) return;
        const QImage image(p);
        if (image.isNull()) QMessageBox::warning(this, "Import failed", "Cannot read this image");
        else addImage(image, QFileInfo(p).completeBaseName());
    }));
    auto* studio = menuBar()->addMenu("&AI Studio");
    studio->addAction("Generate image (Google)…", this, [this] { generateImage(); });
    studio->addAction("Generate voice (Google)…", this, [this] { generateSpeech(); });
    studio->addAction("Lip-sync mouth group (offline)…", this, [this] { lipSync(); });
    studio->addAction("Storyboard…", this, [this] { openStoryboard(); });
    studio->addAction("Characters…", this, [this] { editCharacter(); });
    studio->addAction("Test Google connection", this, [this] { testGoogle(); });
    studio->addAction("Storyboard model…", this, [this] { chooseStoryboardModel(); });
    studio->addAction("Google API key…", this, [this] {
        bool ok = false;
        const auto key = QInputDialog::getText(this, "Google API key",
            "Stored in Windows Credential Manager. Leave empty to remove.", QLineEdit::Password, {}, &ok);
        if (ok && !(key.trimmed().isEmpty() && aas::ai::loadKey().isEmpty()) && !aas::ai::storeKey(key.trimmed()))
            QMessageBox::warning(this, "API key", "Could not change the stored key on this system.");
    });
    auto* edit = menuBar()->addMenu("&Edit");
    auto* undo = history.createUndoAction(this);
    undo->setShortcut(QKeySequence::Undo);
    auto* redo = history.createRedoAction(this);
    redo->setShortcut(QKeySequence::Redo);
    undo->setObjectName("Undo");  // their text changes with each edit
    redo->setObjectName("Redo");
    edit->addActions({undo, redo});
    edit->addAction("Copy pose keys", QKeySequence("Ctrl+Shift+K"), this, &MainWindow::copyPose);
    edit->addAction("Paste pose keys", QKeySequence("Ctrl+Shift+V"), this, &MainWindow::pastePose);
    const auto retime = [this](bool insert) {
        stop();
        bool ok = false;
        const int limit = insert ? 100000 - scene.frames : std::min(scene.frames - frame, scene.frames - 1);
        if (limit < 1) return;
        const int count = QInputDialog::getInt(this, insert ? "Insert frames" : "Delete frames",
            QString("Number of frames at frame %1").arg(frame), 1, 1, limit, 1, &ok);
        if (!ok) return;
        const auto before = scene;
        if (insert) scene.insertFrames(frame, count);
        else scene.removeFrames(frame, count);
        commit(before, insert ? "Insert frames" : "Delete frames");
    };
    edit->addAction("Insert frames…", this, [retime] { retime(true); });
    edit->addAction("Delete frames…", this, [retime] { retime(false); });
    edit->addAction("Show or hide layer", QKeySequence("Ctrl+H"), this, &MainWindow::toggleHidden);
    edit->addAction("Lock or unlock layer", QKeySequence("Ctrl+L"), this, &MainWindow::toggleLocked);
    edit->addAction("Bring forward", QKeySequence("Ctrl+]"), this, [this] { moveLayer(1); });
    edit->addAction("Send backward", QKeySequence("Ctrl+["), this, [this] { moveLayer(-1); });
    edit->addAction("Blend mode…", this, [this] {
        if (selected < 0 || !scene.editable(selected) || scene.shapes[selected].group || scene.shapes[selected].bone)
            return statusBar()->showMessage("Select an unlocked shape", 5000);
        const QStringList names{"Normal", "Multiply", "Screen", "Overlay", "Darken", "Lighten", "Add"};
        bool ok = false;
        const auto chosen = QInputDialog::getItem(this, "Blend mode", "Mode", names,
                                                  int(scene.shapes[selected].blend), false, &ok);
        if (!ok) return;
        const auto before = scene;
        scene.shapes[selected].blend = aas::Blend(names.indexOf(chosen));
        commit(before, "Blend mode");
    });
    edit->addAction("Rename layer…", QKeySequence(Qt::Key_F2), this, &MainWindow::renameLayer);
    connect(layers, &QListWidget::itemDoubleClicked, this, [this] { renameLayer(); }, Qt::QueuedConnection);
    edit->addAction("Cut", QKeySequence::Cut, this, &MainWindow::cut);
    edit->addAction("Copy", QKeySequence::Copy, this, &MainWindow::copy);
    edit->addAction("Paste", QKeySequence::Paste, this, &MainWindow::paste);
    edit->addAction("Duplicate", QKeySequence("Ctrl+D"), this, &MainWindow::duplicate);
    edit->addAction("Delete shape", QKeySequence::Delete, this, [this] {
        if (selected < 0 || !scene.editable(selected)) return;
        const auto before = scene;
        scene.remove(selected);
        selected = -1;
        commit(before, "Delete");
    });
    edit->addAction("Group", QKeySequence("Ctrl+G"), this, [this] {
        std::set<int> members;
        for (auto* item : layers->selectedItems())
            members.insert(int(scene.shapes.size()) - 1 - layers->row(item));
        const auto before = scene;
        const int made = scene.group(members, frame);
        if (made < 0) return statusBar()->showMessage("Select layers from the same group", 5000);
        selected = made;
        commit(before, "Group");
    });
    edit->addAction("Ungroup", QKeySequence("Ctrl+Shift+G"), this, [this] {
        const auto before = scene;
        if (!scene.ungroup(selected))
            return statusBar()->showMessage("Select a group with no keyframes to ungroup", 5000);
        selected = -1;
        commit(before, "Ungroup");
    });
    edit->addAction("Attach to bone", QKeySequence("Ctrl+B"), this, [this] {
        std::vector<int> art;
        int bone = -1, bones = 0;
        for (auto* item : layers->selectedItems()) {
            const int i = int(scene.shapes.size()) - 1 - layers->row(item);
            if (scene.shapes[i].bone) { bone = i; ++bones; } else art.push_back(i);
        }
        const auto before = scene;
        bool ok = bones == 1 && !art.empty();
        for (int i : art) ok = ok && scene.attach(i, bone, frame);
        if (!ok) {
            scene = before;
            return statusBar()->showMessage("Select one unposed bone and unparented artwork", 5000);
        }
        commit(before, "Attach to bone");
    });
    edit->addAction("Bind to bones (bend)", QKeySequence("Ctrl+Shift+B"), this, [this] {
        std::vector<int> art, bones;
        for (auto* item : layers->selectedItems()) {
            const int i = int(scene.shapes.size()) - 1 - layers->row(item);
            (scene.shapes[i].bone ? bones : art).push_back(i);
        }
        const auto before = scene;
        bool ok = !art.empty();
        for (int i : art) ok = ok && scene.bind(i, bones, frame);
        if (!ok) {
            scene = before;
            return statusBar()->showMessage("Select unposed bones and unparented artwork", 5000);
        }
        commit(before, "Bind to bones");
    });
    edit->addAction("Unbind from bones", this, [this] {
        if (selected < 0 || !scene.skinned(selected)) return;
        const auto before = scene;
        scene.shapes[selected].skin.clear();
        commit(before, "Unbind");
    });
    edit->addAction("Joint limits…", this, [this] {
        if (selected < 0 || !scene.shapes[selected].bone)
            return statusBar()->showMessage("Select a bone first", 5000);
        const auto before = scene;
        auto& s = scene.shapes[selected];
        bool ok = false;
        const double lo = QInputDialog::getDouble(this, "Joint limits", "Minimum angle (degrees)",
            s.limited ? s.minAngle : -180, -360, 360, 1, &ok);
        if (!ok) return;
        const double hi = QInputDialog::getDouble(this, "Joint limits", "Maximum angle (degrees)",
            std::max(lo, s.limited ? s.maxAngle : 180), lo, 360, 1, &ok);
        if (!ok) return;
        s.limited = true;
        s.minAngle = lo;
        s.maxAngle = hi;
        commit(before, "Joint limits");
    });
    edit->addAction("Clear joint limits", this, [this] {
        if (selected < 0 || !scene.shapes[selected].limited) return;
        const auto before = scene;
        scene.shapes[selected].limited = false;
        commit(before, "Clear joint limits");
    });
    edit->addAction("Use as mask (toggle)", QKeySequence("Ctrl+M"), this, [this] {
        const int up = selected < 0 ? -1 : scene.parentIndex(selected);
        if (up < 0 || !scene.shapes[up].group || scene.shapes[selected].group || scene.shapes[selected].bone)
            return statusBar()->showMessage("Select a shape inside a group", 5000);
        const auto before = scene;
        scene.shapes[selected].mask = !scene.shapes[selected].mask;
        commit(before, "Mask");
    });
    edit->addAction("Gradient fill…", this, [this] {
        if (selected < 0) return;
        const auto& s = scene.shapes[selected];
        const auto second = QColorDialog::getColor(s.color2.isValid() ? s.color2 : QColor(Qt::white), this,
                                                   "Second color");
        if (!second.isValid()) return;
        bool ok = false;
        const int angle = QInputDialog::getInt(this, "Gradient", "Angle (90 = top to bottom)",
                                               qRound(s.gradientAngle), -360, 360, 15, &ok);
        if (!ok) return;
        const auto before = scene;
        scene.shapes[selected].color2 = second;
        scene.shapes[selected].gradientAngle = angle;
        commit(before, "Gradient");
    });
    edit->addAction("Remove gradient", this, [this] {
        if (selected < 0 || !scene.shapes[selected].color2.isValid()) return;
        const auto before = scene;
        scene.shapes[selected].color2 = QColor();
        commit(before, "Remove gradient");
    });
    edit->addAction("Convert property…", this, [this] { convertProperty(); });
    edit->addAction("Bake converters to keys", this, [this] { bakeConverters(); });
    edit->addAction("Restore erased parts", this, [this] {
        if (selected < 0 || scene.shapes[selected].erased.empty() || !scene.editable(selected)) return;
        const auto before = scene;
        scene.shapes[selected].erased.clear();
        commit(before, "Restore erased");
    });
    edit->addAction("Fill color…", this, [this] {
        if (selected < 0) return;
        const auto c = QColorDialog::getColor(scene.shapes[selected].colorAt(frame), this);
        if (!c.isValid()) return;
        if (!scene.shapes[selected].rgb[0].empty()) return keyColor(c);  // animated: key it
        const auto before = scene;
        scene.shapes[selected].color = c;
        commit(before, "Color");
    });
    edit->addAction("Scene settings…", this, [this] { showSceneSettings(); });
    edit->addAction("Keyboard shortcuts…", this, [this] { shortcuts::edit(*this); });
    edit->addAction("Preferences…", this, [this] { showPreferences(); });

    auto* bar = addToolBar("Tools");
    bar->setObjectName("Tools");
    auto* group = new QActionGroup(this);
    const char* tools[] = {"Select", "Rectangle", "Ellipse", "Pencil", "Pen", "Bone", "Polygon", "Star", "Text", "Camera", "Fill", "Eraser"};
    for (int i = 0; i < 12; ++i) {
        auto* a = group->addAction(bar->addAction(tools[i], this, [this, i] {
            canvas->finishPen(false);
            tool = Tool(i);
            bool ok = false;
            if (tool == Fill) {
                const auto chosen = QColorDialog::getColor(fillColor, this, "Fill color");
                if (chosen.isValid()) fillColor = chosen;
            } else if (tool == Eraser) {
                const int chosen = QInputDialog::getInt(this, "Eraser", "Size (pixels)", eraserSize, 1, 1000, 1, &ok);
                if (ok) eraserSize = chosen;
            } else if (tool == Polygon || tool == Star) {
                int& count = tool == Star ? starPoints : polygonSides;
                const int chosen = QInputDialog::getInt(this, "Shape", tool == Star ? "Star points" : "Sides",
                                                        count, 3, 50, 1, &ok);
                if (ok) count = chosen;
            }
            canvas->update();
        }));
        a->setCheckable(true);
        a->setChecked(i == 0);
    }
    onionFrames = std::clamp(QSettings().value("onionFrames", 2).toInt(), 1, 5);
    auto* view = createPopupMenu();  // show/hide panels and toolbar
    view->setTitle("&View");
    menuBar()->addMenu(view);
    view->addSeparator();
    auto* through = view->addAction("View through camera");
    through->setShortcut(QKeySequence("Ctrl+Shift+C"));
    through->setCheckable(true);
    connect(through, &QAction::toggled, this, [this](bool on) { throughCamera = on; canvas->update(); });
    view->addAction("Remove camera keys at this frame", this, [this] {
        const auto before = scene;
        size_t n = 0;
        for (auto& track : scene.cameraTracks) n += track.erase(frame);
        if (n) commit(before, "Remove camera keys");
    });
    view->addAction("Reset camera", this, [this] {
        if (scene.cameraKeys().empty()) return;
        const auto before = scene;
        for (auto& track : scene.cameraTracks) track.clear();
        commit(before, "Reset camera");
    });
    previewDivisor = std::clamp(QSettings().value("previewDivisor", 1).toInt(), 1, 4);
    auto* quality = view->addMenu("Preview quality");
    auto* choices = new QActionGroup(this);
    for (const auto& [label, divisor] : {std::pair("Full", 1), std::pair("Half", 2), std::pair("Quarter", 4)}) {
        auto* action = choices->addAction(quality->addAction(label));
        action->setCheckable(true);
        action->setChecked(divisor == previewDivisor);
        connect(action, &QAction::triggered, this, [this, divisor] {
            previewDivisor = divisor;
            QSettings().setValue("previewDivisor", divisor);
            canvas->clearCache();
            canvas->update();
        });
    }
    gridSpacing = std::clamp(QSettings().value("gridSpacing", 50).toInt(), 5, 1000);
    const auto toggle = [&](const QString& name, const QString& keys, bool& flag) {
        auto* action = view->addAction(name);
        action->setShortcut(QKeySequence(keys));
        action->setCheckable(true);
        connect(action, &QAction::toggled, this, [this, &flag](bool on) { flag = on; canvas->update(); });
    };
    toggle("Grid", "Ctrl+'", showGrid);
    toggle("Snap to grid and guides", "Ctrl+;", snapping);
    view->addAction("Grid spacing…", this, [this] {
        bool ok = false;
        const int value = QInputDialog::getInt(this, "Grid", "Spacing (pixels)", gridSpacing, 5, 1000, 5, &ok);
        if (!ok) return;
        gridSpacing = value;
        QSettings().setValue("gridSpacing", value);
        canvas->update();
    });
    for (const bool vertical : {true, false})
        view->addAction(vertical ? "Add vertical guide" : "Add horizontal guide", this, [this, vertical] {
            addGuide(vertical, (vertical ? scene.width : scene.height) / 2.0);
        });
    view->addAction("Clear guides", this, [this] {
        const auto before = scene;
        scene.verticalGuides.clear();
        scene.horizontalGuides.clear();
        commit(before, "Clear guides");
    });
    auto* skin = view->addAction("Onion skin");
    skin->setShortcut(QKeySequence("Ctrl+Shift+O"));
    skin->setCheckable(true);
    connect(skin, &QAction::toggled, this, [this](bool on) { onion = on; canvas->update(); });
    auto* character = menuBar()->addMenu("&Character");
    character->addAction("Save expression…", this, [this] { saveExpression(); });
    character->addAction("Apply expression…", this, [this] { useExpression(false); });
    character->addAction("Delete expression…", this, [this] { useExpression(true); });
    character->addSeparator();
    character->addAction("Save character rig…", this, [this] { saveCharacterRig(); });
    character->addAction("Insert character rig…", this, [this] { insertCharacterRig(); });
    pluginui::fill(*this, menuBar()->addMenu("&Plugins"));
    menuBar()->addMenu("&Help")->addAction("&About", this, [this] {
        QMessageBox::about(this, "About", "AI Animation Studio " + QApplication::applicationVersion());
    });
    connect(&history, &QUndoStack::indexChanged, this, [this] { canvas->clearCache(); });
    connect(&history, &QUndoStack::cleanChanged, this, [this](bool clean) { setWindowModified(!clean); });
    setWindowTitle("AI Animation Studio[*]");
    recovery = std::make_unique<aas::RecoveryStore>(
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/recovery");
    connect(&autosaveTimer, &QTimer::timeout, this, &MainWindow::autosave);
    autosaveTimer.start(std::clamp(QSettings().value("autosaveMinutes", 1).toInt(), 1, 30) * 60000);
    shortcuts::load(*this);
    restoreGeometry(QSettings().value("window/geometry").toByteArray());
    restoreState(QSettings().value("window/state").toByteArray());
    refresh();
}

aas::Key MainWindow::key(double value) const {
    aas::Key k{value, aas::Interp(interpBox->currentIndex())};
    for (int i = 0; i < 4; ++i) k.handles[i] = handleBoxes[i]->value();
    return k;
}

void MainWindow::keyColor(const QColor& c) {
    const auto before = scene;
    auto& rgb = scene.shapes[selected].rgb;
    const int channels[] = {c.red(), c.green(), c.blue()};
    for (int i = 0; i < 3; ++i) rgb[i][frame] = key(channels[i]);
    commit(before, "Color key");
}

void MainWindow::commit(const aas::Scene& before, const QString& what) {
    history.push(new Edit(*this, before, what));
}

void MainWindow::copy() {
    if (selected < 0) return;
    clipboard.clear();
    for (int i : scene.subtree(selected)) clipboard.push_back(scene.shapes[i]);
}

void MainWindow::cut() {
    if (selected < 0 || !scene.editable(selected)) return;
    copy();
    const auto before = scene;
    const auto all = scene.subtree(selected);
    for (auto it = all.rbegin(); it != all.rend(); ++it) scene.shapes.erase(scene.shapes.begin() + *it);
    scene.pruneSkin();
    selected = -1;
    commit(before, "Cut");
}

void MainWindow::paste() {
    if (clipboard.empty()) return;
    auto parts = clipboard;
    std::set<int> ids;
    for (const auto& s : parts) if (s.id) ids.insert(s.id);
    for (auto& s : parts) {
        if (!ids.count(s.parent)) s.parent = 0;  // lands at top level
        std::erase_if(s.skin, [&](int id) { return !ids.count(id); });
    }
    const auto before = scene;
    selected = scene.insert(std::move(parts), int(scene.shapes.size()));
    commit(before, "Paste");
}

void MainWindow::duplicate() {
    if (selected < 0) return;
    const auto all = scene.subtree(selected);
    std::vector<aas::Shape> parts;
    for (int i : all) {
        parts.push_back(scene.shapes[i]);
        if (i == selected) parts.back().name += " copy";
    }
    const auto before = scene;
    selected = scene.insert(std::move(parts), all.back() + 1);
    commit(before, "Duplicate");
}

void MainWindow::switchTo(int index) {
    if (index == current || index < 0 || index >= int(shots.size())) return;
    stop();
    canvas->cancelPen();
    shots[current] = scene;
    current = index;
    scene = shots[current];
    frame = 0;
    selected = -1;
    refresh();
}

std::vector<aas::Scene> MainWindow::project() const {
    auto all = shots;
    all[current] = scene;
    return all;
}

void MainWindow::setProject(std::vector<aas::Scene> next, int index) {
    stop();
    canvas->clearCache();
    canvas->cancelPen();
    shots = std::move(next);
    current = index;
    scene = shots[current];
    frame = 0;
    selected = -1;
    refresh();
}

void MainWindow::changeScenes(std::vector<aas::Scene> next, int index, const QString& what) {
    history.push(new ProjectEdit(*this, std::move(next), index, what));
}

void MainWindow::startPlayback(int from) {
    canvas->clearCache();  // anything may have changed since the last run
    startFrame = from;
    shownFrames = 0;
    rateClock.start();
    clock.start();
    for (auto& v : voices) {
        v.player->stop();
        v.started = false;
    }
    startSound(qint64(from) * 1000 / scene.fps);
    timer.start(1000 / scene.fps);
}

void MainWindow::syncVoices() {
    while (voices.size() < scene.audio.size()) {
        auto* player = new QMediaPlayer(this);
        player->setAudioOutput(new QAudioOutput(player));
        voices.push_back({player});
    }
    while (voices.size() > scene.audio.size()) {
        voices.back().player->stop();
        voices.back().player->deleteLater();
        voices.pop_back();
    }
    for (size_t i = 0; i < voices.size(); ++i) {
        const auto url = QUrl::fromLocalFile(scene.audio[i].path);
        if (voices[i].player->source() != url) voices[i].player->setSource(url);
    }
}

void MainWindow::startSound(qint64 ms) {
    for (size_t i = 0; i < voices.size(); ++i) {
        const auto& track = scene.audio[i];
        auto* player = voices[i].player;
        const qint64 into = ms - qint64(track.start) * 1000 / scene.fps;
        if (into < 0) continue;
        const double seconds = into / 1000.0;
        const double total = player->duration() > 0 ? track.length(player->duration() / 1000.0) : 1e9;
        player->audioOutput()->setVolume(float(track.gain(seconds, total)));
        if (seconds >= total) {
            player->pause();
            voices[i].started = true;
        } else if (!voices[i].started) {
            voices[i].started = true;
            player->setPosition(into + qint64(track.trimIn * 1000));
            player->play();
        }
    }
}

void MainWindow::stop() {
    timer.stop();
    for (auto& v : voices) v.player->pause();
}

void MainWindow::tick() {
    qint64 ms = qint64(startFrame) * 1000 / scene.fps + clock.elapsed();
    startSound(ms);
    // The first audible track leads the clock; the others are pulled to it.
    bool led = false;
    for (size_t i = 0; i < voices.size(); ++i) {
        auto* player = voices[i].player;
        if (player->playbackState() != QMediaPlayer::PlayingState || player->position() <= 0) continue;
        // Timeline milliseconds = player position + offset.
        const qint64 offset = qint64(scene.audio[i].start) * 1000 / scene.fps
            - qint64(scene.audio[i].trimIn * 1000);
        if (std::abs(player->position() + offset - ms) > 80) {
            if (led) player->setPosition(ms - offset);
            else {
                ms = player->position() + offset;
                startFrame = int(ms * scene.fps / 1000);
                clock.restart();
            }
        }
        led = true;
    }
    const int next = int(ms * scene.fps / 1000);  // clock based, so slow frames are skipped
    if (next >= scene.frames) {  // loop, restarting the sound with the picture
        startPlayback(0);
        frame = 0;
    } else {
        if (next != frame) ++shownFrames;
        frame = next;
    }
    if (rateClock.elapsed() >= 1000) {
        statusBar()->showMessage(QString("Playing: %1 of %2 frames per second")
            .arg(qRound(shownFrames * 1000.0 / rateClock.restart())).arg(scene.fps), 1500);
        shownFrames = 0;
    }
    refresh();
}

bool MainWindow::askText(aas::Shape& shape) {
    QDialog dialog(this);
    dialog.setWindowTitle("Text");
    auto* form = new QFormLayout(&dialog);
    auto* words = new QPlainTextEdit(shape.text);
    auto* family = new QFontComboBox;
    if (!shape.font.isEmpty()) family->setCurrentFont(QFont(shape.font));
    auto* size = new QSpinBox;
    size->setRange(4, 2000);
    size->setValue(shape.textSize);
    form->addRow("Words", words);
    form->addRow("Font", family);
    form->addRow("Size (pixels)", size);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec() || words->toPlainText().trimmed().isEmpty()) return false;
    shape.text = words->toPlainText().left(5000);
    shape.font = family->currentFont().family();
    shape.textSize = size->value();
    return true;
}

void MainWindow::addText(const QString& text, QPointF at, const QString& family, int size) {
    if (text.trimmed().isEmpty()) return;
    aas::Shape s;
    s.text = text.left(5000);
    s.font = family.isEmpty() ? font().family() : family;
    s.textSize = size;
    s.color = Qt::black;
    s.name = "Text: " + text.simplified().left(20);
    s.tracks[aas::X][frame] = key(at.x());
    s.tracks[aas::Y][frame] = key(at.y());
    const auto before = scene;
    scene.shapes.push_back(s);
    selected = int(scene.shapes.size()) - 1;
    commit(before, "Add text");
}

void MainWindow::copyPose() {
    if (selected < 0) return;
    poses.clear();
    for (int i : scene.subtree(selected)) poses.push_back(scene.shapes[i].pose(frame));
    statusBar()->showMessage(QString("Pose copied from frame %1").arg(frame), 4000);
}

void MainWindow::pastePose() {
    if (selected < 0 || poses.empty()) return;
    const auto all = scene.subtree(selected);
    const bool editable = std::all_of(all.begin(), all.end(), [&](int i) { return scene.editable(i); });
    if (all.size() != poses.size() || !editable)
        return statusBar()->showMessage("Select an unlocked layer with the same structure as the copied one", 5000);
    const auto before = scene;
    for (size_t k = 0; k < all.size(); ++k) scene.shapes[all[k]].setPose(frame, poses[k]);
    commit(before, "Paste pose");
}

void MainWindow::rememberFile(const QString& path) {
    if (path.contains(".bak")) return;
    QSettings settings;
    auto recent = settings.value("recent").toStringList();
    const auto full = QFileInfo(path).absoluteFilePath();
    recent.removeAll(full);
    recent.prepend(full);
    settings.setValue("recent", QStringList(recent.mid(0, 8)));
}

void MainWindow::findMissing() {
    auto all = project();
    const auto missing = aas::missingAssets(all);
    if (missing.isEmpty()) return statusBar()->showMessage("No files are missing", 5000);
    const auto folder = QFileDialog::getExistingDirectory(this,
        QString("Choose a folder to search for %1 missing file(s)").arg(missing.size()));
    if (folder.isEmpty()) return;
    const int found = aas::relinkAssets(all, folder);
    if (found) changeScenes(std::move(all), current, "Relink files");
    QMessageBox::information(this, "Missing files", QString("Found %1 of %2.").arg(found).arg(missing.size()));
}

void MainWindow::convertProperty() {
    if (selected < 0 || !scene.editable(selected))
        return statusBar()->showMessage("Select an unlocked layer first", 5000);
    QDialog dialog(this);
    dialog.setWindowTitle("Convert property");
    auto* form = new QFormLayout(&dialog);
    auto* property = new QComboBox;
    property->addItems({"X", "Y", "Rotation", "Scale", "Opacity", "Blur", "Shadow", "Glow",
                        "Brightness", "Contrast", "Saturation", "Hue"});
    auto* type = new QComboBox;
    type->addItems({"None (remove)", "Sine wave", "Random", "Time loop", "Linear", "Stepped"});
    form->addRow("Property", property);
    form->addRow("Converter", type);
    std::array<QLabel*, 3> labels{};
    std::array<QDoubleSpinBox*, 3> values{};
    for (int i = 0; i < 3; ++i) {
        labels[i] = new QLabel;
        values[i] = new QDoubleSpinBox;
        values[i]->setRange(-100000, 100000);
        values[i]->setDecimals(3);
        form->addRow(labels[i], values[i]);
    }
    // Field names and starting values for each converter type.
    const auto show = [&](int choice) {
        static const char* names[6][3]{{"", "", ""}, {"Size (+/-)", "Period (frames)", "Phase (degrees)"},
            {"Size (+/-)", "New value every (frames)", "Seed"}, {"First frame", "Length (frames)", ""},
            {"Change per frame", "", ""}, {"Hold each value (frames)", "", ""}};
        const double starts[6][3]{{0, 0, 0}, {10, double(scene.fps), 0}, {10, 6, 1}, {0, double(scene.fps), 0},
                                  {1, 0, 0}, {3, 0, 0}};
        const auto& converters = scene.shapes[selected].converters;
        const auto found = converters.find(property->currentIndex());
        const bool same = found != converters.end() && found->second.type == choice - 1;
        const double saved[]{same ? found->second.a : 0, same ? found->second.b : 0, same ? found->second.c : 0};
        for (int i = 0; i < 3; ++i) {
            const bool used = *names[choice][i] != 0;
            labels[i]->setText(names[choice][i]);
            labels[i]->setVisible(used);
            values[i]->setVisible(used);
            values[i]->setValue(same ? saved[i] : starts[choice][i]);
        }
    };
    const auto load = [&] {
        const auto found = scene.shapes[selected].converters.find(property->currentIndex());
        type->setCurrentIndex(found == scene.shapes[selected].converters.end() ? 0 : found->second.type + 1);
        show(type->currentIndex());
    };
    connect(property, &QComboBox::currentIndexChanged, &dialog, load);
    connect(type, &QComboBox::currentIndexChanged, &dialog, show);
    load();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec()) return;
    const auto before = scene;
    auto& converters = scene.shapes[selected].converters;
    if (type->currentIndex() == 0) converters.erase(property->currentIndex());
    else converters[property->currentIndex()] = {type->currentIndex() - 1, values[0]->value(),
                                                 values[1]->value(), values[2]->value()};
    commit(before, "Convert property");
}

void MainWindow::bakeConverters() {
    if (selected < 0 || !scene.editable(selected) || scene.shapes[selected].converters.empty())
        return statusBar()->showMessage("Select an unlocked layer that has converters", 5000);
    const auto before = scene;
    scene.shapes[selected].bakeConverters(scene.frames);
    commit(before, "Bake converters");
}

void MainWindow::saveExpression() {
    if (selected < 0) return statusBar()->showMessage("Select the face or character group first", 5000);
    bool ok = false;
    const auto name = QInputDialog::getText(this, "Save expression", "Name (for example Smile)",
                                            QLineEdit::Normal, {}, &ok).trimmed().left(80);
    if (!ok || name.isEmpty()) return;
    const auto before = scene;
    scene.saveExpression(selected, name, frame);
    commit(before, "Save expression");
}

void MainWindow::useExpression(bool remove) {
    QStringList names;
    if (selected >= 0)
        for (const auto& e : scene.shapes[selected].expressions) names << e.name;
    if (names.isEmpty()) return statusBar()->showMessage("The selected layer has no saved expressions", 5000);
    bool ok = false;
    const auto name = QInputDialog::getItem(this, remove ? "Delete expression" : "Apply expression",
                                            "Expression", names, 0, false, &ok);
    if (!ok) return;
    const auto before = scene;
    if (remove)
        std::erase_if(scene.shapes[selected].expressions, [&](const aas::Expression& e) { return e.name == name; });
    else {
        const auto parts = scene.subtree(selected);
        if (!std::all_of(parts.begin(), parts.end(), [&](int i) { return scene.editable(i); })
            || !scene.applyExpression(selected, name, frame))
            return statusBar()->showMessage("Parts are locked, hidden, added or removed since saving", 5000);
    }
    commit(before, remove ? "Delete expression" : "Apply expression");
}

void MainWindow::saveCharacterRig() {
    if (selected < 0) return statusBar()->showMessage("Select the character's group or root bone first", 5000);
    QFileDialog d(this, "Save character rig", {}, "Character rig (*.rig)");
    d.setAcceptMode(QFileDialog::AcceptSave);
    d.setDefaultSuffix("rig");
    if (!d.exec()) return;
    const auto r = aas::saveRig(scene.rig(selected, frame), d.selectedFiles().value(0));
    if (!r) QMessageBox::warning(this, "Save rig", r.error());
}

void MainWindow::insertCharacterRig() {
    const auto path = QFileDialog::getOpenFileName(this, "Insert character rig", {}, "Character rig (*.rig)");
    if (path.isEmpty()) return;
    const auto r = aas::load(path);
    if (!r || r.value().shapes.empty()) {
        QMessageBox::warning(this, "Insert rig", r ? QString("The rig is empty") : r.error());
        return;
    }
    stop();
    const auto before = scene;
    selected = scene.insert(r.value().shapes, int(scene.shapes.size()));
    commit(before, "Insert rig");
}

void MainWindow::toggleHidden() {
    if (selected < 0) return;
    const auto before = scene;
    scene.shapes[selected].hidden = !scene.shapes[selected].hidden;
    commit(before, "Show or hide");
}

void MainWindow::toggleLocked() {
    if (selected < 0) return;
    const auto before = scene;
    scene.shapes[selected].locked = !scene.shapes[selected].locked;
    commit(before, "Lock or unlock");
}

void MainWindow::moveLayer(int step) {
    if (selected < 0 || !scene.editable(selected)) return;
    const auto before = scene;
    const int previous = selected;
    selected = scene.reorder(selected, step);
    if (selected != previous) commit(before, "Reorder");
}

void MainWindow::renameLayer() {
    if (selected < 0) return;
    bool ok = false;
    const auto name = QInputDialog::getText(this, "Rename layer", "Name", QLineEdit::Normal,
                                            scene.shapes[selected].name, &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    const auto before = scene;
    scene.shapes[selected].name = name.left(80);
    commit(before, "Rename layer");
}

void MainWindow::setCamera(QPointF pan, double zoom) {
    const double values[]{pan.x(), pan.y(), zoom};
    for (int i = 0; i < 3; ++i) scene.cameraTracks[i][frame] = key(values[i]);
    refresh();
}

void MainWindow::fill(int shape) {
    if (shape < 0) return;
    selected = shape;
    if (!scene.shapes[shape].rgb[0].empty()) return keyColor(fillColor);  // animated color: key it
    const auto before = scene;
    scene.shapes[shape].color = fillColor;
    commit(before, "Fill");
}

void MainWindow::addGuide(bool vertical, double position) {
    const auto before = scene;
    (vertical ? scene.verticalGuides : scene.horizontalGuides).push_back(position);
    commit(before, "Add guide");
}

void MainWindow::editTransition() {
    QDialog dialog(this);
    dialog.setWindowTitle("Transition and notes");
    auto* form = new QFormLayout(&dialog);
    auto* type = new QComboBox;
    type->addItems({"Cut", "Fade through black", "Cross dissolve"});
    type->setCurrentIndex(int(scene.transition));
    auto* length = new QSpinBox;
    length->setRange(0, 2000);
    length->setValue(scene.transitionFrames);
    auto* notes = new QPlainTextEdit(scene.notes);
    form->addRow("Comes in with", type);
    form->addRow("Transition length (frames)", length);
    form->addRow("Notes", notes);
    form->addRow(new QLabel("Transitions appear in File > Export whole movie."));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec()) return;
    const auto before = scene;
    scene.transition = aas::Transition(type->currentIndex());
    scene.transitionFrames = length->value();
    scene.notes = notes->toPlainText().left(20000);
    commit(before, "Transition and notes");
}

void MainWindow::refresh() {
    syncVoices();
    {
        const QSignalBlocker block(sceneList);
        sceneList->clear();
        for (int i = 0; i < int(shots.size()); ++i) {
            const auto& name = i == current ? scene.name : shots[i].name;
            sceneList->addItem(name.isEmpty() ? QString("Scene %1").arg(i + 1) : name);
            sceneList->item(i)->setToolTip(i == current ? scene.notes : shots[i].notes);
        }
        sceneList->setCurrentRow(current);
    }
    const int n = int(scene.shapes.size());
    if (selected >= n) selected = -1;
    frame = std::min(frame, scene.frames - 1);
    const QSignalBlocker a(layers), b(slider);
    QStringList names;
    for (int i = n - 1; i >= 0; --i) names << QString(2 * scene.depth(i), ' ') + scene.shapes[i].name + (scene.isMask(i) ? " (mask)" : "")
        + (scene.shapes[i].hidden ? " (hidden)" : "") + (scene.shapes[i].locked ? " (locked)" : "");
    bool same = layers->count() == n;
    for (int r = 0; same && r < n; ++r) same = layers->item(r)->text() == names[r];
    if (!same) { layers->clear(); layers->addItems(names); }  // else keep the multi-selection
    const int current = selected < 0 ? -1 : n - 1 - selected;
    if (!same || layers->currentRow() != current) layers->setCurrentRow(current);
    if (current < 0) layers->clearSelection();  // no stale members for Group
    slider->setRange(0, scene.frames - 1);
    slider->setValue(frame);
    bool keyed = false;
    for (int i = 0; i < aas::PropCount; ++i) {
        const QSignalBlocker block(fields[i]);
        fields[i]->setEnabled(selected >= 0 && scene.editable(selected) && (i < aas::Blur
            || (!scene.shapes[selected].group && !scene.shapes[selected].bone)));
        if (selected < 0) continue;
        const bool converted = scene.shapes[selected].converters.count(i) > 0;
        fields[i]->setPrefix(converted ? "~ " : "");  // computed: the field edits the keyframed base
        fields[i]->setValue(scene.shapes[selected].base(aas::Prop(i), frame));
        keyed |= scene.shapes[selected].tracks[i].count(frame) > 0;
    }
    if (selected >= 0) keyed |= scene.shapes[selected].rgb[0].count(frame) > 0;
    frameLabel->setText(QString("Frame %1 / %2%3").arg(frame).arg(scene.frames - 1).arg(keyed ? " (key)" : ""));
    canvas->update();
    trackView->setMinimumHeight((n + 1) * TrackView::kRow);
    trackView->update();
    curve->update();
    waveView->sync();
}

void MainWindow::reset(std::vector<aas::Scene> next, const QString& path) {
    recovery->discard();  // the old project was saved or deliberately dropped
    filePath = path;
    history.clear();
    setWindowModified(false);
    setProject(std::move(next), 0);
}

void MainWindow::autosave() {
    if (history.isClean()) return recovery->discard();
    const auto r = recovery->write(project(), filePath);
    if (!r) statusBar()->showMessage("Autosave failed: " + r.error(), 10000);
}

void MainWindow::offerRecovery() {
    for (const auto& entry : recovery->orphans()) {
        const auto name = entry.original.isEmpty() ? QString("an unsaved project") : entry.original;
        const auto answer = QMessageBox::question(this, "Recover work",
            "The app closed with unsaved changes to " + name + " ("
                + QFileInfo(entry.file).lastModified().toString("yyyy-MM-dd HH:mm") + "). Restore them?",
            QMessageBox::Yes | QMessageBox::Discard | QMessageBox::Cancel);
        if (answer == QMessageBox::Discard) { aas::RecoveryStore::remove(entry); continue; }
        if (answer != QMessageBox::Yes) continue;  // keep it for next time
        const auto r = aas::loadProject(entry.file);
        if (!r) { QMessageBox::warning(this, "Recovery failed", r.error() + "\n" + entry.file); continue; }
        reset(r.value(), entry.original);
        history.resetClean();
        setWindowModified(true);
        if (recovery->write(project(), filePath)) aas::RecoveryStore::remove(entry);
        return;
    }
}

bool MainWindow::openFile(const QString& path) {
    auto r = aas::loadProject(path);
    if (!r) { QMessageBox::warning(this, "Open failed", r.error()); return false; }
    reset(r.value(), path);
    rememberFile(path);
    if (const auto missing = aas::missingAssets(r.value()); !missing.isEmpty())
        statusBar()->showMessage(QString("%1 file(s) missing. Use File > Find missing files.").arg(missing.size()));
    return true;
}

bool MainWindow::saveFile(bool askPath) {
    canvas->finishPen(false);  // include a path still being drawn
    QString path = filePath;
    if (askPath || path.isEmpty()) {
        QFileDialog d(this, "Save", {}, "Projects (*.animproj)");
        d.setAcceptMode(QFileDialog::AcceptSave);
        d.setDefaultSuffix("animproj");
        if (!d.exec()) return false;
        path = d.selectedFiles().value(0);
    }
    aas::rotateBackups(path);
    const auto r = aas::saveProject(project(), path);
    if (!r) { QMessageBox::warning(this, "Save failed", r.error()); return false; }
    filePath = path;
    history.setClean();
    rememberFile(path);
    recovery->discard();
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
    const bool transparent = QMessageBox::question(this, "Export", "Transparent background?",
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    QProgressDialog progress("Rendering…", "Cancel", 0, scene.frames, this);
    progress.setWindowModality(Qt::WindowModal);
    const auto r = aas::exportPng(scene, dir.path(), [&](int done) {
        progress.setValue(done);
        return !progress.wasCanceled();
    }, transparent);
    if (!r) QMessageBox::warning(this, "Export failed", r.error());
}

QString MainWindow::findFfmpeg() { return findTool("ffmpeg"); }

QString MainWindow::findTool(const QString& name) {
    QSettings settings;
    QString path = settings.value(name).toString();
    if (!QFileInfo(path).isExecutable()) path = QStandardPaths::findExecutable(name);
    if (path.isEmpty()) path = QFileDialog::getOpenFileName(this, "Locate the " + name + " program");
    if (QFileInfo(path).isExecutable()) settings.setValue(name, path);
    return path;
}

void MainWindow::renderAll() {
    stop();
    const QString ffmpeg = findFfmpeg();
    if (ffmpeg.isEmpty()) return;
    const QString folder = QFileDialog::getExistingDirectory(this, "Render all scenes to");
    if (folder.isEmpty()) return;
    auto jobs = aas::queueScenes(project(), folder);
    for (const auto& job : jobs)
        if (QFile::exists(job.output)) {
            if (QMessageBox::question(this, "Render", "Overwrite existing videos?") != QMessageBox::Yes) return;
            break;
        }
    std::vector<int> before{0};
    for (const auto& job : jobs) before.push_back(before.back() + job.scene.frames + 1);
    QProgressDialog progress("Rendering…", "Cancel", 0, before.back(), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    const int done = aas::renderQueue(jobs, ffmpeg, [&](int job, int frames) {
        progress.setLabelText(QString("Scene %1 of %2").arg(job + 1).arg(jobs.size()));
        progress.setValue(before[job] + frames);
        QApplication::processEvents();
        return !progress.wasCanceled();
    });
    QStringList report;
    for (const auto& job : jobs) report << QFileInfo(job.output).fileName() + ": " + job.status.left(200);
    progress.close();
    QMessageBox box(QMessageBox::Information, "Render finished",
                    QString("%1 of %2 videos rendered").arg(done).arg(jobs.size()), QMessageBox::Ok, this);
    box.setDetailedText(report.join('\n'));
    box.exec();
}

bool MainWindow::addImage(const QImage& image, const QString& name) {
    if (filePath.isEmpty() && !saveFile(true)) return false;  // assets live beside the project
    const QDir folder = QFileInfo(filePath).absoluteDir();
    folder.mkpath("assets/images");
    const auto path = folder.filePath("assets/images/"
        + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmsszzz") + ".png");
    if (!image.save(path)) { QMessageBox::warning(this, "Image", "Cannot write " + path); return false; }
    aas::Shape s;
    s.name = name.left(40);
    s.image = path;
    s.pixels = image;
    s.size = image.size().scaled(std::min(image.width(), scene.width), std::min(image.height(), scene.height),
                                 Qt::KeepAspectRatio);
    s.tracks[aas::X][frame] = key(scene.width / 2.0);
    s.tracks[aas::Y][frame] = key(scene.height / 2.0);
    const auto before = scene;
    scene.shapes.push_back(s);
    selected = int(scene.shapes.size()) - 1;
    commit(before, "Add image");
    return true;
}

QNetworkReply* MainWindow::await(QNetworkReply* reply) {
    if (!reply) return nullptr;
    QWidget* above = QApplication::activeModalWidget();
    QProgressDialog progress("Waiting for Google…", "Cancel", 0, 0, above ? above : this);
    progress.setWindowModality(Qt::WindowModal);
    connect(&progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    QElapsedTimer waited;
    waited.start();
    QTimer second;
    connect(&second, &QTimer::timeout, &progress, [&] {
        progress.setLabelText(QString("Waiting for Google… %1 s").arg(waited.elapsed() / 1000));
    });
    second.start(1000);
    QEventLoop loop;
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    progress.show();
    loop.exec();
    reply->deleteLater();
    return progress.wasCanceled() ? nullptr : reply;
}

void MainWindow::testGoogle() {
    const auto key = aas::ai::loadKey();
    if (key.isEmpty()) {
        QMessageBox::information(this, "AI", "Set your Google API key in the AI Studio menu first.");
        return;
    }
    if (!network) network = new QNetworkAccessManager(this);
    auto* reply = await(aas::ai::requestModels(*network, key));
    if (!reply) return;
    const auto models = aas::ai::readModels(*reply);
    if (!models) { QMessageBox::warning(this, "Connection failed", models.error()); return; }
    QStringList report{"Connected. Models used by this app:"};
    const std::pair<const char*, QString> wanted[]{
        {"Images", QSettings().value("google/model", aas::ai::ImageRequest{}.model).toString()},
        {"Voice", aas::ai::SpeechRequest{}.model}, {"Storyboard", QSettings().value("google/textModel", aas::ai::StoryboardRequest{}.model).toString()}};
    for (const auto& [use, model] : wanted)
        report << QString("%1: %2 (%3)").arg(use, model, models.value().contains(model) ? "listed" : "NOT listed");
    report << "" << "Listing a model does not prove that billing or quota allow using it.";
    QMessageBox::information(this, "Google connection", report.join('\n'));
}

void MainWindow::chooseStoryboardModel() {
    const auto key = aas::ai::loadKey();
    if (key.isEmpty()) {
        QMessageBox::information(this, "AI", "Set your Google API key in the AI Studio menu first.");
        return;
    }
    if (!network) network = new QNetworkAccessManager(this);
    auto* reply = await(aas::ai::requestModels(*network, key));
    if (!reply) return;
    const auto models = aas::ai::readModels(*reply);
    if (!models) { QMessageBox::warning(this, "Storyboard model", models.error()); return; }
    static const QRegularExpression other("tts|image|embedding|live|audio|robotics|computer");
    QStringList names;
    for (const auto& name : models.value())
        if (name.startsWith("gemini-") && !name.contains(other)) names << name;
    if (names.isEmpty()) { QMessageBox::warning(this, "Storyboard model", "No text models are listed"); return; }
    const auto current = QSettings().value("google/textModel", aas::ai::StoryboardRequest{}.model).toString();
    bool ok = false;
    const auto chosen = QInputDialog::getItem(this, "Storyboard model",
        "Text model (names with \"lite\" are lighter; prices differ)", names,
        std::max<int>(0, int(names.indexOf(current))), false, &ok);
    if (ok) QSettings().setValue("google/textModel", chosen);
}

void MainWindow::generateSpeech() {
    stop();
    aas::ai::SpeechRequest request;
    request.apiKey = aas::ai::loadKey();
    if (request.apiKey.isEmpty()) {
        QMessageBox::information(this, "AI", "Set your Google API key in the AI Studio menu first.");
        return;
    }
    if (scene.audio.size() >= 8) { statusBar()->showMessage("Eight audio tracks at most", 5000); return; }
    if (filePath.isEmpty() && !saveFile(true)) return;  // ask before spending money
    QDialog dialog(this);
    dialog.setWindowTitle("Generate voice");
    auto* form = new QFormLayout(&dialog);
    auto* text = new QPlainTextEdit(lastLine);
    form->addRow("Words to speak", text);
    auto* voice = new QComboBox;
    voice->addItems(QString("Zephyr Puck Charon Kore Fenrir Leda Orus Aoede Callirrhoe Autonoe Enceladus Iapetus "
        "Umbriel Algieba Despina Erinome Algenib Rasalgethi Laomedeia Achernar Alnilam Schedar Gacrux "
        "Pulcherrima Achird Zubenelgenubi Vindemiatrix Sadachbia Sadaltager Sulafat").split(' '));
    voice->setCurrentText(QSettings().value("google/voice", request.voice).toString());
    form->addRow("Voice", voice);
    auto* style = new QLineEdit;
    style->setPlaceholderText("for example: cheerful, speaking slowly");
    form->addRow("Style (optional)", style);
    auto* model = new QComboBox;
    model->addItems({"gemini-3.8-flash-tts", "gemini-3.8-flash-lite-tts"});
    form->addRow("Model", model);
    form->addRow(new QLabel("Google may charge for each request."));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const bool accepted = dialog.exec();
    lastLine = text->toPlainText();  // kept for retry
    if (!accepted || lastLine.trimmed().isEmpty()) return;
    request.text = lastLine.trimmed();
    request.voice = voice->currentText();
    request.style = style->text().trimmed();
    request.model = model->currentText();
    QSettings().setValue("google/voice", request.voice);
    if (!network) network = new QNetworkAccessManager(this);
    auto* reply = await(aas::ai::requestSpeech(*network, request));
    if (!reply) return;
    const auto result = aas::ai::readSpeech(*reply);
    if (!result) { QMessageBox::warning(this, "Generation failed", result.error()); return; }
    const QDir folder = QFileInfo(filePath).absoluteDir();
    folder.mkpath("assets/audio");
    const auto path = folder.filePath("assets/audio/voice-"
        + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmsszzz") + ".wav");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(result.value()) != result.value().size() || !file.commit()) {
        QMessageBox::warning(this, "Voice", "Cannot write " + path);
        return;
    }
    const auto wave = aas::readWav(path);
    if (!wave) { QMessageBox::warning(this, "Voice", wave.error()); return; }
    const auto before = scene;
    scene.audio.push_back({path, frame});  // starts at the playhead
    commit(before, "Add voice");
    statusBar()->showMessage(QString("Voice added at frame %1, lasting %2 frames")
        .arg(frame).arg(qCeil(wave.value().seconds * scene.fps)), 8000);
}

void MainWindow::lipSync() {
    stop();
    const auto shapes = aas::mouthShapes(scene, selected);
    if (shapes.size() < 2 || scene.audio.empty()) {
        QMessageBox::information(this, "Lip-sync", "Select a group of at least two mouth shapes, ordered "
            "closed (bottom) to widest (top), in a scene with dialogue audio.");
        return;
    }
    QStringList names;
    for (int i = 0; i < int(scene.audio.size()); ++i)
        names << QString("%1. %2").arg(i + 1).arg(QFileInfo(scene.audio[i].path).fileName());
    bool ok = true;
    const auto chosen = names.size() == 1 ? names[0]
        : QInputDialog::getItem(this, "Lip-sync", "Dialogue track", names, 0, false, &ok);
    if (!ok) return;
    const auto track = scene.audio[names.indexOf(chosen)];
    const QStringList methods{"Loudness (mouths ordered closed to widest)",
                              "Speech sounds with Rhubarb (mouths named A, B, C, D…)"};
    const auto method = QInputDialog::getItem(this, "Lip-sync", "Method", methods, 0, false, &ok);
    if (!ok) return;
    std::vector<int> levels;
    if (method == methods[1]) {
        const auto program = findTool("rhubarb");
        if (program.isEmpty()) return;
        const auto language = QInputDialog::getItem(this, "Lip-sync", "Dialogue language",
            {"English", "Another language"}, 0, false, &ok);
        if (!ok) return;
        QProgressDialog progress("Analysing speech…", "Cancel", 0, 0, this);
        progress.setWindowModality(Qt::WindowModal);
        progress.show();
        const auto cues = aas::runRhubarb(program, track.path, language == "English", [&] {
            QApplication::processEvents();
            return !progress.wasCanceled();
        });
        const bool cancelled = progress.wasCanceled();
        progress.close();
        if (cancelled) return;
        if (!cues) { QMessageBox::warning(this, "Lip-sync", cues.error()); return; }
        const auto result = aas::cueLevels(scene, selected, cues.value(), track);
        if (!result) { QMessageBox::warning(this, "Lip-sync", result.error()); return; }
        levels = result.value();
    }
    if (levels.empty()) {
        const auto wave = aas::readWav(track.path);
        if (!wave) { QMessageBox::warning(this, "Lip-sync", wave.error()); return; }
        levels = aas::mouthLevels(wave.value(), track, scene.fps, scene.frames, int(shapes.size()));
    }
    const bool animated = std::any_of(shapes.begin(), shapes.end(),
        [&](int i) { return !scene.shapes[i].tracks[aas::Opacity].empty(); });
    if (animated && QMessageBox::question(this, "Lip-sync",
            "Replace the existing opacity animation of these mouth shapes?") != QMessageBox::Yes) return;
    const auto before = scene;
    aas::applyLipSync(scene, selected, levels);
    commit(before, "Lip-sync");
}

void MainWindow::openStoryboard() {
    stop();
    if (filePath.isEmpty() && !saveFile(true)) return;
    const auto folder = QFileInfo(filePath).absolutePath();
    const auto loaded = aas::loadStoryboard(folder);
    if (!loaded) { QMessageBox::warning(this, "Storyboard", loaded.error()); return; }
    auto board = loaded.value();
    StoryboardDialog dialog(board, [this](const QString& script, bool fromIdea) -> std::vector<aas::Panel> {
        aas::ai::StoryboardRequest request;
        request.script = script.left(100000);
        request.fromIdea = fromIdea;
        request.apiKey = aas::ai::loadKey();
        if (request.apiKey.isEmpty()) {
            QMessageBox::information(this, "AI", "Set your Google API key in the AI Studio menu first.");
            return {};
        }
        request.model = QSettings().value("google/textModel", request.model).toString();
        if (!network) network = new QNetworkAccessManager(this);
        for (;;) {
            auto* reply = await(aas::ai::requestStoryboard(*network, request));
            if (!reply) return {};
            const auto result = aas::ai::readStoryboard(*reply);
            if (result) return aas::panelsFromJson(result.value());
            const bool busy = result.error().contains("(503)");
            const auto answer = QMessageBox::warning(QApplication::activeModalWidget(), "Storyboard",
                result.error() + (busy ? "\n\nYou can retry, or choose another model in AI Studio > Storyboard model." : ""),
                busy ? QMessageBox::Retry | QMessageBox::Cancel : QMessageBox::Ok);
            if (answer != QMessageBox::Retry) return {};
        }
    }, [this, folder](const aas::Panel& panel) -> QString {
        aas::ai::ImageRequest request;
        request.apiKey = aas::ai::loadKey();
        if (request.apiKey.isEmpty()) {
            QMessageBox::information(this, "AI", "Set your Google API key in the AI Studio menu first.");
            return {};
        }
        const auto library = aas::loadCharacters(folder);
        QStringList references;
        request.prompt = aas::illustrationPrompt(panel,
            library ? library.value() : std::vector<aas::Character>{}, references);
        for (const auto& path : references.mid(0, aas::ai::ImageRequest::kMaxReferences))
            if (const QImage image(path); !image.isNull()) request.references << image;
        request.aspect = scene.width > scene.height ? "16:9" : scene.width < scene.height ? "9:16" : "1:1";
        request.model = QSettings().value("google/model", request.model).toString();
        if (!network) network = new QNetworkAccessManager(this);
        auto* reply = await(aas::ai::requestImage(*network, request));
        if (!reply) return {};
        const auto result = aas::ai::readImage(*reply);
        if (!result) { QMessageBox::warning(this, "Storyboard", result.error()); return {}; }
        QDir(folder).mkpath("assets/storyboard");
        const auto path = folder + "/assets/storyboard/"
            + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmsszzz") + ".png";
        if (!result.value().save(path)) { QMessageBox::warning(this, "Storyboard", "Cannot write " + path); return {}; }
        return path;
    }, this);
    const bool create = dialog.exec() == QDialog::Accepted;
    dialog.read();
    if (create) {  // one new scene per approved panel that has none yet
        auto all = project();
        const auto exists = [&](const QString& name) {
            return std::any_of(all.begin(), all.end(), [&](const aas::Scene& s) { return s.name == name; });
        };
        const auto first = all.size();
        int number = 1;
        for (auto& panel : board.panels) {
            if (!panel.approved || (!panel.link.isEmpty() && exists(panel.link))) continue;
            auto next = aas::sceneFromPanel(panel, scene);
            do next.name = QString("Shot %1: %2").arg(number++).arg(panel.title.left(60));
            while (exists(next.name));
            panel.link = next.name;
            all.push_back(next);
        }
        if (all.size() > first) changeScenes(all, int(first), "Create scenes from storyboard");
    }
    const auto saved = aas::saveStoryboard(folder, board);
    if (!saved) QMessageBox::warning(this, "Storyboard", saved.error());
}

void MainWindow::editCharacter() {
    if (filePath.isEmpty() && !saveFile(true)) return;
    const auto folder = QFileInfo(filePath).absolutePath();
    const auto loaded = aas::loadCharacters(folder);
    if (!loaded) { QMessageBox::warning(this, "Characters", loaded.error()); return; }
    auto all = loaded.value();
    QStringList names;
    for (const auto& c : all) names << c.name;
    bool ok = false;
    const auto name = QInputDialog::getItem(this, "Characters", "Choose one, or type a new name",
                                            names, 0, true, &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    const int at = names.indexOf(name);
    aas::Character c = at < 0 ? aas::Character{name, {}, {}, {}, {}, {}, {}, {}} : all[at];
    QDialog dialog(this);
    dialog.setWindowTitle(name);
    auto* form = new QFormLayout(&dialog);
    const auto field = [&](const char* label, const QString& text) {
        auto* edit = new QLineEdit(text);
        form->addRow(label, edit);
        return edit;
    };
    auto* description = field("Description", c.description);
    auto* clothing = field("Clothing", c.clothing);
    auto* colors = field("Color palette", c.colors);
    auto* face = field("Facial features", c.face);
    auto* style = field("Style", c.style);
    auto* images = new QListWidget;
    images->addItems(c.images);
    form->addRow("Reference images", images);
    auto* add = new QPushButton("Add images…");
    auto* clear = new QPushButton("Clear images");
    auto* remove = new QCheckBox("Delete this character");
    form->addRow(add);
    form->addRow(clear);
    form->addRow(remove);
    connect(add, &QPushButton::clicked, &dialog, [&] {
        for (const auto& p : QFileDialog::getOpenFileNames(&dialog, "References", {}, "Images (*.png *.jpg *.jpeg)"))
            if (images->count() < aas::ai::ImageRequest::kMaxReferences) images->addItem(p);
    });
    connect(clear, &QPushButton::clicked, images, &QListWidget::clear);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec()) return;
    c.description = description->text();
    c.clothing = clothing->text();
    c.colors = colors->text();
    c.face = face->text();
    c.style = style->text();
    c.images.clear();
    for (int i = 0; i < images->count(); ++i) c.images << images->item(i)->text();
    if (at < 0) all.push_back(c);
    else all[at] = c;
    if (remove->isChecked()) all.erase(all.begin() + (at < 0 ? int(all.size()) - 1 : at));
    const auto saved = aas::saveCharacters(folder, all);
    if (!saved) QMessageBox::warning(this, "Characters", saved.error());
}

void MainWindow::generateImage() {
    stop();
    aas::ai::ImageRequest request;
    request.apiKey = aas::ai::loadKey();
    if (request.apiKey.isEmpty()) {
        QMessageBox::information(this, "AI", "Set your Google API key in the AI Studio menu first.");
        return;
    }
    if (filePath.isEmpty() && !saveFile(true)) return;  // ask before spending money
    QDialog dialog(this);
    dialog.setWindowTitle("Generate image");
    auto* form = new QFormLayout(&dialog);
    auto* prompt = new QPlainTextEdit(lastPrompt);
    form->addRow("Description", prompt);
    const auto folder = QFileInfo(filePath).absolutePath();
    const auto library = aas::loadCharacters(folder);
    auto characters = library ? library.value() : std::vector<aas::Character>{};
    auto* character = new QComboBox;
    character->addItem("(none)");
    for (const auto& c : characters) character->addItem(c.name);
    form->addRow("Character", character);
    auto* aspect = new QComboBox;
    aspect->addItems({"1:1", "16:9", "9:16", "4:3", "3:4"});
    form->addRow("Aspect ratio", aspect);
    auto* model = new QLineEdit(QSettings().value("google/model", request.model).toString());
    form->addRow("Model", model);
    auto* references = new QListWidget;
    references->addItems(lastReferences);
    form->addRow("References (sent to Google)", references);
    // Choosing a character replaces the references with its saved images.
    connect(character, &QComboBox::activated, &dialog, [&](int i) {
        references->clear();
        if (i > 0) references->addItems(characters[i - 1].images.mid(0, aas::ai::ImageRequest::kMaxReferences));
    });
    const auto addReference = [&](const QString& path) {
        if (!path.isEmpty() && references->count() < aas::ai::ImageRequest::kMaxReferences) references->addItem(path);
    };
    const auto button = [&](const QString& text, auto action) {
        auto* b = new QPushButton(text);
        form->addRow(b);
        connect(b, &QPushButton::clicked, &dialog, action);
    };
    button("Add reference files…", [&] {
        for (const auto& p : QFileDialog::getOpenFileNames(&dialog, "References", {}, "Images (*.png *.jpg *.jpeg)"))
            addReference(p);
    });
    button("Add selected image layer", [&] { if (selected >= 0) addReference(scene.shapes[selected].image); });
    button("Clear references", [&] { references->clear(); });
    form->addRow(new QLabel("Google may charge for each request."));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const bool accepted = dialog.exec();
    lastPrompt = prompt->toPlainText();  // kept even when cancelled
    lastReferences.clear();
    for (int i = 0; i < references->count(); ++i) lastReferences << references->item(i)->text();
    if (!accepted || lastPrompt.trimmed().isEmpty()) return;
    for (const auto& path : lastReferences) {
        const QImage image(path);
        if (image.isNull()) {
            QMessageBox::warning(this, "Generate image", "Cannot read reference " + path);
            return;
        }
        request.references << image;
    }
    const int chosen = character->currentIndex() - 1;
    request.prompt = chosen < 0 ? lastPrompt : characters[chosen].promptText() + "\n\n" + lastPrompt;
    request.aspect = aspect->currentText();
    if (!model->text().trimmed().isEmpty()) request.model = model->text().trimmed();
    QSettings().setValue("google/model", request.model);
    if (!network) network = new QNetworkAccessManager(this);
    auto* reply = aas::ai::requestImage(*network, request);
    if (!reply) return;
    QProgressDialog progress("Waiting for Google…", "Cancel", 0, 0, this);
    progress.setWindowModality(Qt::WindowModal);
    connect(&progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    QEventLoop loop;
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    progress.show();
    loop.exec();
    const bool cancelled = progress.wasCanceled();
    progress.close();
    const auto result = aas::ai::readImage(*reply);
    reply->deleteLater();
    if (!result) {
        if (!cancelled) QMessageBox::warning(this, "Generation failed", result.error());
    } else if (addImage(result.value(), lastPrompt.simplified()) && chosen >= 0) {
        characters[chosen].history << lastPrompt;
        const auto saved = aas::saveCharacters(folder, characters);
        if (!saved) statusBar()->showMessage(saved.error(), 8000);
    }
}

void MainWindow::exportVideo(bool wholeMovie) {
    stop();
    const auto all = project();
    int total = scene.frames;
    if (wholeMovie) {
        const auto plan = aas::planMovie(all);
        if (!plan) { QMessageBox::warning(this, "Export movie", plan.error()); return; }
        total = plan.value().frames;
    }
    const QString ffmpeg = findFfmpeg();
    if (ffmpeg.isEmpty()) return;
    QFileDialog d(this, "Export video", {},
                  "MP4 (*.mp4);;WebM (*.webm);;QuickTime ProRes (*.mov);;Animated GIF, no sound (*.gif)");
    d.setAcceptMode(QFileDialog::AcceptSave);
    d.setDefaultSuffix("mp4");
    connect(&d, &QFileDialog::filterSelected, &d, [&d](const QString& filter) {
        d.setDefaultSuffix(filter.section("*.", 1).chopped(1));
    });
    if (!d.exec()) return;
    const QString target = d.selectedFiles().value(0);
    const bool transparent = !wholeMovie && !target.endsWith(".mp4", Qt::CaseInsensitive) && QMessageBox::question(this,
        "Export", "Transparent background?", QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    QProgressDialog progress("Rendering and encoding…", "Cancel", 0, total + 1, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    const auto report = [&](int done) {
        progress.setValue(done);
        QApplication::processEvents();
        return !progress.wasCanceled();
    };
    const auto r = wholeMovie ? aas::encodeMovie(all, ffmpeg, target, report)
                              : aas::encodeVideo(scene, ffmpeg, target, report, transparent);
    if (r) {
        statusBar()->showMessage("Video exported", 8000);
    } else if (!progress.wasCanceled())
        QMessageBox::warning(this, "Export failed", r.error());
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (!maybeSave()) return e->ignore();
    autosaveTimer.stop();
    recovery->discard();
    QSettings().setValue("window/geometry", saveGeometry());
    QSettings().setValue("window/state", saveState());
    e->accept();
}
