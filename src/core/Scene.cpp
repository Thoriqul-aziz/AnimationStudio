#include "core/Scene.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace aas {
double Shape::at(Prop p, int frame) const {
    const Track& t = tracks[p];
    if (t.empty()) return kDefaults[p];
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
    }
    return prev->second.value + u * (next->second.value - prev->second.value);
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
        p.setBrush(s.color);
        const QRectF r(QPointF(-s.size.width() / 2, -s.size.height() / 2), s.size);
        if (!s.stroke.isEmpty()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(s.color, 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(s.stroke);
        } else if (s.ellipse) p.drawEllipse(r);
        else p.drawRect(r);
        p.restore();
    }
}

Result<bool> save(const Scene& scene, const QString& path) {
    QJsonArray shapes;
    for (const auto& s : scene.shapes) {
        QJsonArray tracks;
        for (const auto& t : s.tracks) {
            QJsonArray keys;
            for (const auto& [f, k] : t) keys.append(QJsonArray{f, k.value, int(k.interp)});
            tracks.append(keys);
        }
        QJsonArray stroke;
        for (const auto& pt : s.stroke) stroke.append(QJsonArray{pt.x(), pt.y()});
        shapes.append(QJsonObject{{"stroke", stroke},{"name", s.name}, {"ellipse", s.ellipse},
            {"color", s.color.name(QColor::HexArgb)}, {"w", s.size.width()},
            {"h", s.size.height()}, {"tracks", tracks}});
    }
    const QJsonObject root{{"version", 2}, {"width", scene.width}, {"height", scene.height},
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
    if ((root["version"].toInt() != 1 && root["version"].toInt() != 2) || !in(sc.width, 8192) || !in(sc.height, 8192)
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
        for (int p = 0; p < PropCount; ++p)
            for (const auto& kv : tracks[p].toArray()) {
                const auto k = kv.toArray();
                const int interp = k[2].toInt(-1);
                if (k.size() != 3 || interp < 0 || interp > int(Interp::EaseInOut))
                    return Result<Scene>::fail("Damaged keyframe in " + s.name);
                s.tracks[p][k[0].toInt()] = {k[1].toDouble(), Interp(interp)};
            }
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
