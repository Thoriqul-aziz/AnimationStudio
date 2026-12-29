#include "core/Characters.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

namespace aas {
static QDir libraryDir(const QString& project) { return QDir(project + "/assets/characters"); }

QString Character::promptText() const {
    QStringList out{"Character: " + name};
    const std::pair<const char*, const QString*> fields[]{{"Description", &description},
        {"Clothing", &clothing}, {"Colors", &colors}, {"Face", &face}, {"Art style", &style}};
    for (const auto& [label, text] : fields)
        if (!text->trimmed().isEmpty()) out << QString(label) + ": " + text->trimmed();
    return out.join('\n');
}

Result<std::vector<Character>> loadCharacters(const QString& projectDir) {
    using Out = Result<std::vector<Character>>;
    const QDir dir = libraryDir(projectDir);
    QFile file(dir.filePath("characters.json"));
    if (!file.exists()) return Out::ok({});
    if (!file.open(QIODevice::ReadOnly)) return Out::fail(file.errorString());
    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isArray()) return Out::fail("The character library file is damaged: " + file.fileName());
    std::vector<Character> out;
    for (const auto& value : document.array()) {
        const auto o = value.toObject();
        Character c{o["name"].toString(), o["description"].toString(), o["clothing"].toString(),
                    o["colors"].toString(), o["face"].toString(), o["style"].toString(), {}, {}};
        for (const auto& image : o["images"].toArray())
            c.images << QDir::cleanPath(dir.absoluteFilePath(image.toString()));
        for (const auto& entry : o["history"].toArray()) c.history << entry.toString();
        out.push_back(std::move(c));
    }
    return Out::ok(std::move(out));
}

Result<bool> saveCharacters(const QString& projectDir, std::vector<Character> characters) {
    const QDir dir = libraryDir(projectDir);
    if (!dir.mkpath(".")) return Result<bool>::fail("Cannot create " + dir.path());
    QJsonArray list;
    for (auto& c : characters) {
        QJsonArray images;
        for (const auto& path : c.images) {
            QString name = dir.relativeFilePath(path);
            if (name.contains('/') || name.contains(':')) {  // outside the library: copy in
                name = QUuid::createUuid().toString(QUuid::WithoutBraces) + ".png";
                if (!QFile::copy(path, dir.filePath(name)))
                    return Result<bool>::fail("Cannot copy " + path);
            }
            images.append(name);
        }
        list.append(QJsonObject{{"name", c.name}, {"description", c.description}, {"clothing", c.clothing},
            {"colors", c.colors}, {"face", c.face}, {"style", c.style}, {"images", images},
            {"history", QJsonArray::fromStringList(c.history.mid(std::max<qsizetype>(0, c.history.size() - 100)))}});
    }
    QSaveFile file(dir.filePath("characters.json"));
    const auto data = QJsonDocument(list).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return Result<bool>::fail(file.errorString());
    return Result<bool>::ok(true);
}
}
