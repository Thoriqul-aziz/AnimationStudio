#pragma once
#include "core/Scene.h"

namespace aas {
// Renders the scene and encodes H.264/AAC with an external FFmpeg.
// keepGoing gets the frames rendered (scene.frames while encoding); false cancels.
// An existing output file is replaced only after a successful encode.
Result<bool> exportMp4(const Scene& scene, const QString& ffmpeg, const QString& output,
                       const std::function<bool(int)>& keepGoing = {});
}
