#pragma once
#include "core/Scene.h"

namespace aas {
// Renders the scene and encodes H.264/AAC with an external FFmpeg.
// keepGoing gets the frames rendered (scene.frames while encoding); false cancels.
// An existing output file is replaced only after a successful encode.
Result<bool> exportMp4(const Scene& scene, const QString& ffmpeg, const QString& output,
                       const std::function<bool(int)>& keepGoing = {});

struct RenderJob {
    Scene scene;     // snapshot taken when queued
    QString output;
    QString status = "Not rendered";
};
// One job per scene, numbered so that names never collide.
std::vector<RenderJob> queueScenes(const std::vector<Scene>& scenes, const QString& folder);
// Runs jobs in order. A failure does not stop the rest; cancelling does.
// Returns the number that succeeded.
int renderQueue(std::vector<RenderJob>& jobs, const QString& ffmpeg,
                const std::function<bool(int job, int framesDone)>& keepGoing = {});
}
