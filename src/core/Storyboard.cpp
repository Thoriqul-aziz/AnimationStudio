#include "core/Storyboard.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace aas {
void Storyboard::merge(const std::vector<Panel>& suggestions) {
    std::erase_if(panels, [](const Panel& p) { return !p.approved; });
    panels.insert(panels.end(), suggestions.begin(), suggestions.end());
}

QString illustrationPrompt(const Panel& panel, const std::vector<Character>& library, QStringList& references) {
    QStringList out{panel.imagePrompt.trimmed().isEmpty() ? panel.action : panel.imagePrompt};
    if (!panel.location.isEmpty()) out << "Location: " + panel.location;
    if (!panel.camera.isEmpty()) out << "Camera: " + panel.camera;
    references.clear();
    const auto names = panel.characters.split(',', Qt::SkipEmptyParts);
    for (const auto& c : library)
        for (const auto& name : names)
            if (name.trimmed().compare(c.name, Qt::CaseInsensitive) == 0) {
                out << c.promptText();
                references << c.images;
                break;
            }
    return out.join("\n\n");
}

Scene sceneFromPanel(const Panel& panel, const Scene& like) {
    Scene scene;
    scene.width = like.width;
    scene.height = like.height;
    scene.fps = like.fps;
    scene.frames = std::clamp(qRound(panel.seconds * like.fps), 1, 100000);
    const QImage image(panel.image);
    if (!image.isNull()) {
        Shape s;
        s.name = "Storyboard art";
        s.image = panel.image;
        s.pixels = image;
        s.size = image.size().scaled(scene.width, scene.height, Qt::KeepAspectRatio);
        s.tracks[X][0] = {scene.width / 2.0, Interp::Linear};
        s.tracks[Y][0] = {scene.height / 2.0, Interp::Linear};
        scene.shapes.push_back(std::move(s));
    }
    return scene;
}

std::vector<Panel> panelsFromJson(const QJsonArray& list) {
    std::vector<Panel> out;
    for (const auto& value : list) {
        if (out.size() >= 500) break;
        const auto o = value.toObject();
        Panel p{o["title"].toString(), o["location"].toString(), o["characters"].toString(),
                o["action"].toString(), o["dialogue"].toString(), o["camera"].toString(),
                o["imagePrompt"].toString(), o["link"].toString()};
        p.seconds = std::clamp(o["seconds"].toDouble(3), 0.5, 600.0);
        p.approved = o["approved"].toBool();
        out.push_back(std::move(p));
    }
    return out;
}

Result<Storyboard> loadStoryboard(const QString& projectDir) {
    using Out = Result<Storyboard>;
    QFile file(projectDir + "/storyboard.json");
    if (!file.exists()) return Out::ok({});
    if (!file.open(QIODevice::ReadOnly)) return Out::fail(file.errorString());
    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) return Out::fail("The storyboard file is damaged: " + file.fileName());
    Storyboard board{document["script"].toString(), panelsFromJson(document["panels"].toArray())};
    const auto list = document["panels"].toArray();
    for (size_t i = 0; i < board.panels.size(); ++i)  // paths are stored relative to the project
        if (const auto image = list[int(i)].toObject()["image"].toString(); !image.isEmpty())
            board.panels[i].image = QDir::cleanPath(QDir(projectDir).absoluteFilePath(image));
    return Out::ok(std::move(board));
}

Result<bool> saveStoryboard(const QString& projectDir, const Storyboard& board) {
    QJsonArray list;
    for (const auto& p : board.panels)
        list.append(QJsonObject{{"title", p.title}, {"location", p.location}, {"characters", p.characters},
            {"action", p.action}, {"dialogue", p.dialogue}, {"camera", p.camera},
            {"imagePrompt", p.imagePrompt}, {"link", p.link}, {"seconds", p.seconds},
            {"image", p.image.isEmpty() ? QString() : QDir(projectDir).relativeFilePath(p.image)}, {"approved", p.approved}});
    const auto data = QJsonDocument(QJsonObject{{"script", board.script}, {"panels", list}}).toJson();
    QSaveFile file(projectDir + "/storyboard.json");
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return Result<bool>::fail(file.errorString());
    return Result<bool>::ok(true);
}
}
