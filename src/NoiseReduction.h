#pragma once

#include "Clips.h"
#include <optional>

namespace sound
{
struct NoiseReduction
{
    float strength{0.65f};
    std::optional<std::pair<int, int>> noiseFrames;
};

ClipPtr reduceNoise(const Clip& source, const NoiseReduction&);
}
