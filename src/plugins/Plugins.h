#pragma once
#include "core/Scene.h"
#include <QJsonObject>

// Plugins are separate programs: JSON on stdin, proposed changes on stdout.
// They run with the user's rights; permissions only limit what the app sends and accepts.
namespace aas::plugins {
struct Plugin {
    QString folder, name, version;
    QStringList program, permissions, requires_;
    QList<std::pair<QString, QString>> commands;  // id, title
    QByteArray fingerprint;                       // of every file; approval is tied to it
};
Result<Plugin> read(const QString& folder);
QList<Plugin> scan(const QString& root);  // invalid folders are left out
// Runs one command. keepGoing returning false cancels.
Result<QJsonObject> run(const Plugin& plugin, const QString& command, const Scene& scene,
                        const std::function<bool()>& keepGoing = {}, int timeoutMs = 30000);
// All changes are checked first: on any error the scene is returned untouched.
Result<Scene> apply(const Plugin& plugin, const Scene& scene, const QJsonObject& reply);
}
