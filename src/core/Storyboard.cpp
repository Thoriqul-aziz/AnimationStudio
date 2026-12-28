#include "core/Storyboard.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace aas {
void Storyboard::merge(const std::vector<Panel>& suggestions) {
    std::erase_if(panels, [](const Panel& p) { return !p.approved; });
    panels.insert(panels.end(), suggestions.begin(), suggestions.end());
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
    return Out::ok({document["script"].toString(), panelsFromJson(document["panels"].toArray())});
}

Result<bool> saveStoryboard(const QString& projectDir, const Storyboard& board) {
    QJsonArray list;
    for (const auto& p : board.panels)
        list.append(QJsonObject{{"title", p.title}, {"location", p.location}, {"characters", p.characters},
            {"action", p.action}, {"dialogue", p.dialogue}, {"camera", p.camera},
            {"imagePrompt", p.imagePrompt}, {"link", p.link}, {"seconds", p.seconds}, {"approved", p.approved}});
    const auto data = QJsonDocument(QJsonObject{{"script", board.script}, {"panels", list}}).toJson();
    QSaveFile file(projectDir + "/storyboard.json");
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return Result<bool>::fail(file.errorString());
    return Result<bool>::ok(true);
}
}
