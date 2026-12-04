#pragma once

#include "Clips.h"

namespace sound
{
struct BrushStamp
{
    double centre{}, radius{};
    double lowHz{}, highHz{};
    float decibels{36.0f};
};

struct GrainOptions
{
    float milliseconds{70.0f};
    float stretch{2.0f};
    float scatter{25.0f};
    float reverse{35.0f};
};

ClipPtr applySpectralBrush(const Clip&, std::vector<BrushStamp>);
ClipPtr renderGrains(const Clip&, int first, int end, GrainOptions);
ClipPtr renderSpectralFreeze(const Clip&, int position, float seconds);
}
