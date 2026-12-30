#pragma once
#include "core/Recovery.h"
#include "core/Scene.h"
#include <QElapsedTimer>
#include <QMainWindow>
#include <QTimer>
#include <QUndoStack>

class Canvas;
class CurveEditor;
class QMediaPlayer;
class QNetworkAccessManager;
class QNetworkReply;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QSlider;
class TrackView;
class WaveView;

void applyTheme(bool light);

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    enum Tool { Select, Rectangle, Ellipse, Pencil, Pen, Bone, Polygon, Star, Text, Camera, Fill, Eraser };
    QColor fillColor{90, 160, 230};
    int eraserSize = 30, gridSpacing = 50;
    bool showGrid = false, snapping = false;
    void fill(int shape);
    void addGuide(bool vertical, double position);
    bool throughCamera = false;
    void setCamera(QPointF pan, double zoom);  // keys the camera at this frame (no undo step)
    int polygonSides = 6, starPoints = 5;
    bool onion = false;
    int previewDivisor = 1;  // playback only; export is always full size
    int onionFrames = 2;
    void copyPose();  // selected layer and everything under it
    void pastePose();
    void toggleHidden();
    void rememberFile(const QString& path);  // newest first, at most eight
    void findMissing();
    void saveExpression();
    void convertProperty();
    void bakeConverters();
    void useExpression(bool remove);
    void saveCharacterRig();
    void insertCharacterRig();
    void toggleLocked();
    void renameLayer();
    void moveLayer(int step);
    void addText(const QString& text, QPointF at, const QString& family = {}, int size = 96);
    bool askText(aas::Shape& shape);  // dialog for words, font and size
    MainWindow();
    // State shared with the canvas.
    aas::Scene scene;
    int frame = 0, selected = -1;
    Tool tool = Select;
    QUndoStack history;
    aas::Key key(double value) const;  // new key with the chosen easing
    void commit(const aas::Scene& before, const QString& what);
    void refresh();
    int current = 0;  // index of the scene being edited
    void switchTo(int index);
    std::vector<aas::Scene> project() const;  // every scene, including unsynced edits
    void setProject(std::vector<aas::Scene> next, int index);
    void changeScenes(std::vector<aas::Scene> next, int index, const QString& what);
    void duplicate();
    void copy();
    void cut();
    void paste();
    void stop();
    bool playing() const { return timer.isActive(); }
    bool openFile(const QString& path);
    void autosave();
    void offerRecovery();  // call once after startup
    void setSceneSettings(int width, int height, int fps, int frames);
protected:
    void closeEvent(QCloseEvent* event) override;
private:
    bool maybeSave();
    bool saveFile(bool askPath);
    void reset(std::vector<aas::Scene> next, const QString& path);
    std::vector<aas::Scene> shots{1};  // shots[current] is stale; use project()
    QListWidget* sceneList;
    void exportFrames();
    void exportVideo(bool wholeMovie = false);
    void editTransition();
    void renderAll();
    bool addImage(const QImage& image, const QString& name);  // needs a saved project
    void generateImage();
    void testGoogle();
    void chooseStoryboardModel();
    void showPreferences();
    void showSceneSettings();
    void editCharacter();
    void generateSpeech();
    void openStoryboard();
    void lipSync();
    QString lastLine;
    QNetworkReply* await(QNetworkReply* reply);  // modal wait; null if cancelled
    QString lastPrompt;
    QStringList lastReferences;  // kept for retry
    QNetworkAccessManager* network = nullptr;
    QString findFfmpeg();
    QString findTool(const QString& name);  // remembered, on PATH, or chosen by the user
    Canvas* canvas;
    QListWidget* layers;
    QSlider* slider;
    TrackView* trackView;
    WaveView* waveView;
    CurveEditor* curve;
    QLabel* frameLabel;
    QComboBox* interpBox;
    std::array<QDoubleSpinBox*, 4> handleBoxes{};
    void keyColor(const QColor& c);
    std::array<QDoubleSpinBox*, aas::PropCount> fields{};
    QTimer timer;
    QElapsedTimer clock;
    int startFrame = 0;
    int shownFrames = 0;  // frame changes in the current second
    QElapsedTimer rateClock;
    std::vector<aas::Shape> clipboard;
    std::vector<aas::Pose> poses;
    QString filePath;
    std::unique_ptr<aas::RecoveryStore> recovery;
    QTimer autosaveTimer;
    struct Voice { QMediaPlayer* player; bool started = false; };
    std::vector<Voice> voices;  // one per audio track
    void startPlayback(int from);
    void tick();
    void startSound(qint64 ms);
    void syncVoices();
};
