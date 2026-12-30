#pragma once
#include "core/Scene.h"

namespace aas {
// Renders the scene and encodes it with an external FFmpeg. The output suffix picks the format:
// mp4 (H.264), webm (VP9), mov (ProRes) or gif (no sound). All but mp4 can be transparent.
// keepGoing gets the frames rendered (scene.frames while encoding); false cancels.
// An existing output file is replaced only after a successful encode.
Result<bool> encodeVideo(const Scene& scene, const QString& ffmpeg, const QString& output,
                       const std::function<bool(int)>& keepGoing = {}, bool transparent = false);

// All scenes joined, with their transitions. Same formats, never transparent.
Result<bool> encodeMovie(const std::vector<Scene>& scenes, const QString& ffmpeg, const QString& output,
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
