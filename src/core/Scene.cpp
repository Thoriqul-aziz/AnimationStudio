#include "core/Scene.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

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

double Shape::at(Prop p, int frame) const {
    const double v = valueAt(tracks[p], frame, kDefaults[p]);
    return p == Scale || p == Opacity ? std::max(v, 0.0) : v;  // handles may overshoot
}

QColor Shape::colorAt(int frame) const {
    const auto channel = [&](int i, int base) {
        return std::clamp(qRound(valueAt(rgb[i], frame, base)), 0, 255);
    };
    return QColor(channel(0, color.red()), channel(1, color.green()), channel(2, color.blue()), color.alpha());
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
    t.translate(at(X, frame), at(Y, frame));
    t.rotate(at(Rotation, frame));
    t.scale(at(Scale, frame), at(Scale, frame));
    return t;
}

void paint(QPainter& p, const Scene& scene, int frame) {
    p.setRenderHint(QPainter::Antialiasing);
    for (const auto& s : scene.shapes) {
        p.save();
        p.setTransform(s.transform(frame), true);
        p.setOpacity(s.at(Opacity, frame));
        p.setPen(Qt::NoPen);
        p.setBrush(s.colorAt(frame));
        const QRectF r(QPointF(-s.size.width() / 2, -s.size.height() / 2), s.size);
        if (!s.stroke.isEmpty()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(s.colorAt(frame), 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(s.stroke);
        } else if (s.ellipse) p.drawEllipse(r);
        else p.drawRect(r);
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

Result<bool> save(const Scene& scene, const QString& path) {
    QJsonArray shapes;
    for (const auto& s : scene.shapes) {
        QJsonArray tracks;
        for (const auto& t : s.tracks) tracks.append(toJson(t));
        const QJsonArray rgb{toJson(s.rgb[0]), toJson(s.rgb[1]), toJson(s.rgb[2])};
        QJsonArray stroke;
        for (const auto& pt : s.stroke) stroke.append(QJsonArray{pt.x(), pt.y()});
        shapes.append(QJsonObject{{"stroke", stroke}, {"rgb", rgb},{"name", s.name}, {"ellipse", s.ellipse},
            {"color", s.color.name(QColor::HexArgb)}, {"w", s.size.width()},
            {"h", s.size.height()}, {"tracks", tracks}});
    }
    const QJsonObject root{{"version", 3}, {"width", scene.width}, {"height", scene.height},
        {"fps", scene.fps}, {"frames", scene.frames}, {"shapes", shapes}};
    QSaveFile file(path);  // atomic: the old file survives a failed write
    const auto data = QJsonDocument(root).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return Result<bool>::fail(file.errorString());
    return Result<bool>::ok(true);
}

Result<Scene> load(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return Result<Scene>::fail(file.errorString());
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    Scene sc;
    sc.width = root["width"].toInt();
    sc.height = root["height"].toInt();
    sc.fps = root["fps"].toInt();
    sc.frames = root["frames"].toInt();
    const auto in = [](int v, int max) { return v >= 1 && v <= max; };
    if (!in(root["version"].toInt(), 3) || !in(sc.width, 8192) || !in(sc.height, 8192)
        || !in(sc.fps, 240) || !in(sc.frames, 100000))
        return Result<Scene>::fail("Not a supported project");
    for (const auto& v : root["shapes"].toArray()) {
        const auto o = v.toObject();
        Shape s;
        s.name = o["name"].toString();
        s.ellipse = o["ellipse"].toBool();
        s.color = QColor(o["color"].toString());
        s.size = {o["w"].toDouble(), o["h"].toDouble()};
        for (const auto& pt : o["stroke"].toArray())
            s.stroke << QPointF(pt.toArray()[0].toDouble(), pt.toArray()[1].toDouble());
        const auto tracks = o["tracks"].toArray();
        if (tracks.size() != PropCount || !s.color.isValid())
            return Result<Scene>::fail("Damaged shape: " + s.name);
        bool good = true;
        for (int p = 0; p < PropCount; ++p) good &= fromJson(tracks[p], s.tracks[p]);
        for (int i = 0; i < 3; ++i) good &= fromJson(o["rgb"].toArray()[i], s.rgb[i]);
        if (!good) return Result<Scene>::fail("Damaged keyframe in " + s.name);
        sc.shapes.push_back(std::move(s));
    }
    return Result<Scene>::ok(std::move(sc));
}

Result<int> exportPng(const Scene& scene, const QString& directory,
                      const std::function<bool(int)>& keepGoing) {
    int f = 0;
    while (f < scene.frames) {
        QImage image(scene.width, scene.height, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter p(&image);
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
