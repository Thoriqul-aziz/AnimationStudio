#include "core/Video.h"
#include "core/Movie.h"
#include "core/Wav.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace aas {
namespace {
struct Source {
    int fps, frames;
    std::vector<AudioTrack> audio;
    std::function<Result<int>(const QString&, const std::function<bool(int)>&, bool)> write;  // frame_%05d.png
};

Result<bool> encode(const Source& scene, const QString& ffmpeg, const QString& output,
                    const std::function<bool(int)>& keepGoing, bool transparent) {
    using Out = Result<bool>;
    const QString kind = QFileInfo(output).suffix().toLower();
    if (kind != "mp4" && kind != "webm" && kind != "mov" && kind != "gif")
        return Out::fail("Use .mp4, .webm, .mov or .gif");
    transparent = transparent && kind != "mp4";
    for (const auto& t : scene.audio)
        if (!QFile::exists(t.path)) return Out::fail("Audio file is missing: " + t.path);
    QTemporaryDir frames;
    if (!frames.isValid()) return Out::fail(frames.errorString());
    bool cancelled = false;
    const auto report = [&](int done) {
        cancelled = keepGoing && !keepGoing(done);
        return !cancelled;
    };
    const auto rendered = scene.write(frames.path(), report, transparent);
    if (!rendered) return Out::fail(rendered.error());
    if (cancelled) return Out::fail("Cancelled");

    const QString part = QFileInfo(output).absoluteFilePath() + ".part." + kind;
    QStringList args{"-y", "-nostdin", "-loglevel", "error",
                     "-framerate", QString::number(scene.fps), "-i", "frame_%05d.png"};
    QString graph, labels;
    int used = 0;
    for (const auto& t : kind == "gif" ? std::vector<AudioTrack>{} : scene.audio) {
        const auto wave = readWav(t.path);
        if (!wave) return Out::fail(t.path + ": " + wave.error());
        const double length = t.length(wave.value().seconds);
        if (length <= 0) continue;  // trimmed away completely
        args << "-i" << t.path;
        QString chain = QString("atrim=start=%1:duration=%2,asetpts=PTS-STARTPTS")
            .arg(t.trimIn, 0, 'f', 4).arg(length, 0, 'f', 4);
        if (t.fadeIn > 0) chain += QString(",afade=t=in:d=%1").arg(t.fadeIn, 0, 'f', 4);
        if (t.fadeOut > 0)
            chain += QString(",afade=t=out:st=%1:d=%2")
                .arg(std::max(0.0, length - t.fadeOut), 0, 'f', 4).arg(std::min(t.fadeOut, length), 0, 'f', 4);
        ++used;
        graph += QString("[%1:a]%2,volume=%3,adelay=%4:all=1[a%1];")
            .arg(used).arg(chain).arg(t.volume).arg(qint64(t.start) * 1000 / scene.fps);
        labels += QString("[a%1]").arg(used);
    }
    if (used) {
        graph += labels + QString("amix=inputs=%1:duration=longest:normalize=0[mix]").arg(used);
        args << "-filter_complex" << graph << "-map" << "0:v" << "-map" << "[mix]" << "-c:a" << (kind == "webm" ? "libopus" : kind == "mov" ? "pcm_s16le" : "aac");
    }
    if (kind == "gif") {  // one palette for the whole clip
        args << "-vf" << "split[a][b];[a]palettegen=reserve_transparent=1[p];[b][p]paletteuse=alpha_threshold=128"
             << "-loop" << "0";
    } else {
        args << "-vf" << "pad=ceil(iw/2)*2:ceil(ih/2)*2:color=black@0";  // 4:2:0 needs even sizes
        if (kind == "webm")
            args << "-c:v" << "libvpx-vp9" << "-b:v" << "6M" << "-pix_fmt" << (transparent ? "yuva420p" : "yuv420p");
        else if (kind == "mov")
            args << "-c:v" << "prores_ks" << "-profile:v" << (transparent ? "4" : "3")
                 << "-pix_fmt" << (transparent ? "yuva444p10le" : "yuv422p10le");
        else {
#ifdef Q_OS_WIN
            const QString encoder = "h264_mf";  // Windows encoder, present in LGPL builds
#else
            const QString encoder = "libx264";
#endif
            args << "-c:v" << encoder << "-b:v" << "8M" << "-pix_fmt" << "yuv420p";
        }
    }
    // -t keeps long audio from extending the video.
    args << "-t" << QString::number(double(scene.frames) / scene.fps, 'f', 6)
         << part;
    QProcess process;
    process.setWorkingDirectory(frames.path());
    process.start(ffmpeg, args);
    if (!process.waitForStarted()) return Out::fail("Cannot start FFmpeg: " + process.errorString());
    while (!process.waitForFinished(100)) {
        if (process.state() == QProcess::NotRunning) break;
        if (!report(scene.frames)) {
            process.kill();
            process.waitForFinished();
            QFile::remove(part);
            return Out::fail("Cancelled");
        }
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        QFile::remove(part);
        return Out::fail("FFmpeg failed: " + QString::fromUtf8(process.readAllStandardError()).right(600));
    }
    if (QFile::exists(output) && !QFile::remove(output))
        return Out::fail("Cannot replace " + output + ". The video is at " + part);
    if (!QFile::rename(part, output)) return Out::fail("The video is at " + part);
    return Out::ok(true);
}

}  // namespace

Result<bool> encodeVideo(const Scene& scene, const QString& ffmpeg, const QString& output,
                         const std::function<bool(int)>& keepGoing, bool transparent) {
    const Source source{scene.fps, scene.frames, scene.audio,
        [&](const QString& folder, const std::function<bool(int)>& go, bool clear) {
            return exportPng(scene, folder, go, clear);
        }};
    return encode(source, ffmpeg, output, keepGoing, transparent);
}

Result<bool> encodeMovie(const std::vector<Scene>& scenes, const QString& ffmpeg, const QString& output,
                         const std::function<bool(int)>& keepGoing) {
    const auto plan = planMovie(scenes);
    if (!plan) return Result<bool>::fail(plan.error());
    const MoviePlan& movie = plan.value();
    const Source source{scenes.front().fps, movie.frames, movie.audio,
        [&](const QString& folder, const std::function<bool(int)>& go, bool) {
            for (int f = 0; f < movie.frames; ++f) {
                const auto path = folder + QString("/frame_%1.png").arg(f, 5, 10, QChar('0'));
                if (!movieFrame(scenes, movie, f).save(path)) return Result<int>::fail("Cannot write " + path);
                if (go && !go(f + 1)) break;
            }
            return Result<int>::ok(movie.frames);
        }};
    return encode(source, ffmpeg, output, keepGoing, false);
}

std::vector<RenderJob> queueScenes(const std::vector<Scene>& scenes, const QString& folder) {
    static const QRegularExpression invalid(R"([<>:"/\\|?*\x00-\x1f])");
    std::vector<RenderJob> jobs;
    for (const auto& scene : scenes) {
        QString name = scene.name.isEmpty() ? QString("Scene") : scene.name.left(80);
        name.replace(invalid, "_");
        const auto file = QString("%1 - %2.mp4").arg(jobs.size() + 1, 2, 10, QChar('0')).arg(name);
        jobs.push_back({scene, QDir(folder).filePath(file)});
    }
    return jobs;
}

int renderQueue(std::vector<RenderJob>& jobs, const QString& ffmpeg,
                const std::function<bool(int, int)>& keepGoing) {
    int succeeded = 0;
    bool cancelled = false;
    for (int i = 0; i < int(jobs.size()) && !cancelled; ++i) {
        auto& job = jobs[i];
        const auto r = encodeVideo(job.scene, ffmpeg, job.output, [&](int done) {
            cancelled = keepGoing && !keepGoing(i, done);
            return !cancelled;
        });
        job.status = r ? QString("Done") : r.error();
        succeeded += bool(r);
    }
    return succeeded;
}
}
