#include "core/Video.h"
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

namespace aas {
Result<bool> exportMp4(const Scene& scene, const QString& ffmpeg, const QString& output,
                       const std::function<bool(int)>& keepGoing) {
    using Out = Result<bool>;
    if (!scene.audio.isEmpty() && !QFile::exists(scene.audio))
        return Out::fail("Audio file is missing: " + scene.audio);
    QTemporaryDir frames;
    if (!frames.isValid()) return Out::fail(frames.errorString());
    bool cancelled = false;
    const auto report = [&](int done) {
        cancelled = keepGoing && !keepGoing(done);
        return !cancelled;
    };
    const auto rendered = exportPng(scene, frames.path(), report);
    if (!rendered) return Out::fail(rendered.error());
    if (cancelled) return Out::fail("Cancelled");

    const QString part = QFileInfo(output).absoluteFilePath() + ".part.mp4";
    QStringList args{"-y", "-nostdin", "-loglevel", "error",
                     "-framerate", QString::number(scene.fps), "-i", "frame_%05d.png"};
    if (!scene.audio.isEmpty()) args << "-i" << scene.audio << "-c:a" << "aac"
             << "-af" << QString("volume=%1,adelay=%2:all=1").arg(scene.volume)
                             .arg(qint64(scene.audioStart) * 1000 / scene.fps);
#ifdef Q_OS_WIN
    const QString encoder = "h264_mf";  // Windows encoder, present in LGPL builds
#else
    const QString encoder = "libx264";
#endif
    // H.264 4:2:0 needs even sizes; -t keeps long audio from extending the video.
    args << "-vf" << "pad=ceil(iw/2)*2:ceil(ih/2)*2" << "-c:v" << encoder << "-b:v" << "8M"
         << "-pix_fmt" << "yuv420p" << "-t" << QString::number(double(scene.frames) / scene.fps, 'f', 6)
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
}
