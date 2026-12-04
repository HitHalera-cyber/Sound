#include "Dsp.h"
#include "Automation.h"
#include "Ring.h"
#include <iostream>

using namespace sound;

int main()
{
    int failures{};
    const auto expect = [&](bool ok, const char* message)
    {
        if (!ok) { std::cerr << message << '\n'; ++failures; }
    };

    for (const auto rate : {44100.0, 48000.0, 96000.0, 192000.0})
    {
        Eq eq;
        auto design = designFilters(eq, rate);
        FilterBank bank;
        bank.reset(design);
        expect(bank.process(0, 0.25f) == 0.25f, "Flat EQ must match the input");

        eq.count = 1;
        eq.zones[0] = {500.0, 2000.0, 12.0f};
        design = designFilters(eq, rate);
        expect(design.response(1000.0, rate) > 3.94, "Gain zone must approach +12 dB at centre");

        eq.zones[0].cut = true;
        design = designFilters(eq, rate);
        for (const auto frequency : {500.0, 750.0, 1000.0, 1500.0, 2000.0})
            expect(design.response(frequency, rate) < 0.00101, "Cut zone must reject the selected range");
        expect(design.response(24.0, rate) > 0.99, "Frequencies far from the cut must pass");
        bank.reset(design);
        for (int i = 0; i < 8192; ++i)
            expect(std::isfinite(bank.process(0, i == 0 ? 1.0f : 0.0f)), "IIR impulse must stay finite");

        eq.count = 2;
        eq.zones[0] = {65.0, 100.0, 0.0f, true};
        eq.zones[1] = {2600.0, 2800.0, 0.0f, true};
        eq.pointCount = 1;
        eq.points[0] = {1000.0, 6.0f, 20.0f};
        design = designFilters(eq, rate, 30.0);
        expect(design.response(90.0, rate) < 0.00101, "First selected band must cut");
        expect(design.response(2700.0, rate) < 0.00101, "Second selected band must cut in the same graph");
        expect(design.response(1000.0, rate) > 1.94 && design.response(1000.0, rate) < 2.04,
               "An exact EQ point must boost its centre");
        expect(design.response(500.0, rate) < 1.01, "A narrow point leaves a distant frequency at unity");
        expect(design.response(5.0, rate) < 0.031, "High-pass must remove subsonic content");

        eq.count = 1;
        eq.zones[0] = {minimumHz, maximumHz(rate), 0.0f, true};
        bank.reset(designFilters(eq, rate));
        expect(bank.process(0, 1.0f) == 0.0f, "A full-range cut must mute");
    }

    Eq full;
    full.count = maxZones;
    full.pointCount = maxEqPoints;
    full.curve.fill(0.5f);
    for (int i = 0; i < maxZones; ++i)
        full.zones[i] = {35.0 + i * 95.0, 40.0 + i * 95.0, 0.0f, true};
    for (int i = 0; i < maxEqPoints; ++i)
        full.points[i] = {2000.0 + 100.0 * i, 1.0f, 4.0f};
    const auto fullDesign = designFilters(full, 48000.0, 50.0);
    expect(fullDesign.count == maxSections, "All zones, points, curve bands and high-pass fit in the DSP bank");

    AutomationLane lane;
    expect(lane.at(0.5f) < 0.0f, "An empty automation lane uses the static parameter");
    lane.count = 2;
    lane.points[0] = {0.25f, 0.10f};
    lane.points[1] = {0.75f, 0.90f};
    expect(std::abs(lane.at(0.5f) - 0.5f) < 0.00001f, "Automation interpolates between points");
    expect(lane.at(0.0f) == 0.10f && lane.at(1.0f) == 0.90f, "Automation holds its boundary values");

    Ring<int, 4> ring;
    expect(ring.write(6, [](int& value, auto i) { value = static_cast<int>(i); }) == 4,
           "Ring must bound writes");
    expect(ring.read(3, [&](int value, auto i) { expect(value == static_cast<int>(i), "Ring order"); }) == 3,
           "Ring must return the requested items");
    ring.write(3, [](int& value, auto i) { value = 4 + static_cast<int>(i); });
    expect(ring.read(4, [&](int value, auto i) { expect(value == 3 + static_cast<int>(i), "Ring wrap order"); }) == 4,
           "Ring must wrap");

    return failures == 0 ? 0 : 1;
}
