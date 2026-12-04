#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

namespace sound
{
constexpr int channelCount = 2;
constexpr int maxZones = 12;
constexpr int maxEqPoints = 16;
constexpr int curvePoints = 27;
constexpr double minimumHz = 20.0;
constexpr double pi = std::numbers::pi_v<double>;

inline double maximumHz(double rate) { return std::min(20000.0, rate * 0.47); }

struct Zone
{
    double low{}, high{};
    float gain{};
    bool cut{};
};

struct EqPoint
{
    double hz{};
    float gain{};
    float q{8.0f};
};

struct Eq
{
    std::array<Zone, maxZones> zones{};
    std::array<float, curvePoints> curve{};
    int count{};
    std::array<EqPoint, maxEqPoints> points{};
    int pointCount{};
};

constexpr int maxSections = maxZones * 6 + curvePoints + maxEqPoints + 1;

struct Biquad
{
    double b0{1}, b1{}, b2{}, a1{}, a2{};
    bool operator==(const Biquad&) const = default;
};

struct FilterDesign
{
    std::array<Biquad, maxSections> sections{};
    int count{};
    double gain{1.0};
    bool operator==(const FilterDesign&) const = default;

    double response(double hz, double rate) const
    {
        const auto z = std::polar(1.0, -2.0 * pi * hz / rate);
        auto magnitude = gain;
        for (int i = 0; i < count; ++i)
        {
            const auto& c = sections[i];
            magnitude *= std::abs((c.b0 + c.b1 * z + c.b2 * z * z)
                                  / (1.0 + c.a1 * z + c.a2 * z * z));
        }
        return magnitude;
    }
};

inline double curveFrequency(int index)
{
    return minimumHz * std::pow(1000.0, index / (curvePoints - 1.0));
}

inline void addPeak(FilterDesign& design, double rate, double hz, double q, double db)
{
    if (std::abs(db) < 0.01 || hz > maximumHz(rate))
        return;

    const auto a = std::pow(10.0, db / 40.0);
    const auto angle = 2.0 * pi * hz / rate;
    const auto beta = -2.0 * std::cos(angle);
    const auto alpha = std::sin(angle) / (2.0 * q);
    const auto a0 = 1.0 + alpha / a;
    design.sections[design.count++] = { (1.0 + alpha * a) / a0, beta / a0,
                                       (1.0 - alpha * a) / a0, beta / a0,
                                       (1.0 - alpha / a) / a0 };
}

// Bilinear transform of a sixth-order Butterworth band-stop. The width is
// expanded so the selected edges fall in the stopband, with a continuous skirt.
inline void addBandStop(FilterDesign& design, double low, double high)
{
    const auto centre = std::sqrt(low * high);
    const auto width = (high - low) * std::pow(10.0, 60.0 / 120.0);
    const auto zero = (std::complex<double>{1.0, centre})
                    / (std::complex<double>{1.0, -centre});
    for (int index = 0; index < 3; ++index)
    {
        const auto prototype = std::polar(1.0, pi / 2.0 + (2 * index + 1) * pi / 12.0);
        const auto term = width / prototype;
        const auto root = std::sqrt(term * term - 4.0 * centre * centre);
        const auto first = (term.real() * root.real() + term.imag() * root.imag() >= 0.0)
                         ? (term + root) * 0.5 : (term - root) * 0.5;
        for (const auto analog : {first, centre * centre / first})
        {
            const auto pole = (1.0 + analog) / (1.0 - analog);
            const auto a1 = -2.0 * pole.real();
            const auto a2 = std::norm(pole);
            const auto b0 = std::norm(1.0 - pole) / std::norm(1.0 - zero);
            design.sections[design.count++] = { b0, -2.0 * zero.real() * b0, b0, a1, a2 };
        }
    }
}

inline FilterDesign designFilters(const Eq& eq, double rate, double highPass = 0.0)
{
    FilterDesign design;
    if (rate < 1000.0)
        return design;

    const auto maxHz = maximumHz(rate);
    if (highPass > 0.0)
    {
        const auto angle = 2.0 * pi * std::clamp(highPass, minimumHz, maxHz) / rate;
        const auto alpha = std::sin(angle) / std::sqrt(2.0);
        const auto a0 = 1.0 + alpha;
        const auto cosAngle = std::cos(angle);
        const auto edge = (1.0 + cosAngle) / (2.0 * a0);
        design.sections[design.count++] = {edge, -2.0 * edge, edge, -2.0 * cosAngle / a0, (1.0 - alpha) / a0};
    }
    for (int index = 0; index < eq.count; ++index)
    {
        const auto& zone = eq.zones[index];
        const auto low = std::clamp(zone.low, minimumHz, maxHz);
        const auto high = std::clamp(zone.high, minimumHz, maxHz);
        if (high - low < 1.0)
            continue;

        if (low <= minimumHz * 1.01 && high >= maxHz * 0.99)
        {
            design.gain *= zone.cut ? 0.0 : std::pow(10.0, zone.gain / 20.0);
            continue;
        }

        const auto warpedLow = std::tan(pi * low / rate);
        const auto warpedHigh = std::tan(pi * high / rate);
        if (zone.cut)
        {
            addBandStop(design, warpedLow, warpedHigh);
            continue;
        }

        const auto centre = std::sqrt(warpedLow * warpedHigh);
        addPeak(design, rate, std::atan(centre) * rate / pi,
                std::clamp(centre / (warpedHigh - warpedLow), 0.05, 32.0), zone.gain);
    }

    for (int index = 0; index < curvePoints; ++index)
        addPeak(design, rate, curveFrequency(index), 4.0, eq.curve[index]);

    for (int index = 0; index < eq.pointCount; ++index)
    {
        const auto point = eq.points[index];
        addPeak(design, rate, point.hz, point.q, point.gain);
    }

    return design;
}

class FilterBank
{
public:
    void reset(const FilterDesign& next = {})
    {
        coefficients = next;
        state = {};
    }

    float process(int channel, float input)
    {
        double value = input;
        for (int index = 0; index < coefficients.count; ++index)
        {
            const auto& c = coefficients.sections[index];
            auto& s = state[channel][index];
            const auto output = c.b0 * value + s.first;
            s.first = c.b1 * value - c.a1 * output + s.second;
            s.second = c.b2 * value - c.a2 * output;
            value = output;
        }
        return static_cast<float>(value * coefficients.gain);
    }

private:
    struct State { double first{}, second{}; };
    FilterDesign coefficients;
    std::array<std::array<State, maxSections>, channelCount> state{};
};
}
