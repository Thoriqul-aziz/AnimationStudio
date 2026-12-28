#pragma once
#include "core/Result.h"
#include <QJsonArray>
#include <vector>

namespace aas {
struct Panel {
    QString title{}, location{}, characters{}, action{}, dialogue{}, camera{}, imagePrompt{};
    QString link{};  // name of the animation scene made from this panel
    double seconds = 3;
    bool approved = false;
};
struct Storyboard {
    QString script;
    std::vector<Panel> panels;
    // New suggestions replace only unapproved panels.
    void merge(const std::vector<Panel>& suggestions);
};
std::vector<Panel> panelsFromJson(const QJsonArray& list);
// <project>/storyboard.json. Missing is empty; damaged is an error.
Result<Storyboard> loadStoryboard(const QString& projectDir);
Result<bool> saveStoryboard(const QString& projectDir, const Storyboard& board);
}
