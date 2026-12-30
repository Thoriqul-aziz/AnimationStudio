#pragma once
#include "core/Result.h"
#include <QColor>
#include <QSize>
#include <QStringList>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <array>
#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace aas {
enum class Interp { Constant, Linear, EaseIn, EaseOut, EaseInOut, Bezier };
enum Prop { X, Y, Rotation, Scale, Opacity, Blur, Shadow, Glow, Brightness, Contrast, Saturation, Hue, PropCount };  // Blur: pixels; Shadow: strength
inline constexpr std::array<double, PropCount> kDefaults{0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0};

using Handles = std::array<double, 4>;  // x1, y1, x2, y2; x stays in 0..1
struct Key {
    double value;
    Interp interp;
    Handles handles{0.42, 0, 0.58, 1};
};  // interp shapes the segment after the key
using Track = std::map<int, Key>;

struct Node { QPointF p, in, out; };  // handles are offsets from p

// Closed polygon around the origin; inner < 1 makes a star with `points` tips.
std::vector<Node> regularNodes(int points, double radius, double inner = 1);

enum class Blend { Normal, Multiply, Screen, Overlay, Darken, Lighten, Add };

// The values of every animated property at one frame.
struct Pose {
    std::array<std::optional<Key>, PropCount> props;
    std::array<std::optional<Key>, 3> rgb;
};

// One eraser stroke in the shape's own coordinates.
struct Erasure { double radius; QPolygonF points; };

// A named pose of a layer and everything under it (a smile, a blink, a hand shape).
struct Expression { QString name; std::vector<Pose> poses; };

// Computes a property from time, on top of its keyframes (as Synfig's "Convert" does).
struct Converter {
    enum Type { Sine, Random, Loop, Linear, Step };
    int type = Sine;
    double a = 0, b = 0, c = 0;  // Sine: size, period, phase. Random: size, interval, seed.
                                 // Loop: first frame, length. Linear: change per frame. Step: hold.
};

struct Shape {
    std::vector<Node> nodes;  // Bezier path when not empty
    bool closed = false;
    QColor color2;   // valid = linear gradient from the fill color to this one
    double gradientAngle = 90;  // degrees; 90 runs top to bottom
    QLineF gradientLine(const QRectF& r) const;
    QString text;    // drawn as filled outlines when not empty
    QString font;
    int textSize = 96;
    QString image;   // absolute path of a bitmap; drawn in the shape rectangle
    QImage pixels;   // loaded copy, null if the file is missing
    std::vector<int> skin;  // bone ids that bend this shape
    bool filled() const { return stroke.isEmpty() && (nodes.empty() || closed); }
    bool hidden = false, locked = false;  // both also apply to everything inside
    Blend blend = Blend::Normal;  // per shape; groups do not pass it on
    std::vector<Erasure> erased;  // non-destructive; can be restored
    std::vector<Expression> expressions;
    bool mask = false;  // inside a group: clips the other members, not drawn
    QPainterPath outline() const;  // any shape kind, local coordinates
    QPainterPath path() const;
    QRectF localRect() const;
    bool insertNode(const QPointF& near, double tolerance);  // keeps the curve
    QString name;
    bool ellipse = false;
    bool group = false;
    bool bone = false;  // joint at pivot, not rendered
    QPointF tip;        // bone end, relative to the joint
    bool limited = false;  // joint limits, degrees from the rest pose
    double minAngle = -180, maxAngle = 180;
    double limit(double degrees) const { return limited ? std::clamp(degrees, minAngle, maxAngle) : degrees; }
    int id = 0, parent = 0;  // 0 = none; a group sits above its children in the list
    QPointF pivot;           // groups rotate and scale around this; X/Y are offsets
    QColor color{90, 160, 230};
    QSizeF size{100, 100};
    std::array<Track, PropCount> tracks;
    QPolygonF stroke;  // freehand line around the origin; empty for solid shapes
    std::array<Track, 3> rgb;  // color keys; empty means the fixed color
    std::map<int, Converter> converters;  // by property
    double at(Prop p, int frame) const;
    double base(Prop p, int frame) const;  // the keyframed value alone; this is what editing changes
    void bakeConverters(int frames);       // turns computed values into ordinary keys
    QColor colorAt(int frame) const;
    std::set<int> keyFrames() const;
    Pose pose(int frame) const;
    void setPose(int frame, const Pose& pose);  // keys only what the pose holds
    // Retimes all keys at one frame. Refuses to overwrite keys at the target.
    bool moveKeys(int from, int to);
    QTransform transform(int frame) const;
};

struct AudioTrack {
    QString path;       // absolute path of a WAV
    int start = 0;      // frame where the sound begins
    double volume = 1;  // 0..1
    double trimIn = 0, trimOut = 0;  // seconds into the file; trimOut 0 = the end
    double fadeIn = 0, fadeOut = 0;  // seconds
    double length(double fileSeconds) const {  // audible seconds after trimming
        return std::max(0.0, (trimOut > 0 ? std::min(trimOut, fileSeconds) : fileSeconds) - trimIn);
    }
    double gain(double at, double total) const {  // volume `at` seconds into the clip
        if (at < 0 || at >= total) return 0;
        const double in = fadeIn > 0 ? std::min(at / fadeIn, 1.0) : 1;
        const double out = fadeOut > 0 ? std::min((total - at) / fadeOut, 1.0) : 1;
        return volume * in * out;
    }
};

// How a scene follows the one before it in the whole movie.
enum class Transition { Cut, Fade, Dissolve };

struct Scene {
    int width = 1280, height = 720, fps = 24, frames = 48;
    std::vector<Shape> shapes;  // bottom to top
    QString name;
    std::vector<AudioTrack> audio;
    QString notes;
    Transition transition = Transition::Cut;
    int transitionFrames = 12;
    QSize size() const { return {width, height}; }
    std::vector<double> verticalGuides, horizontalGuides;  // editing aids, never rendered
    std::array<Track, 3> cameraTracks;  // pan x, pan y (from the page centre), zoom
    QPointF cameraPan(int frame) const;
    double cameraZoom(int frame) const;
    QTransform camera(int frame) const;
    // Retime everything from frame `at`: shape, color and camera keys and audio starts.
    void saveExpression(int i, const QString& name, int frame);  // replaces the same name
    bool applyExpression(int i, const QString& name, int frame);  // false if the parts no longer match
    // Copy of a character posed as at `frame`, without animation, including artwork bent by its bones.
    std::vector<Shape> rig(int i, int frame) const;
    void insertFrames(int at, int count);
    void removeFrames(int at, int count);  // scene coordinates to output pixels
    std::set<int> cameraKeys() const;
    bool moveCameraKeys(int from, int to);  // refuses to overwrite
    int parentIndex(int i) const;
    int depth(int i) const;
    bool isMask(int i) const;
    bool visible(int i) const;
    bool editable(int i) const;  // visible and not locked
    bool skinned(int i) const { return !shapes[i].skin.empty(); }
    QPainterPath canvasPath(int i, int frame) const;  // posed outline
    bool bind(int i, const std::vector<int>& bones, int frame);  // bones must be at rest
    void pruneSkin();  // forget bones that no longer exist
    std::vector<int> masksOn(int i) const;
    QTransform world(int i, int frame) const;
    double opacity(int i, int frame) const;
    QRectF bounds(int i, int frame) const;  // canvas coordinates
    int group(const std::set<int>& members, int frame);  // new index, or -1
    bool ungroup(int i);  // refused while the group has keys
    bool attach(int i, int boneIndex, int frame);  // bone must be at rest, so nothing jumps
    // Two-bone IK: rotations for the parent bone and this bone so its tip reaches target.
    std::pair<double, double> ik(int i, QPointF target, int frame) const;
    void remove(int i);
    // One step forward (+1) or back (-1) among its siblings; returns the new index, or i.
    int reorder(int i, int step);
    std::vector<int> subtree(int i) const;  // i and everything under it, in draw order
    // Adds copies at list position `at` with fresh ids; returns the copied root's index.
    int insert(std::vector<Shape> parts, int at);   // a group takes its children with it
};

void paint(QPainter& painter, const Scene& scene, int frame);
Result<bool> save(const Scene& scene, const QString& path);
Result<Scene> load(const QString& path);  // first scene only
// Pictures and sounds that the scenes use but that are not on disk.
QStringList missingAssets(const std::vector<Scene>& scenes);
// Looks under `folder` for files with the same names and repoints to them. Returns how many were found.
int relinkAssets(std::vector<Scene>& scenes, const QString& folder);
// A .rig file holds one character; its pictures are copied next to it.
Result<bool> saveRig(std::vector<Shape> parts, const QString& path);
Result<bool> saveProject(const std::vector<Scene>& scenes, const QString& path);
Result<std::vector<Scene>> loadProject(const QString& path);
// Writes frame_00000.png onward. keepGoing gets the count done; false cancels.
Result<int> exportPng(const Scene& scene, const QString& directory,
                      const std::function<bool(int)>& keepGoing = {}, bool transparent = false);
}
