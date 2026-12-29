#pragma once
#include "core/Scene.h"
#include "core/Wav.h"

namespace aas {
// One mouth level per frame: 0 = closed, levels-1 = widest. Driven by loudness only.
std::vector<int> mouthLevels(const Waveform& wave, const AudioTrack& track, int fps, int frames, int levels);
// The shapes directly inside a group, bottom (closed) to top (widest).
std::vector<int> mouthShapes(const Scene& scene, int group);
struct Cue { double start, end; QChar shape; };  // seconds in the file; A-H or X
// Runs Rhubarb Lip Sync (installed separately). keepGoing returning false cancels.
Result<std::vector<Cue>> runRhubarb(const QString& program, const QString& wav, bool english,
                                    const std::function<bool()>& keepGoing = {});
// Per frame, the index into mouthShapes() of the shape to show. Shapes are matched
// by name ("A", "B rounded", ... "X"); missing ones use the nearest substitute.
Result<std::vector<int>> cueLevels(const Scene& scene, int group, const std::vector<Cue>& cues,
                                   const AudioTrack& track);
// Writes constant opacity keys so that one mouth shape shows at a time.
bool applyLipSync(Scene& scene, int group, const std::vector<int>& levels);
}
