#include "core/Video.h"
#include "core/Wav.h"
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>

namespace aas {
Result<bool> exportMp4(const Scene& scene, const QString& ffmpeg, const QString& output,
                       const std::function<bool(int)>& keepGoing) {
    using Out = Result<bool>;
    for (const auto& t : scene.audio)
        if (!QFile::exists(t.path)) return Out::fail("Audio file is missing: " + t.path);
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
    QString graph, labels;
    int used = 0;
    for (const auto& t : scene.audio) {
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
        args << "-filter_complex" << graph << "-map" << "0:v" << "-map" << "[mix]" << "-c:a" << "aac";
    }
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
