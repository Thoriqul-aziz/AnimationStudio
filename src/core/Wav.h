#pragma once
#include "core/Result.h"
#include <vector>

namespace aas {
struct Waveform {
    static constexpr int kPeaksPerSecond = 200;
    std::vector<float> peaks;  // loudest sample per 5 ms, 0..1, all channels
    double seconds = 0;
};
// PCM 8/16/24/32-bit and 32-bit float WAV.
Result<Waveform> readWav(const QString& path);
}
