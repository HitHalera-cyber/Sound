#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace sound
{
enum class AutomationTarget { dry, main, parallel, output, drive, reverb, count };
constexpr int automationTargetCount = static_cast<int>(AutomationTarget::count);
constexpr int maxAutomationPoints = 32;

struct AutomationPoint { float time{}, value{}; };

struct AutomationLane
{
    std::array<AutomationPoint, maxAutomationPoints> points{};
    int count{};

    float at(float time) const
    {
        if (count == 0) return -1.0f;
        const auto end = points.begin() + count;
        const auto right = std::upper_bound(points.begin(), end, time,
            [](float position, AutomationPoint p) { return position < p.time; });
        if (right == points.begin()) return right->value;
        if (right == end) return (end - 1)->value;
        const auto left = right - 1;
        return std::lerp(left->value, right->value, (time - left->time) / (right->time - left->time));
    }
};

using Automation = std::array<AutomationLane, automationTargetCount>;
using AutomationValues = std::array<float, automationTargetCount>;

inline float outputGain(float value)
{
    return std::exp2((-60.0f + 72.0f * value) / 6.0205999f);
}
}
