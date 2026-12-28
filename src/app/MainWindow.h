#pragma once
#include "core/Scene.h"
#include <QElapsedTimer>
#include <QMainWindow>
#include <QTimer>
#include <QUndoStack>

class Canvas;
class CurveEditor;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QSlider;
class TrackView;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    enum Tool { Select, Rectangle, Ellipse, Pencil, Pen, Bone };
    MainWindow();
    // State shared with the canvas.
    aas::Scene scene;
    int frame = 0, selected = -1;
    Tool tool = Select;
    QUndoStack history;
    aas::Key key(double value) const;  // new key with the chosen easing
    void commit(const aas::Scene& before, const QString& what);
    void refresh();
    void duplicate();
    void copy();
    void cut();
    void paste();
    void stop() { timer.stop(); }
    bool openFile(const QString& path);
protected:
    void closeEvent(QCloseEvent* event) override;
private:
    bool maybeSave();
    bool saveFile(bool askPath);
    void reset(aas::Scene next, const QString& path);
    void exportFrames();
    Canvas* canvas;
    QListWidget* layers;
    QSlider* slider;
    TrackView* trackView;
    CurveEditor* curve;
    QLabel* frameLabel;
    QComboBox* interpBox;
    std::array<QDoubleSpinBox*, 4> handleBoxes{};
    void keyColor(const QColor& c);
    std::array<QDoubleSpinBox*, aas::PropCount> fields{};
    QTimer timer;
    QElapsedTimer clock;
    int startFrame = 0;
    std::vector<aas::Shape> clipboard;
    QString filePath;
};
