#include "core/LipSync.h"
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
