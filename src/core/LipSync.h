#pragma once
#include "core/Scene.h"
#include "core/Wav.h"

namespace aas {
// One mouth level per frame: 0 = closed, levels-1 = widest. Driven by loudness only.
std::vector<int> mouthLevels(const Waveform& wave, const AudioTrack& track, int fps, int frames, int levels);
// The shapes directly inside a group, bottom (closed) to top (widest).
std::vector<int> mouthShapes(const Scene& scene, int group);
// Writes constant opacity keys so that one mouth shape shows at a time.
bool applyLipSync(Scene& scene, int group, const std::vector<int>& levels);
}
