#include "Dsp.h"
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

        eq.zones[0] = {minimumHz, maximumHz(rate), 0.0f, true};
        bank.reset(designFilters(eq, rate));
        expect(bank.process(0, 1.0f) == 0.0f, "A full-range cut must mute");
    }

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
