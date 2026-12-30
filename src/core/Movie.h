#pragma once
#include "core/Scene.h"
#include <QImage>

namespace aas {
// All scenes in order. Size and frame rate come from the first scene.
struct MoviePlan {
    std::vector<int> starts;   // first movie frame of each scene
    std::vector<int> overlap;  // frames each scene actually uses for its transition
    int frames = 0;
    std::vector<AudioTrack> audio;  // moved to movie time and cut at the end of its scene
};
Result<MoviePlan> planMovie(const std::vector<Scene>& scenes);  // frame rates must match
QImage movieFrame(const std::vector<Scene>& scenes, const MoviePlan& plan, int frame);
}
