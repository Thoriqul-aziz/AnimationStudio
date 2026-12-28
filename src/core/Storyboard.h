#pragma once
#include "core/Characters.h"
#include "core/Scene.h"
#include <QJsonArray>
#include <vector>

namespace aas {
struct Panel {
    QString title{}, location{}, characters{}, action{}, dialogue{}, camera{}, imagePrompt{};
    QString link{};  // name of the animation scene made from this panel
    double seconds = 3;
    bool approved = false;
    QString image{};  // absolute path of the illustration
};
struct Storyboard {
    QString script;
    std::vector<Panel> panels;
    // New suggestions replace only unapproved panels.
    void merge(const std::vector<Panel>& suggestions);
};
// Text for the image model; adds details and references of characters named in the panel.
QString illustrationPrompt(const Panel& panel, const std::vector<Character>& library, QStringList& references);
// An animation scene for a panel, sized like `like`, with the illustration as its background.
Scene sceneFromPanel(const Panel& panel, const Scene& like);
std::vector<Panel> panelsFromJson(const QJsonArray& list);
// <project>/storyboard.json. Missing is empty; damaged is an error.
Result<Storyboard> loadStoryboard(const QString& projectDir);
Result<bool> saveStoryboard(const QString& projectDir, const Storyboard& board);
}
