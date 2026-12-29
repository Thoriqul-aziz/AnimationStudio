#pragma once
#include "core/Result.h"
#include <QStringList>
#include <vector>

namespace aas {
struct Character {
    QString name, description, clothing, colors, face, style;
    QStringList images;   // absolute paths
    QStringList history;  // prompts used with this character
    QString promptText() const;
};
// Kept in <project>/assets/characters/, so the library moves with the project.
// A missing file is an empty library; a damaged one is an error.
Result<std::vector<Character>> loadCharacters(const QString& projectDir);
// Copies images from elsewhere into the library.
Result<bool> saveCharacters(const QString& projectDir, std::vector<Character> characters);
}
