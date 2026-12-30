#include "core/Scene.h"
#include <QDir>
#include <QDirIterator>
#include <QHash>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopeGuard>
#include <QtMath>
#include <cmath>

namespace aas {
namespace {
double bezier(double a, double b, double t) {  // cubic from 0 to 1
    const double v = 1 - t;
    return 3 * v * v * t * a + 3 * v * t * t * b + t * t * t;
}
double valueAt(const Track& t, int frame, double fallback) {
    if (t.empty()) return fallback;
    auto next = t.upper_bound(frame);
    if (next == t.begin()) return next->second.value;
    const auto prev = std::prev(next);
    if (next == t.end()) return prev->second.value;
    double u = double(frame - prev->first) / (next->first - prev->first);
    switch (prev->second.interp) {
    case Interp::Constant: u = 0; break;
    case Interp::Linear: break;
    case Interp::EaseIn: u = u * u; break;
    case Interp::EaseOut: u = u * (2 - u); break;
    case Interp::EaseInOut: u = u * u * (3 - 2 * u); break;
    case Interp::Bezier: {
        const auto& h = prev->second.handles;
        double lo = 0, hi = 1;  // bisect for the curve time whose x equals u
        for (int i = 0; i < 40; ++i) {
            const double mid = (lo + hi) / 2;
            (bezier(h[0], h[2], mid) < u ? lo : hi) = mid;
        }
        u = bezier(h[1], h[3], lo);
        break;
    }
    }
    return prev->second.value + u * (next->second.value - prev->second.value);
}

}

double Shape::base(Prop p, int frame) const { return valueAt(tracks[p], frame, kDefaults[p]); }

void Shape::bakeConverters(int frames) {
    for (const auto& [p, converter] : std::map<int, Converter>(converters)) {
        Track baked;
        for (int f = 0; f < frames; ++f) baked[f] = {at(Prop(p), f), Interp::Linear};
        tracks[p] = std::move(baked);
        converters.erase(p);
    }
}

double Shape::at(Prop p, int frame) const {
    double v = base(p, frame);
    if (const auto it = converters.find(p); it != converters.end()) {
        const Converter& k = it->second;
        const auto wrap = [](int value, int length) { return ((value % length) + length) % length; };
        const auto period = [](double d) { return int(std::clamp(d, 1.0, 100000.0)); };
        switch (k.type) {
        case Converter::Sine:
            v += k.a * std::sin(2 * M_PI * (frame / std::max(k.b, 1.0) + k.c / 360));
            break;
        case Converter::Random: {  // smooth noise, the same on every run and computer
            const auto noise = [&](quint32 n) {
                quint32 x = (n + 1) * 2654435761u ^ (quint32(std::clamp(k.c, 0.0, 1e9)) + 1) * 2246822519u;
                x = (x ^ (x >> 15)) * 2246822519u;
                x ^= x >> 13;
                return x / 2147483647.5 - 1;
            };
            const double position = double(frame) / period(k.b), u = position - std::floor(position);
            const double from = noise(quint32(position)), to = noise(quint32(position) + 1);
            v += k.a * (from + (to - from) * u * u * (3 - 2 * u));
            break;
        }
        case Converter::Loop: {
            const int first = int(std::clamp(k.a, 0.0, 100000.0));
            if (frame >= first) v = base(p, first + wrap(frame - first, period(k.b)));
            break;
        }
        case Converter::Linear: v += k.a * frame; break;
        case Converter::Step: v = base(p, frame - wrap(frame, period(k.a))); break;
        }
    }
    if (p == Rotation) return limit(v);
    if (p == Blur) return std::clamp(v, 0.0, 100.0);
    if (p == Shadow || p == Glow) return std::clamp(v, 0.0, 1.0);
    if (p == Brightness || p == Contrast || p == Saturation) return std::clamp(v, -1.0, 1.0);
    if (p == Hue) return std::clamp(v, -180.0, 180.0);
    return p == Scale || p == Opacity ? std::max(v, 0.0) : v;  // handles may overshoot
}

QColor Shape::colorAt(int frame) const {
    const auto channel = [&](int i, int base) {
        return std::clamp(qRound(valueAt(rgb[i], frame, base)), 0, 255);
    };
    return QColor(channel(0, color.red()), channel(1, color.green()), channel(2, color.blue()), color.alpha());
}

QPainterPath Shape::path() const {
    QPainterPath path;
    if (nodes.empty()) return path;
    path.moveTo(nodes[0].p);
    const size_t n = nodes.size();
    for (size_t i = 1; i < n + closed; ++i) {
        const Node &a = nodes[i - 1], &b = nodes[i % n];
        path.cubicTo(a.p + a.out, b.p + b.in, b.p);
    }
    if (closed) path.closeSubpath();
    return path;
}

std::vector<Node> regularNodes(int points, double radius, double inner) {
    std::vector<Node> out;
    const int count = inner < 1 ? points * 2 : points;
    for (int i = 0; i < count; ++i) {
        const double angle = 2 * M_PI * i / count - M_PI / 2;  // first point on top
        const double r = i % 2 && inner < 1 ? radius * inner : radius;
        out.push_back({{r * std::cos(angle), r * std::sin(angle)}, {}, {}});
    }
    return out;
}

QLineF Shape::gradientLine(const QRectF& r) const {
    const double a = gradientAngle * M_PI / 180;
    const QPointF direction(std::cos(a), std::sin(a));
    const double half = (std::abs(r.width() * direction.x()) + std::abs(r.height() * direction.y())) / 2;
    return {r.center() - direction * half, r.center() + direction * half};
}

QPainterPath Shape::outline() const {
    if (!text.isEmpty()) {
        QFont f(font);
        f.setPixelSize(std::clamp(textSize, 4, 2000));
        QPainterPath glyphs;
        const auto lines = text.split('\n');
        for (int i = 0; i < lines.size(); ++i) glyphs.addText(0, i * f.pixelSize() * 1.2, f, lines[i]);
        return glyphs.translated(-glyphs.boundingRect().center());
    }
    QPainterPath out = path();
    if (!stroke.isEmpty()) out.addPolygon(stroke);
    else if (nodes.empty() && ellipse) out.addEllipse(localRect());
    else if (nodes.empty()) out.addRect(localRect());
    return out;
}

QRectF Shape::localRect() const {
    if (!text.isEmpty()) return outline().boundingRect();
    if (!nodes.empty()) return path().boundingRect().adjusted(-3, -3, 3, 3);
    return {QPointF(-size.width() / 2, -size.height() / 2), size};
}

bool Shape::insertNode(const QPointF& near, double tolerance) {
    const size_t n = nodes.size();
    const auto mix = [](QPointF a, QPointF b, double t) { return a + (b - a) * t; };
    size_t best = 0;
    double bestT = 0, bestD = tolerance;
    for (size_t i = 0; n > 1 && i < n - 1 + closed; ++i) {
        const Node &a = nodes[i], &b = nodes[(i + 1) % n];
        for (int k = 1; k < 200; ++k) {
            const double t = k / 200.0, v = 1 - t;
            const QPointF q = v * v * v * a.p + 3 * v * v * t * (a.p + a.out)
                + 3 * v * t * t * (b.p + b.in) + t * t * t * b.p;
            const double d = QLineF(q, near).length();
            if (d < bestD) { bestD = d; best = i; bestT = t; }
        }
    }
    if (bestT == 0) return false;
    Node &a = nodes[best], &b = nodes[(best + 1) % n];
    const QPointF p1 = a.p + a.out, p2 = b.p + b.in;
    const QPointF q = mix(a.p, p1, bestT), r = mix(p1, p2, bestT), s = mix(p2, b.p, bestT);
    const QPointF d = mix(q, r, bestT), e = mix(r, s, bestT), f = mix(d, e, bestT);
    a.out = q - a.p;
    b.in = s - b.p;
    nodes.insert(nodes.begin() + best + 1, {f, d - f, e - f});
    return true;
}

Pose Shape::pose(int frame) const {
    Pose out;
    const auto take = [&](const Track& track, double fallback) -> std::optional<Key> {
        if (track.empty()) return std::nullopt;
        if (const auto it = track.find(frame); it != track.end()) return it->second;
        return Key{valueAt(track, frame, fallback), Interp::Linear};
    };
    for (int i = 0; i < PropCount; ++i) out.props[i] = take(tracks[i], kDefaults[i]);
    for (int i = 0; i < 3; ++i) out.rgb[i] = take(rgb[i], 0);
    return out;
}

void Shape::setPose(int frame, const Pose& pose) {
    for (int i = 0; i < PropCount; ++i)
        if (pose.props[i]) tracks[i][frame] = *pose.props[i];
    for (int i = 0; i < 3; ++i)
        if (pose.rgb[i]) rgb[i][frame] = *pose.rgb[i];
}

std::set<int> Shape::keyFrames() const {
    std::set<int> frames;
    for (const auto& t : tracks) for (const auto& [f, k] : t) frames.insert(f);
    for (const auto& t : rgb) for (const auto& [f, k] : t) frames.insert(f);
    return frames;
}

bool Shape::moveKeys(int from, int to) {
    const auto frames = keyFrames();
    if (from == to || !frames.count(from) || frames.count(to)) return false;
    const auto move = [&](Track& t) {
        if (auto node = t.extract(from)) { node.key() = to; t.insert(std::move(node)); }
    };
    for (auto& t : tracks) move(t);
    for (auto& t : rgb) move(t);
    return true;
}

QTransform Shape::transform(int frame) const {
    QTransform t;
    t.translate(pivot.x() + at(X, frame), pivot.y() + at(Y, frame));
    t.rotate(at(Rotation, frame));
    t.scale(at(Scale, frame), at(Scale, frame));
    t.translate(-pivot.x(), -pivot.y());
    return t;
}

int Scene::parentIndex(int i) const {
    if (shapes[i].parent)
        for (int j = 0; j < int(shapes.size()); ++j)
            if (j != i && shapes[j].id == shapes[i].parent && (shapes[j].group || shapes[j].bone)) return j;
    return -1;
}
int Scene::depth(int i) const {
    int d = 0;
    while ((i = parentIndex(i)) >= 0) ++d;
    return d;
}
QPainterPath Scene::canvasPath(int i, int frame) const {
    const Shape& s = shapes[i];
    QPainterPath path = world(i, frame).map(s.outline());
    struct Bone { QLineF rest; QTransform pose; };
    std::vector<Bone> bones;
    for (int k = 0; k < int(shapes.size()); ++k)
        if (shapes[k].bone && std::find(s.skin.begin(), s.skin.end(), shapes[k].id) != s.skin.end())
            bones.push_back({{shapes[k].pivot, shapes[k].pivot + shapes[k].tip}, world(k, frame)});
    if (bones.empty()) return path;
    for (int e = 0; e < path.elementCount(); ++e) {
        const QPointF q = path.elementAt(e);
        QPointF sum;
        double total = 0;
        for (const auto& b : bones) {  // nearer bones weigh much more
            const QPointF along = b.rest.p2() - b.rest.p1();
            const double t = std::clamp(QPointF::dotProduct(q - b.rest.p1(), along)
                / std::max(QPointF::dotProduct(along, along), 1e-9), 0.0, 1.0);
            const double d = QLineF(q, b.rest.pointAt(t)).length();
            const double w = 1 / (d * d * d * d + 1);
            sum += w * b.pose.map(q);
            total += w;
        }
        path.setElementPositionAt(e, sum.x() / total, sum.y() / total);
    }
    return path;
}
bool Scene::bind(int i, const std::vector<int>& bones, int frame) {
    if (bones.empty() || shapes[i].bone || shapes[i].group || shapes[i].parent
        || !shapes[i].image.isEmpty()) return false;
    std::vector<int> ids;
    for (int k : bones) {
        if (!shapes[k].bone || !world(k, frame).isIdentity()) return false;
        ids.push_back(shapes[k].id);
    }
    shapes[i].skin = ids;
    return true;
}
void Scene::pruneSkin() {
    std::set<int> alive;
    for (const auto& s : shapes) if (s.bone) alive.insert(s.id);
    for (auto& s : shapes) std::erase_if(s.skin, [&](int id) { return !alive.count(id); });
}
bool Scene::visible(int i) const {
    for (; i >= 0; i = parentIndex(i))
        if (shapes[i].hidden) return false;
    return true;
}
bool Scene::editable(int i) const {
    for (int up = i; up >= 0; up = parentIndex(up))
        if (shapes[up].locked) return false;
    return visible(i);
}
bool Scene::isMask(int i) const {
    const int up = parentIndex(i);
    return shapes[i].mask && up >= 0 && shapes[up].group;
}
std::vector<int> Scene::masksOn(int i) const {
    std::vector<int> out;
    for (int up; (up = parentIndex(i)) >= 0; i = up)
        for (int k = 0; k < int(shapes.size()); ++k)
            if (k != i && isMask(k) && !shapes[k].hidden && parentIndex(k) == up) out.push_back(k);
    return out;
}
QPointF Scene::cameraPan(int frame) const {
    return {valueAt(cameraTracks[0], frame, 0), valueAt(cameraTracks[1], frame, 0)};
}
double Scene::cameraZoom(int frame) const {
    return std::clamp(valueAt(cameraTracks[2], frame, 1), 0.05, 20.0);
}
QTransform Scene::camera(int frame) const {
    const QPointF centre(width / 2.0, height / 2.0), at = centre + cameraPan(frame);
    QTransform out;
    out.translate(centre.x(), centre.y());
    out.scale(cameraZoom(frame), cameraZoom(frame));
    out.translate(-at.x(), -at.y());
    return out;
}
std::set<int> Scene::cameraKeys() const {
    std::set<int> out;
    for (const auto& track : cameraTracks) for (const auto& [f, k] : track) out.insert(f);
    return out;
}
bool Scene::moveCameraKeys(int from, int to) {
    const auto keys = cameraKeys();
    if (from == to || !keys.count(from) || keys.count(to)) return false;
    for (auto& track : cameraTracks)
        if (auto node = track.extract(from)) { node.key() = to; track.insert(std::move(node)); }
    return true;
}
void Scene::insertFrames(int at, int count) {
    count = std::clamp(count, 0, 100000 - frames);
    const auto shift = [&](Track& track) {
        Track next;
        for (const auto& [f, k] : track) next[f >= at ? f + count : f] = k;
        track = std::move(next);
    };
    for (auto& s : shapes) {
        for (auto& track : s.tracks) shift(track);
        for (auto& track : s.rgb) shift(track);
    }
    for (auto& track : cameraTracks) shift(track);
    for (auto& a : audio)
        if (a.start >= at) a.start += count;
    frames += count;
}

void Scene::removeFrames(int at, int count) {
    count = std::clamp(count, 0, std::max(0, std::min(frames - at, frames - 1)));
    if (!count) return;
    const auto shift = [&](Track& track) {
        if (track.empty()) return;
        Track next;
        for (const auto& [f, k] : track)
            if (f < at) next[f] = k;
            else if (f >= at + count) next[f - count] = k;
        // Never leave an animated property without keys: it would jump to its default.
        if (next.empty()) next[at] = {valueAt(track, at, 0), Interp::Linear};
        track = std::move(next);
    };
    for (auto& s : shapes) {
        for (auto& track : s.tracks) shift(track);
        for (auto& track : s.rgb) shift(track);
    }
    for (auto& track : cameraTracks) shift(track);
    for (auto& a : audio)
        if (a.start > at) a.start = std::max(at, a.start - count);
    frames -= count;
}

void Scene::saveExpression(int i, const QString& name, int frame) {
    Expression e{name, {}};
    for (int j : subtree(i)) {
        Pose pose = shapes[j].pose(frame);
        for (const int p : {X, Y, Rotation, Scale, Opacity})  // record these even if not yet animated
            if (!pose.props[p]) pose.props[p] = Key{shapes[j].base(Prop(p), frame), Interp::Linear};
        e.poses.push_back(pose);
    }
    auto& list = shapes[i].expressions;
    std::erase_if(list, [&](const Expression& old) { return old.name == name; });
    list.push_back(std::move(e));
}

bool Scene::applyExpression(int i, const QString& name, int frame) {
    const auto parts = subtree(i);
    for (const auto& e : shapes[i].expressions) {
        if (e.name != name || e.poses.size() != parts.size()) continue;
        const auto poses = e.poses;
        for (size_t k = 0; k < parts.size(); ++k) {
            Shape& s = shapes[parts[k]];
            Pose pose = poses[k];
            for (int p = 0; p < PropCount; ++p) {
                if (!pose.props[p] || !s.tracks[p].empty()) continue;
                const double current = s.base(Prop(p), frame);
                if (std::abs(pose.props[p]->value - current) < 1e-9) pose.props[p].reset();  // nothing to change
                else if (frame > 0) s.tracks[p][0] = {current, Interp::Linear};  // keep the start as it was
            }
            s.setPose(frame, pose);
        }
        return true;
    }
    return false;
}

std::vector<Shape> Scene::rig(int i, int frame) const {
    std::set<int> chosen, bones;
    for (int j : subtree(i)) {
        chosen.insert(j);
        if (shapes[j].bone) bones.insert(shapes[j].id);
    }
    for (int j = 0; j < int(shapes.size()); ++j)
        for (int id : shapes[j].skin)
            if (bones.count(id)) for (int k : subtree(j)) chosen.insert(k);
    std::set<int> ids;
    for (int j : chosen) if (shapes[j].id) ids.insert(shapes[j].id);
    std::vector<Shape> out;
    for (int j : chosen) {
        Shape s = shapes[j];
        const auto still = [&](Track& track) {
            if (!track.empty()) track = {{0, {valueAt(track, frame, 0), Interp::Linear}}};
        };
        for (auto& track : s.tracks) still(track);
        for (auto& track : s.rgb) still(track);
        if (!ids.count(s.parent)) s.parent = 0;
        std::erase_if(s.skin, [&](int id) { return !bones.count(id); });
        out.push_back(std::move(s));
    }
    return out;
}

QTransform Scene::world(int i, int frame) const {
    QTransform t = shapes[i].transform(frame);
    while ((i = parentIndex(i)) >= 0) t *= shapes[i].transform(frame);
    return t;
}
double Scene::opacity(int i, int frame) const {
    double o = 1;
    for (; i >= 0; i = parentIndex(i)) o *= std::min(shapes[i].at(Opacity, frame), 1.0);
    return o;
}
QRectF Scene::bounds(int i, int frame) const {
    const auto& s = shapes[i];
    if (skinned(i)) return canvasPath(i, frame).boundingRect().adjusted(-3, -3, 3, 3);
    if (!s.group && !s.bone) return world(i, frame).mapRect(s.localRect());
    QRectF r;
    if (s.bone) r = world(i, frame).mapRect(QRectF(s.pivot, s.pivot + s.tip).normalized());
    for (int j = 0; j < int(shapes.size()); ++j)
        if (parentIndex(j) == i) r = r.united(bounds(j, frame));
    return r;
}
int Scene::group(const std::set<int>& members, int frame) {
    if (members.empty() || *members.begin() < 0 || *members.rbegin() >= int(shapes.size())) return -1;
    const int parent = shapes[*members.begin()].parent;
    int next = 1, number = 1;
    for (const auto& s : shapes) { next = std::max(next, s.id + 1); number += s.group; }
    Shape g;
    g.group = true;
    g.id = next;
    g.parent = parent;
    g.name = QString("Group %1").arg(number);
    QRectF area;
    for (int i : members) {
        if (shapes[i].parent != parent) return -1;  // only siblings
        area = area.united(bounds(i, frame));
    }
    // The pivot lives in the parent's coordinates.
    const int p = parentIndex(*members.begin());
    g.pivot = p < 0 ? area.center() : world(p, frame).inverted().map(area.center());
    for (int i : members) shapes[i].parent = g.id;
    const int at = *members.rbegin() + 1;
    shapes.insert(shapes.begin() + at, g);
    return at;
}
bool Scene::ungroup(int i) {
    if (i < 0 || !shapes[i].group || !shapes[i].keyFrames().empty()) return false;
    for (auto& child : shapes)
        if (child.parent == shapes[i].id) child.parent = shapes[i].parent;
    shapes.erase(shapes.begin() + i);
    return true;
}
bool Scene::attach(int i, int boneIndex, int frame) {
    if (!shapes[boneIndex].bone || shapes[i].bone || shapes[i].parent
        || !world(boneIndex, frame).isIdentity()) return false;
    for (int up = boneIndex; up >= 0; up = parentIndex(up))
        if (up == i) return false;  // would make a loop
    shapes[i].parent = shapes[boneIndex].id;
    return true;
}
std::pair<double, double> Scene::ik(int i, QPointF target, int frame) const {
    const int up = parentIndex(i), top = parentIndex(up);
    const Shape &child = shapes[i], &root = shapes[up];
    if (top >= 0) target = world(top, frame).inverted().map(target);
    const QPointF joint = root.pivot + QPointF(root.at(X, frame), root.at(Y, frame));
    const QPointF first = child.pivot + QPointF(child.at(X, frame), child.at(Y, frame)) - root.pivot;
    const QPointF to = target - joint;
    const auto angle = [](QPointF v) { return std::atan2(v.y(), v.x()); };
    const double a = std::hypot(first.x(), first.y()), b = std::hypot(child.tip.x(), child.tip.y());
    const double d = std::clamp(std::hypot(to.x(), to.y()), std::abs(a - b), a + b);
    double bend = std::acos(std::clamp((d * d - a * a - b * b) / std::max(2 * a * b, 1e-9), -1.0, 1.0));
    const double now = angle(child.tip) + child.at(Rotation, frame) * M_PI / 180 - angle(first);
    if (std::sin(now) < 0) bend = -bend;  // keep the elbow on the same side
    const auto solve = [&](double elbow) {
        // Pick the equivalent angle nearest the allowed range, or the current pose.
        const auto closest = [&](double v, const Shape& s) {
            const double ref = s.limited ? (s.minAngle + s.maxAngle) / 2 : s.at(Rotation, frame);
            return v + 360 * std::round((ref - v) / 360);
        };
        const double dir = angle(to) - std::atan2(b * std::sin(elbow), a + b * std::cos(elbow));
        const double r1 = (dir - angle(first)) * 180 / M_PI;
        const double r2 = (dir + elbow - angle(child.tip)) * 180 / M_PI - r1;
        return std::pair(closest(r1, root), closest(r2, child));
    };
    const auto allowed = [&](const std::pair<double, double>& r) {
        return root.limit(r.first) == r.first && child.limit(r.second) == r.second;
    };
    auto result = solve(bend);
    if (!allowed(result) && allowed(solve(-bend))) result = solve(-bend);
    return {root.limit(result.first), child.limit(result.second)};
}
void Scene::remove(int i) {
    const Shape gone = shapes[i];
    shapes.erase(shapes.begin() + i);
    if (!gone.group && !gone.bone) return;
    const auto prune = qScopeGuard([this] { pruneSkin(); });
    for (int j = int(shapes.size()) - 1; j >= 0; --j) {
        if (j >= int(shapes.size()) || !gone.id || shapes[j].parent != gone.id) continue;
        if (gone.bone && !shapes[j].bone) shapes[j].parent = gone.parent;  // keep the artwork
        else { remove(j); j = int(shapes.size()); }
    }
}

std::vector<int> Scene::subtree(int i) const {
    std::vector<int> out;
    for (int j = 0; j < int(shapes.size()); ++j)
        for (int up = j; up >= 0; up = parentIndex(up))
            if (up == i) { out.push_back(j); break; }
    return out;
}
int Scene::reorder(int i, int step) {
    const int parent = parentIndex(i);
    int neighbour = -1;
    for (int j = i + step; j >= 0 && j < int(shapes.size()); j += step)
        if (parentIndex(j) == parent) { neighbour = j; break; }
    if (neighbour < 0) return i;
    const auto mine = subtree(i), other = subtree(neighbour);
    std::vector<Shape> moved, rest;
    int at = 0, root = 0;
    for (int j = 0; j < int(shapes.size()); ++j) {
        if (std::find(mine.begin(), mine.end(), j) != mine.end()) {
            if (j == i) root = int(moved.size());
            moved.push_back(shapes[j]);
        } else {
            rest.push_back(shapes[j]);
            if (step > 0 && j == other.back()) at = int(rest.size());
            if (step < 0 && j == other.front()) at = int(rest.size()) - 1;
        }
    }
    rest.insert(rest.begin() + at, moved.begin(), moved.end());
    shapes = std::move(rest);
    return at + root;
}
int Scene::insert(std::vector<Shape> parts, int at) {
    if (parts.empty()) return -1;
    int next = 1;
    for (const auto& s : shapes) next = std::max(next, s.id + 1);
    std::map<int, int> ids;
    for (auto& s : parts)
        if (s.id) { ids[s.id] = next; s.id = next++; }
    int root = 0;
    for (int k = 0; k < int(parts.size()); ++k) {
        auto& s = parts[k];
        if (const auto found = ids.find(s.parent); found != ids.end()) s.parent = found->second;
        else root = k;
        for (int& bone : s.skin)
            if (const auto found = ids.find(bone); found != ids.end()) bone = found->second;
    }
    shapes.insert(shapes.begin() + at, parts.begin(), parts.end());
    return at + root;
}

namespace {
// Three box passes per axis approximate a Gaussian. Pixels are premultiplied.
void blur(QImage& image, int radius) {
    if (radius < 1) return;
    const int w = image.width(), h = image.height(), size = 2 * radius + 1;
    std::vector<quint32> line(std::max(w, h));
    const auto pass = [&](quint32* px, int count, int step) {
        for (int i = 0; i < count; ++i) line[i] = px[i * step];
        unsigned sum[4]{};
        const auto add = [&](int i, int sign) {
            if (i < 0 || i >= count) return;  // outside is transparent
            for (int ch = 0; ch < 4; ++ch) sum[ch] += sign * int((line[i] >> (8 * ch)) & 255);
        };
        for (int i = -radius; i <= radius; ++i) add(i, 1);
        for (int i = 0; i < count; ++i) {
            px[i * step] = (sum[0] / size) | (sum[1] / size) << 8 | (sum[2] / size) << 16 | (sum[3] / size) << 24;
            add(i - radius, -1);
            add(i + radius + 1, 1);
        }
    };
    auto* bits = reinterpret_cast<quint32*>(image.bits());
    for (int n = 0; n < 3; ++n) {
        for (int y = 0; y < h; ++y) pass(bits + y * w, w, 1);
        for (int x = 0; x < w; ++x) pass(bits + x, h, w);
    }
}

// Brightness, contrast and saturation run from -1 to 1; hue is in degrees.
void correct(QImage& image, double brightness, double contrast, double saturation, double hue) {
    const double a = hue * M_PI / 180, c = std::cos(a), s = std::sin(a);
    const double m[3][3]{
        {0.213 + c * 0.787 - s * 0.213, 0.715 - c * 0.715 - s * 0.715, 0.072 - c * 0.072 + s * 0.928},
        {0.213 - c * 0.213 + s * 0.143, 0.715 + c * 0.285 + s * 0.140, 0.072 - c * 0.072 - s * 0.283},
        {0.213 - c * 0.213 - s * 0.787, 0.715 - c * 0.715 + s * 0.715, 0.072 + c * 0.928 + s * 0.072}};
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const int alpha = qAlpha(line[x]);
            if (!alpha) continue;
            const QRgb plain = qUnpremultiply(line[x]);
            const double in[3]{qRed(plain) / 255.0, qGreen(plain) / 255.0, qBlue(plain) / 255.0};
            double out[3];
            for (int i = 0; i < 3; ++i) out[i] = m[i][0] * in[0] + m[i][1] * in[1] + m[i][2] * in[2];
            const double grey = 0.213 * out[0] + 0.715 * out[1] + 0.072 * out[2];
            for (double& v : out) {
                v = grey + (v - grey) * (1 + saturation);
                v = (v - 0.5) * (1 + contrast) + 0.5 + brightness;
                v = std::clamp(v, 0.0, 1.0);
            }
            line[x] = qPremultiply(qRgba(qRound(out[0] * 255), qRound(out[1] * 255), qRound(out[2] * 255), alpha));
        }
    }
}

void drawShape(QPainter& p, const Shape& s, int frame, const QPainterPath& path) {
    if (!s.image.isEmpty()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (!s.pixels.isNull()) return p.drawImage(s.localRect(), s.pixels);
        p.setPen(QPen(Qt::red, 3));  // missing file
        p.setBrush(Qt::lightGray);
        p.drawRect(s.localRect());
        return p.drawLine(s.localRect().topLeft(), s.localRect().bottomRight());
    }
    if (s.filled()) {
        p.setPen(Qt::NoPen);
        if (s.color2.isValid()) {
            const QLineF line = s.gradientLine(path.boundingRect());
            QLinearGradient gradient(line.p1(), line.p2());
            gradient.setColorAt(0, s.colorAt(frame));
            gradient.setColorAt(1, s.color2);
            p.setBrush(gradient);
        } else
            p.setBrush(s.colorAt(frame));
        p.drawPath(path);
    } else
        p.strokePath(path, QPen(s.colorAt(frame), 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
}
}

void paint(QPainter& p, const Scene& scene, int frame) {
    p.setRenderHint(QPainter::Antialiasing);
    // Effects are computed at the output's scale, so small previews are cheaper.
    const double detail = std::clamp(std::sqrt(std::abs(p.transform().determinant())), 0.05, 1.0);
    for (int i = 0; i < int(scene.shapes.size()); ++i) {
        const auto& s = scene.shapes[i];
        if (s.group || s.bone || scene.isMask(i) || !scene.visible(i)) continue;
        p.save();
        for (int k : scene.masksOn(i))  // set before the shape's own transform
            p.setClipPath(scene.canvasPath(k, frame), Qt::IntersectClip);
        const double soft = s.at(Blur, frame), shadow = s.at(Shadow, frame);
        // A skinned outline is already in canvas coordinates.
        const QTransform world = scene.skinned(i) ? QTransform() : scene.world(i, frame);
        const QPainterPath shape = scene.skinned(i) ? scene.canvasPath(i, frame) : s.outline();
        p.setOpacity(scene.opacity(i, frame));
        constexpr QPainter::CompositionMode modes[]{QPainter::CompositionMode_SourceOver,
            QPainter::CompositionMode_Multiply, QPainter::CompositionMode_Screen, QPainter::CompositionMode_Overlay,
            QPainter::CompositionMode_Darken, QPainter::CompositionMode_Lighten, QPainter::CompositionMode_Plus};
        p.setCompositionMode(modes[int(s.blend)]);
        const double glow = s.at(Glow, frame), bright = s.at(Brightness, frame),
            contrast = s.at(Contrast, frame), saturation = s.at(Saturation, frame), hue = s.at(Hue, frame);
        const bool recolor = bright != 0 || contrast != 0 || saturation != 0 || hue != 0;
        if (soft <= 0 && shadow <= 0 && glow <= 0 && !recolor && s.erased.empty()) {
            p.setTransform(world, true);
            drawShape(p, s, frame, shape);
        } else {  // filtered shapes go through an offscreen image at scene resolution
            const double pad = soft + 24;
            const QRect area = (scene.bounds(i, frame).adjusted(-pad, -pad, pad, pad)
                & QRectF(0, 0, scene.width, scene.height)
                    .united(scene.camera(frame).inverted().mapRect(QRectF(0, 0, scene.width, scene.height)))
                    .adjusted(-pad, -pad, pad, pad)).toAlignedRect();
            if (!area.isEmpty()) {
                QImage layer(std::max(1, qRound(area.width() * detail)), std::max(1, qRound(area.height() * detail)),
                             QImage::Format_ARGB32_Premultiplied);
                layer.fill(Qt::transparent);
                QPainter lp(&layer);
                lp.setRenderHint(QPainter::Antialiasing);
                lp.setTransform(world * QTransform::fromTranslate(-area.x(), -area.y())
                    * QTransform::fromScale(double(layer.width()) / area.width(), double(layer.height()) / area.height()));
                drawShape(lp, s, frame, shape);
                lp.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                lp.setBrush(Qt::NoBrush);
                for (const auto& e : s.erased) {
                    lp.setPen(QPen(Qt::black, 2 * e.radius, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    lp.drawPolyline(e.points);
                }
                lp.end();
                if (recolor) correct(layer, bright, contrast, saturation, hue);
                if (glow > 0) {  // a soft halo in the shape's own color
                    QImage halo = layer;
                    QPainter hp(&halo);
                    hp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    hp.fillRect(halo.rect(), s.colorAt(frame));
                    hp.end();
                    blur(halo, qRound(6 * detail));
                    const double opacity = p.opacity();
                    p.setOpacity(opacity * glow);
                    p.drawImage(area, halo);
                    p.drawImage(area, halo);  // twice for a visible halo
                    p.setOpacity(opacity);
                }
                if (shadow > 0) {
                    QImage dark = layer;
                    QPainter dp(&dark);
                    dp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    dp.fillRect(dark.rect(), QColor(0, 0, 0, qRound(160 * shadow)));
                    dp.end();
                    blur(dark, qRound(3 * detail));
                    p.drawImage(area.translated(10, 10), dark);
                }
                blur(layer, qRound(soft / 3 * detail));
                p.drawImage(area, layer);
            }
        }
        p.restore();
    }
}

namespace {
QJsonArray toJson(const Track& t) {
    QJsonArray keys;
    for (const auto& [f, k] : t) {
        QJsonArray key{f, k.value, int(k.interp)};
        if (k.interp == Interp::Bezier)
            for (double h : k.handles) key.append(h);
        keys.append(key);
    }
    return keys;
}
bool fromJson(const QJsonValue& v, Track& t) {
    for (const auto& kv : v.toArray()) {
        const auto k = kv.toArray();
        const int interp = k[2].toInt(-1);
        if (interp < 0 || interp > int(Interp::Bezier)
            || k.size() != (interp == int(Interp::Bezier) ? 7 : 3)) return false;
        Key key{k[1].toDouble(), Interp(interp)};
        if (key.interp == Interp::Bezier)
            for (int i = 0; i < 4; ++i)
                key.handles[i] = i % 2 ? k[3 + i].toDouble() : std::clamp(k[3 + i].toDouble(), 0.0, 1.0);
        t[k[0].toInt()] = key;
    }
    return true;
}
}

namespace {
QJsonObject sceneToJson(const Scene& scene, const QDir& folder) {
    QJsonArray shapes;
    for (const auto& s : scene.shapes) {
        QJsonArray tracks;
        for (const auto& t : s.tracks) tracks.append(toJson(t));
        const QJsonArray rgb{toJson(s.rgb[0]), toJson(s.rgb[1]), toJson(s.rgb[2])};
        QJsonArray stroke;
        for (const auto& pt : s.stroke) stroke.append(QJsonArray{pt.x(), pt.y()});
        QJsonArray skin;
        for (int id : s.skin) skin.append(id);
        QJsonArray erased;
        for (const auto& e : s.erased) {
            QJsonArray points;
            for (const auto& pt : e.points) points.append(QJsonArray{pt.x(), pt.y()});
            erased.append(QJsonObject{{"r", e.radius}, {"points", points}});
        }
        QJsonArray expressions;
        for (const auto& e : s.expressions) {
            QJsonArray poses;
            const auto one = [](const std::optional<Key>& k) { return toJson(k ? Track{{0, *k}} : Track{}); };
            for (const auto& pose : e.poses) {
                QJsonArray values;
                for (const auto& k : pose.props) values.append(one(k));
                for (const auto& k : pose.rgb) values.append(one(k));
                poses.append(values);
            }
            expressions.append(QJsonObject{{"name", e.name}, {"poses", poses}});
        }
        QJsonArray converters;
        for (const auto& [p, k] : s.converters) converters.append(QJsonArray{p, k.type, k.a, k.b, k.c});
        QJsonArray nodes;
        for (const auto& n : s.nodes)
            nodes.append(QJsonArray{n.p.x(), n.p.y(), n.in.x(), n.in.y(), n.out.x(), n.out.y()});
        shapes.append(QJsonObject{{"converters", converters}, {"expressions", expressions}, {"erased", erased}, {"blend", int(s.blend)}, {"hidden", s.hidden}, {"locked", s.locked}, {"color2", s.color2.isValid() ? s.color2.name(QColor::HexArgb) : QString()},
            {"angle", s.gradientAngle}, {"text", s.text}, {"font", s.font}, {"textSize", s.textSize}, {"image", s.image.isEmpty() ? QString() : folder.relativeFilePath(s.image)}, {"skin", skin}, {"mask", s.mask}, {"limited", s.limited}, {"min", s.minAngle}, {"max", s.maxAngle}, {"bone", s.bone}, {"tx", s.tip.x()}, {"ty", s.tip.y()}, {"nodes", nodes}, {"closed", s.closed}, {"group", s.group}, {"id", s.id}, {"parent", s.parent},
            {"px", s.pivot.x()}, {"py", s.pivot.y()}, {"stroke", stroke}, {"rgb", rgb},{"name", s.name}, {"ellipse", s.ellipse},
            {"color", s.color.name(QColor::HexArgb)}, {"w", s.size.width()},
            {"h", s.size.height()}, {"tracks", tracks}});
    }
    QJsonArray audio;
    for (const auto& t : scene.audio)
        audio.append(QJsonObject{{"path", folder.relativeFilePath(t.path)}, {"start", t.start}, {"volume", t.volume},
            {"trimIn", t.trimIn}, {"trimOut", t.trimOut}, {"fadeIn", t.fadeIn}, {"fadeOut", t.fadeOut}});
    QJsonArray vertical, horizontal;
    for (double g : scene.verticalGuides) vertical.append(g);
    for (double g : scene.horizontalGuides) horizontal.append(g);
    return {{"notes", scene.notes}, {"transition", int(scene.transition)},
        {"transitionFrames", scene.transitionFrames}, {"vguides", vertical}, {"hguides", horizontal}, {"camera", QJsonArray{toJson(scene.cameraTracks[0]), toJson(scene.cameraTracks[1]),
                                  toJson(scene.cameraTracks[2])}},
        {"audioTracks", audio},
        {"name", scene.name}, {"width", scene.width}, {"height", scene.height},
        {"fps", scene.fps}, {"frames", scene.frames}, {"shapes", shapes}};
}

Result<Scene> sceneFromJson(const QJsonObject& root) {
    Scene sc;
    sc.name = root["name"].toString();
    sc.notes = root["notes"].toString().left(20000);
    sc.transition = Transition(std::clamp(root["transition"].toInt(), 0, int(Transition::Dissolve)));
    sc.transitionFrames = std::clamp(root["transitionFrames"].toInt(12), 0, 2000);
    for (const auto& g : root["vguides"].toArray()) sc.verticalGuides.push_back(g.toDouble());
    for (const auto& g : root["hguides"].toArray()) sc.horizontalGuides.push_back(g.toDouble());
    for (int i = 0; i < 3; ++i)
        if (!fromJson(root["camera"].toArray().at(i), sc.cameraTracks[i]))
            return Result<Scene>::fail("Damaged camera keyframe");
    sc.width = root["width"].toInt();
    sc.height = root["height"].toInt();
    sc.fps = root["fps"].toInt();
    sc.frames = root["frames"].toInt();
    const auto in = [](int v, int max) { return v >= 1 && v <= max; };
    if (!in(sc.width, 8192) || !in(sc.height, 8192)
        || !in(sc.fps, 240) || !in(sc.frames, 100000))
        return Result<Scene>::fail("Not a supported project");
    for (const auto& v : root["shapes"].toArray()) {
        const auto o = v.toObject();
        Shape s;
        s.name = o["name"].toString();
        s.ellipse = o["ellipse"].toBool();
        s.group = o["group"].toBool();
        s.closed = o["closed"].toBool();
        s.bone = o["bone"].toBool();
        if (const auto second = o["color2"].toString(); !second.isEmpty()) s.color2 = QColor(second);
        s.gradientAngle = o["angle"].toDouble(90);
        s.text = o["text"].toString().left(5000);
        s.font = o["font"].toString();
        s.textSize = o["textSize"].toInt(96);
        s.blend = Blend(std::clamp(o["blend"].toInt(), 0, int(Blend::Add)));
        for (const auto& value : o["erased"].toArray()) {
            Erasure e{std::clamp(value.toObject()["r"].toDouble(), 0.1, 10000.0), {}};
            for (const auto& pt : value.toObject()["points"].toArray())
                e.points << QPointF(pt.toArray().at(0).toDouble(), pt.toArray().at(1).toDouble());
            s.erased.push_back(std::move(e));
        }
        for (const auto& value : o["expressions"].toArray()) {
            Expression e{value.toObject()["name"].toString().left(80), {}};
            for (const auto& entry : value.toObject()["poses"].toArray()) {
                const auto values = entry.toArray();
                Pose pose;
                for (int i = 0; i < PropCount + 3; ++i) {
                    Track track;
                    if (!fromJson(values.at(i), track)) return Result<Scene>::fail("Damaged expression");
                    if (!track.empty()) (i < PropCount ? pose.props[i] : pose.rgb[i - PropCount]) = track.begin()->second;
                }
                e.poses.push_back(pose);
            }
            s.expressions.push_back(std::move(e));
        }
        for (const auto& value : o["converters"].toArray()) {
            const auto k = value.toArray();
            const int p = k.at(0).toInt(-1), type = k.at(1).toInt(-1);
            if (p < 0 || p >= PropCount || type < 0 || type > Converter::Step)
                return Result<Scene>::fail("Damaged converter");
            s.converters[p] = {type, k.at(2).toDouble(), k.at(3).toDouble(), k.at(4).toDouble()};
        }
        s.hidden = o["hidden"].toBool();
        s.locked = o["locked"].toBool();
        s.mask = o["mask"].toBool();
        s.image = o["image"].toString();  // resolved by loadProject
        for (const auto& id : o["skin"].toArray()) s.skin.push_back(id.toInt());
        s.limited = o["limited"].toBool();
        s.minAngle = o["min"].toDouble(-180);
        s.maxAngle = o["max"].toDouble(180);
        if (s.minAngle > s.maxAngle) return Result<Scene>::fail("Damaged joint limits: " + s.name);
        s.tip = {o["tx"].toDouble(), o["ty"].toDouble()};
        for (const auto& value : o["nodes"].toArray()) {
            const auto n = value.toArray();
            if (n.size() != 6) return Result<Scene>::fail("Damaged path: " + s.name);
            s.nodes.push_back({{n[0].toDouble(), n[1].toDouble()}, {n[2].toDouble(), n[3].toDouble()},
                               {n[4].toDouble(), n[5].toDouble()}});
        }
        s.id = o["id"].toInt();
        s.parent = o["parent"].toInt();
        s.pivot = {o["px"].toDouble(), o["py"].toDouble()};
        s.color = QColor(o["color"].toString());
        s.size = {o["w"].toDouble(), o["h"].toDouble()};
        for (const auto& pt : o["stroke"].toArray())
            s.stroke << QPointF(pt.toArray().at(0).toDouble(), pt.toArray().at(1).toDouble());
        const auto tracks = o["tracks"].toArray();
        if (tracks.size() < 5 || tracks.size() > PropCount || !s.color.isValid())
            return Result<Scene>::fail("Damaged shape: " + s.name);
        bool good = true;
        for (int p = 0; p < PropCount; ++p) good &= fromJson(tracks[p], s.tracks[p]);
        for (int i = 0; i < 3; ++i) good &= fromJson(o["rgb"].toArray().at(i), s.rgb[i]);
        if (!good) return Result<Scene>::fail("Damaged keyframe in " + s.name);
        sc.shapes.push_back(std::move(s));
    }
    std::set<int> ids;
    for (int i = 0; i < int(sc.shapes.size()); ++i) {
        const auto& s = sc.shapes[i];
        if ((s.id && !ids.insert(s.id).second) || (s.parent && sc.parentIndex(i) < 0))
            return Result<Scene>::fail("Damaged group: " + s.name);
        int steps = 0;
        for (int up = i; up >= 0; up = sc.parentIndex(up))
            if (++steps > int(sc.shapes.size())) return Result<Scene>::fail("Parent loop: " + s.name);
    }
    return Result<Scene>::ok(std::move(sc));
}
}  // namespace

QStringList missingAssets(const std::vector<Scene>& scenes) {
    QStringList out;
    const auto check = [&](const QString& path) {
        if (!path.isEmpty() && !QFile::exists(path) && !out.contains(path)) out << path;
    };
    for (const auto& scene : scenes) {
        for (const auto& s : scene.shapes) check(s.image);
        for (const auto& a : scene.audio) check(a.path);
    }
    return out;
}

int relinkAssets(std::vector<Scene>& scenes, const QString& folder) {
    QHash<QString, QString> found;  // old path -> new path
    QHash<QString, QString> wanted;  // lower-case file name -> old path
    for (const auto& path : missingAssets(scenes)) wanted.insert(QFileInfo(path).fileName().toLower(), path);
    QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
    for (int seen = 0; it.hasNext() && seen < 20000 && !wanted.isEmpty(); ++seen) {
        const auto path = it.next();
        if (const auto old = wanted.take(it.fileName().toLower()); !old.isEmpty()) found.insert(old, path);
    }
    for (auto& scene : scenes) {
        for (auto& s : scene.shapes)
            if (found.contains(s.image)) {
                s.image = found.value(s.image);
                s.pixels = QImage(s.image);
            }
        for (auto& a : scene.audio)
            if (found.contains(a.path)) a.path = found.value(a.path);
    }
    return int(found.size());
}

Result<bool> saveRig(std::vector<Shape> parts, const QString& path) {
    const QFileInfo info(path);
    const QString folder = info.completeBaseName() + "_assets";
    for (auto& s : parts) {
        if (s.image.isEmpty() || s.pixels.isNull()) continue;
        if (!info.absoluteDir().mkpath(folder)) return Result<bool>::fail("Cannot create " + folder);
        const auto copy = info.absoluteDir().filePath(folder + "/" + QFileInfo(s.image).completeBaseName() + ".png");
        if (!s.pixels.save(copy)) return Result<bool>::fail("Cannot write " + copy);
        s.image = copy;
    }
    Scene scene;
    scene.shapes = std::move(parts);
    return saveProject({scene}, path);
}

Result<bool> saveProject(const std::vector<Scene>& scenes, const QString& path) {
    QJsonArray list;
    for (const auto& scene : scenes) list.append(sceneToJson(scene, QFileInfo(path).absoluteDir()));
    const auto data = QJsonDocument(QJsonObject{{"version", 26}, {"scenes", list}}).toJson();
    QSaveFile file(path);  // atomic: the old file survives a failed write
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return Result<bool>::fail(file.errorString());
    return Result<bool>::ok(true);
}

Result<std::vector<Scene>> loadProject(const QString& path) {
    using Out = Result<std::vector<Scene>>;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return Out::fail(file.errorString());
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    const int version = root["version"].toInt();
    if (version < 1 || version > 26) return Out::fail("Not a supported project");
    // Before version 9 the file was a single scene.
    const auto list = version < 9 ? QJsonArray{root} : root["scenes"].toArray();
    if (list.isEmpty() || list.size() > 1000) return Out::fail("Project has no usable scenes");
    std::vector<Scene> scenes;
    for (const auto& item : list) {
        auto r = sceneFromJson(item.toObject());
        if (!r) return Out::fail(r.error());
        auto scene = r.value();
        const auto object = item.toObject();
        auto tracks = object["audioTracks"].toArray();
        if (const auto single = object["audio"].toString(); !single.isEmpty())  // versions 12 and 13
            tracks = {QJsonObject{{"path", single}, {"start", object["audioStart"]}, {"volume", object["volume"]}}};
        if (tracks.size() > 8) return Out::fail("Too many audio tracks");
        for (const auto& value : tracks) {
            const auto t = value.toObject();
            scene.audio.push_back({QDir::cleanPath(QFileInfo(path).absoluteDir().absoluteFilePath(t["path"].toString())),
                std::clamp(t["start"].toInt(), 0, 100000), std::clamp(t["volume"].toDouble(1), 0.0, 1.0),
                std::max(0.0, t["trimIn"].toDouble()), std::max(0.0, t["trimOut"].toDouble()),
                std::max(0.0, t["fadeIn"].toDouble()), std::max(0.0, t["fadeOut"].toDouble())});
        }
        for (auto& s : scene.shapes)
            if (!s.image.isEmpty()) {
                s.image = QDir::cleanPath(QFileInfo(path).absoluteDir().absoluteFilePath(s.image));
                s.pixels = QImage(s.image);
            }
        scenes.push_back(std::move(scene));
    }
    return Out::ok(std::move(scenes));
}

Result<bool> save(const Scene& scene, const QString& path) { return saveProject({scene}, path); }

Result<Scene> load(const QString& path) {
    const auto r = loadProject(path);
    return r ? Result<Scene>::ok(r.value().front()) : Result<Scene>::fail(r.error());
}

Result<int> exportPng(const Scene& scene, const QString& directory,
                      const std::function<bool(int)>& keepGoing, bool transparent) {
    int f = 0;
    while (f < scene.frames) {
        QImage image(scene.width, scene.height, QImage::Format_ARGB32_Premultiplied);
        image.fill(transparent ? Qt::transparent : Qt::white);
        QPainter p(&image);
        p.setTransform(scene.camera(f));
        paint(p, scene, f);
        p.end();
        const auto path = QDir(directory).filePath(QString("frame_%1.png").arg(f, 5, 10, QChar('0')));
        if (!image.save(path)) return Result<int>::fail("Cannot write " + path);
        ++f;
        if (keepGoing && !keepGoing(f)) break;
    }
    return Result<int>::ok(f);
}
}
