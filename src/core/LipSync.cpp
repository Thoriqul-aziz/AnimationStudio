#include "core/LipSync.h"
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <cmath>

namespace aas {
std::vector<int> mouthLevels(const Waveform& wave, const AudioTrack& track, int fps, int frames, int levels) {
    std::vector<int> out(std::max(frames, 0), 0);
    if (levels < 2 || fps < 1) return out;
    const double total = track.length(wave.seconds);
    std::vector<float> loudness(out.size(), 0);
    float maximum = 0;
    for (int f = track.start; f < frames; ++f) {
        const double from = double(f - track.start) / fps;
        if (from >= total) break;
        const double to = std::min(total, from + 1.0 / fps);
        const auto first = size_t((track.trimIn + from) * Waveform::kPeaksPerSecond);
        const auto last = size_t((track.trimIn + to) * Waveform::kPeaksPerSecond);
        for (size_t i = first; i < std::max(last, first + 1) && i < wave.peaks.size(); ++i)
            loudness[f] = std::max(loudness[f], wave.peaks[i]);
        maximum = std::max(maximum, loudness[f]);
    }
    if (maximum < 0.02f) return out;  // silence
    constexpr double quiet = 0.08;    // share of the loudest frame that still counts as closed
    for (size_t f = 0; f < out.size(); ++f) {
        const double x = loudness[f] / maximum;
        if (x > quiet) out[f] = std::min(levels - 1, 1 + int((x - quiet) / (1 - quiet) * (levels - 1)));
    }
    // Hold every shape for at least two frames to avoid flicker.
    for (size_t f = 1; f + 1 < out.size(); ++f)
        if (out[f] != out[f - 1] && out[f] != out[f + 1]) out[f] = out[f - 1];
    return out;
}

Result<std::vector<Cue>> runRhubarb(const QString& program, const QString& wav, bool english,
                                    const std::function<bool()>& keepGoing) {
    using Out = Result<std::vector<Cue>>;
    QTemporaryDir dir;
    const auto json = dir.filePath("cues.json");
    QProcess process;
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(dir.filePath("errors.txt"));  // progress output can be long
    process.start(program, {"-r", english ? "pocketSphinx" : "phonetic", "-f", "json", "-o", json, wav});
    if (!process.waitForStarted()) return Out::fail("Cannot start Rhubarb: " + process.errorString());
    while (!process.waitForFinished(100)) {
        if (process.state() == QProcess::NotRunning) break;
        if (keepGoing && !keepGoing()) {
            process.kill();
            process.waitForFinished();
            return Out::fail("Cancelled");
        }
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        QFile errors(dir.filePath("errors.txt"));
        const bool opened = errors.open(QIODevice::ReadOnly);
        return Out::fail("Rhubarb failed: " + (opened ? QString::fromUtf8(errors.readAll()).right(600) : QString()));
    }
    QFile file(json);
    if (!file.open(QIODevice::ReadOnly)) return Out::fail("Rhubarb wrote no result");
    std::vector<Cue> cues;
    for (const auto& value : QJsonDocument::fromJson(file.readAll())["mouthCues"].toArray()) {
        const auto o = value.toObject();
        const auto shape = o["value"].toString();
        if (shape.size() == 1) cues.push_back({o["start"].toDouble(), o["end"].toDouble(), shape[0]});
    }
    if (cues.empty()) return Out::fail("Rhubarb found no mouth shapes");
    return Out::ok(std::move(cues));
}

Result<std::vector<int>> cueLevels(const Scene& scene, int group, const std::vector<Cue>& cues,
                                   const AudioTrack& track) {
    using Out = Result<std::vector<int>>;
    const auto shapes = mouthShapes(scene, group);
    QHash<QChar, int> named;
    for (int n = 0; n < int(shapes.size()); ++n) {
        const auto name = scene.shapes[shapes[n]].name.trimmed();
        if (!name.isEmpty() && (name.size() == 1 || !name[1].isLetter())) named[name[0].toUpper()] = n;
    }
    for (const char required : {'A', 'B', 'C', 'D'})
        if (!named.contains(required)) return Out::fail("Name mouth shapes A, B, C and D (E, F, G, H, X optional)");
    const QHash<QChar, QChar> substitute{{'X', 'A'}, {'E', 'C'}, {'F', 'B'}, {'G', 'A'}, {'H', 'C'}};
    const auto pick = [&](QChar c) { return named.value(c, named.value(substitute.value(c, 'A'))); };
    std::vector<int> out(scene.frames, pick('X'));
    for (int f = track.start; f < scene.frames; ++f) {
        // Sample the middle of the frame, in file time.
        const double at = track.trimIn + (f - track.start + 0.5) / scene.fps;
        if (track.trimOut > 0 && at >= track.trimOut) break;
        for (const auto& cue : cues)
            if (at >= cue.start && at < cue.end) { out[f] = pick(cue.shape); break; }
    }
    return Out::ok(std::move(out));
}

std::vector<int> mouthShapes(const Scene& scene, int group) {
    std::vector<int> out;
    if (group < 0 || group >= int(scene.shapes.size()) || !scene.shapes[group].group) return out;
    for (int i = 0; i < int(scene.shapes.size()); ++i) {
        const auto& s = scene.shapes[i];
        if (scene.parentIndex(i) == group && !s.group && !s.bone && !s.mask) out.push_back(i);
    }
    return out;
}

bool applyLipSync(Scene& scene, int group, const std::vector<int>& levels) {
    const auto shapes = mouthShapes(scene, group);
    if (shapes.size() < 2 || levels.empty()) return false;
    for (int n = 0; n < int(shapes.size()); ++n) {
        Track& opacity = scene.shapes[shapes[n]].tracks[Opacity];
        opacity.clear();
        for (int f = 0; f < int(levels.size()); ++f)
            if (f == 0 || (levels[f] == n) != (levels[f - 1] == n))
                opacity[f] = {levels[f] == n ? 1.0 : 0.0, Interp::Constant};
    }
    return true;
}
}
