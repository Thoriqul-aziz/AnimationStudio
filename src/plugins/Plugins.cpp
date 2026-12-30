#include "plugins/Plugins.h"
#include <QCryptographicHash>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <cmath>

namespace aas::plugins {
namespace {
const QStringList kProps{"x", "y", "rotation", "scale", "opacity", "blur", "shadow",
                         "glow", "brightness", "contrast", "saturation", "hue"};
constexpr qsizetype kMaxOutput = 5 * 1024 * 1024;

QByteArray fingerprintOf(const QString& folder) {
    QStringList files;
    qint64 total = 0;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        files << it.next();
        total += it.fileInfo().size();
        if (it.fileInfo().isSymLink() || total > 50 * 1024 * 1024 || files.size() > 500) return {};
    }
    files.sort();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const auto& path : files) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        hash.addData(QDir(folder).relativeFilePath(path).toUtf8() + '\0');
        hash.addData(QByteArray::number(file.size()) + '\0');
        hash.addData(&file);
    }
    return hash.result().toHex();
}
QStringList strings(const QJsonValue& v) {
    QStringList out;
    for (const auto& item : v.toArray()) out << item.toString();
    return out;
}
}

Result<Plugin> read(const QString& folder) {
    using Out = Result<Plugin>;
    QFile file(folder + "/plugin.json");
    if (!file.open(QIODevice::ReadOnly)) return Out::fail("No plugin.json");
    const auto o = QJsonDocument::fromJson(file.read(100000)).object();
    Plugin p{folder, o["name"].toString().left(60), o["version"].toString().left(30),
             strings(o["program"]), strings(o["permissions"]), strings(o["requires"]), {}, {}};
    for (const auto& value : o["commands"].toArray()) {
        const auto c = value.toObject();
        if (!c["id"].toString().isEmpty() && !c["title"].toString().isEmpty() && p.commands.size() < 20)
            p.commands.append({c["id"].toString(), c["title"].toString().left(60)});
    }
    if (o["apiVersion"].toInt() != 1) return Out::fail("Unsupported plugin API version");
    if (p.name.isEmpty() || p.version.isEmpty() || p.program.isEmpty() || p.commands.isEmpty())
        return Out::fail("plugin.json needs name, version, program and commands");
    p.fingerprint = fingerprintOf(folder);
    if (p.fingerprint.isEmpty()) return Out::fail("Plugin folder is too large, unreadable or has links");
    return Out::ok(std::move(p));
}

QList<Plugin> scan(const QString& root) {
    QList<Plugin> out;
    for (const auto& name : QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (const auto p = read(root + '/' + name)) out << p.value();
    return out;
}

Result<QJsonObject> run(const Plugin& plugin, const QString& command, const Scene& scene,
                        const std::function<bool()>& keepGoing, int timeoutMs) {
    using Out = Result<QJsonObject>;
    if (fingerprintOf(plugin.folder) != plugin.fingerprint) return Out::fail("The plugin's files changed");
    QString program = QDir(plugin.folder).filePath(plugin.program[0]);
    if (!QFileInfo(program).isFile()) program = QStandardPaths::findExecutable(plugin.program[0]);
    if (program.isEmpty() && plugin.program[0] == "python") program = QStandardPaths::findExecutable("python3");
    if (program.isEmpty()) return Out::fail("Program not found: " + plugin.program[0]);

    QJsonObject data{{"width", scene.width}, {"height", scene.height}, {"fps", scene.fps}, {"frames", scene.frames}};
    if (plugin.permissions.contains("read-scene")) {
        QJsonArray shapes;
        for (const auto& s : scene.shapes)
            shapes.append(QJsonObject{{"name", s.name}, {"x", s.at(X, 0)}, {"y", s.at(Y, 0)},
                                      {"w", s.size.width()}, {"h", s.size.height()}, {"locked", s.locked}});
        data["shapes"] = shapes;
    }
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.remove("GEMINI_API_KEY");
    environment.insert("PYTHONDONTWRITEBYTECODE", "1");  // keeps the folder unchanged
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(plugin.folder);
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, plugin.program.mid(1));
    if (!process.waitForStarted()) return Out::fail(process.errorString());
    process.write(QJsonDocument(QJsonObject{{"apiVersion", 1}, {"command", command}, {"scene", data}}).toJson());
    process.closeWriteChannel();
    QByteArray output;
    QElapsedTimer clock;
    clock.start();
    QString problem;
    while (process.state() != QProcess::NotRunning && problem.isEmpty()) {
        process.waitForReadyRead(50);
        output += process.readAllStandardOutput();
        if (output.size() > kMaxOutput) problem = "The plugin produced too much output";
        else if (clock.elapsed() > timeoutMs) problem = "The plugin took too long";
        else if (keepGoing && !keepGoing()) problem = "Cancelled";
    }
    if (!problem.isEmpty()) {
        process.kill();
        process.waitForFinished();
        return Out::fail(problem);
    }
    output += process.readAllStandardOutput();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return Out::fail("The plugin failed");
    const auto reply = QJsonDocument::fromJson(output);
    if (output.size() > kMaxOutput || !reply.isObject()) return Out::fail("The plugin's reply was not valid");
    return Out::ok(reply.object());
}

Result<Scene> apply(const Plugin& plugin, const Scene& scene, const QJsonObject& reply) {
    using Out = Result<Scene>;
    if (!plugin.permissions.contains("edit-scene")) return Out::fail("The plugin may not edit scenes");
    const auto changes = reply["changes"].toArray();
    if (changes.isEmpty() || changes.size() > 1000) return Out::fail("No changes, or too many");
    Scene next = scene;
    const auto number = [](const QJsonValue& v, double limit) {
        return v.isDouble() && std::abs(v.toDouble()) <= limit;
    };
    for (const auto& value : changes) {
        const auto c = value.toObject();
        const auto op = c["op"].toString();
        if (op == "addShape") {
            const auto type = c["type"].toString();
            Shape s;
            s.color = QColor(c["color"].toString("#5aa0e6"));
            if ((type != "rectangle" && type != "ellipse") || !s.color.isValid() || next.shapes.size() >= 5000
                || !number(c["x"], 1e6) || !number(c["y"], 1e6) || !number(c["w"], 1e5) || !number(c["h"], 1e5))
                return Out::fail("Bad addShape change");
            s.ellipse = type == "ellipse";
            s.name = c["name"].toString("Plugin shape").left(80);
            s.size = {std::abs(c["w"].toDouble()), std::abs(c["h"].toDouble())};
            s.tracks[X][0] = {c["x"].toDouble(), Interp::Linear};
            s.tracks[Y][0] = {c["y"].toDouble(), Interp::Linear};
            next.shapes.push_back(std::move(s));
        } else if (op == "setKeys") {
            const int shape = c["shape"].toInt(-1), prop = int(kProps.indexOf(c["property"].toString()));
            if (shape < 0 || shape >= int(next.shapes.size()) || prop < 0 || !next.editable(shape))
                return Out::fail("Bad setKeys change, or the shape is locked or hidden");
            for (const auto& entry : c["keys"].toArray()) {
                const auto k = entry.toArray();
                const double frame = k.at(0).toDouble(-1);
                if (!number(k.at(1), 1e6) || frame < 0 || frame >= next.frames) return Out::fail("Bad key");
                next.shapes[shape].tracks[prop][int(frame)] = {k.at(1).toDouble(), Interp::Linear};
            }
        } else
            return Out::fail("Unknown change: " + op.left(40));
    }
    return Out::ok(std::move(next));
}
}
