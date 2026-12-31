#include <doctest/doctest.h>

#include "FilterProcessor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace
{
using solstice::synth::FilterConfig;
using solstice::synth::FilterProcessor;
using solstice::synth::FilterType;

constexpr auto sampleRate = 48000.0;
constexpr auto pi = 3.14159265358979323846;

FilterConfig enabled (FilterType type)
{
    FilterConfig config;
    config.enabled = true;
    config.type = type;
    return config;
}

double response (const FilterConfig& config, double inputHz, double outputHz, double inputLevel = 0.25)
{
    constexpr std::size_t window = 4800;
    std::array<float, 2 * window> left {}, right {};
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = static_cast<float> (inputLevel * std::sin (2.0 * pi * inputHz * static_cast<double> (i) / sampleRate));
    FilterProcessor filter (config, sampleRate);
    filter.processBlock (left.data(), right.data(), left.size());
    double sine = 0.0, cosine = 0.0;
    for (std::size_t i = window; i < left.size(); ++i)
    {
        const double phase = 2.0 * pi * outputHz * static_cast<double> (i) / sampleRate;
        sine += left[i] * std::sin (phase);
        cosine += left[i] * std::cos (phase);
    }
    return 2.0 * std::hypot (sine, cosine) / (window * inputLevel);
}

double response (const FilterConfig& config, double hz)
{
    return response (config, hz, hz);
}
} // namespace

TEST_CASE("filter cutoff coefficients ignore tiny movement and keep large changes exact")
{
    auto config = enabled (FilterType::LP12);
    config.cutoffHz = 1000.0;
    const auto render = [&] (float offset)
    {
        FilterProcessor filter (config, sampleRate);
        std::array<float, 256> left {}, right {};
        left[0] = 1.0F;
        filter.modulateCutoff (offset);
        filter.processBlock (left.data(), right.data(), left.size());
        return left;
    };
    const auto base = render (0.0F);
    CHECK(base == render (0.0001F));
    CHECK(base != render (0.002F));
    CHECK(base == render (0.0F));
}

TEST_CASE("filter feedback positions equal the values applied by displayed consumers")
{
    auto config = enabled (FilterType::LP12);
    config.resonance = 0.2;
    config.drive = 0.3;
    FilterProcessor filter (config, sampleRate);
    REQUIRE(filter.resonancePosition().has_value());
    REQUIRE(filter.drivePosition().has_value());
    CHECK(*filter.resonancePosition() == doctest::Approx (0.2));
    CHECK(*filter.drivePosition() == doctest::Approx (0.3));

    filter.modulateResonance (0.9F);
    filter.modulateDrive (0.9F);
    CHECK(*filter.resonancePosition() == 1.0F);
    CHECK(*filter.drivePosition() == 1.0F);
    filter.modulateResonance (-0.5F);
    filter.modulateDrive (-0.5F);
    CHECK(*filter.resonancePosition() == 0.0F);
    CHECK(*filter.drivePosition() == 0.0F);

    const FilterProcessor comb (enabled (FilterType::Comb), sampleRate);
    CHECK_FALSE(comb.resonancePosition().has_value());
    CHECK_FALSE(comb.drivePosition().has_value());
    const FilterProcessor waveshaper (enabled (FilterType::Saturation), sampleRate);
    CHECK_FALSE(waveshaper.resonancePosition().has_value());
    CHECK(waveshaper.drivePosition().has_value());
}

TEST_CASE("linear filter types have the expected pass bands and slopes")
{
    enum class Band { Low, Middle, High, Notch };
    struct Case { FilterType type; Band band; bool steep; double center; };
    constexpr Case cases[] {
        {FilterType::LP12, Band::Low, false, 0.935}, {FilterType::LP24, Band::Low, true, 0.465},
        {FilterType::BP, Band::Middle, false, 1.056}, {FilterType::Notch, Band::Notch, false, 0.0},
        {FilterType::HP12, Band::High, false, 0.616}, {FilterType::HP24, Band::High, true, 0.280},
        {FilterType::SvLP12, Band::Low, false, 0.543}, {FilterType::SvLP24, Band::Low, true, 0.527},
        {FilterType::SvBP12, Band::Middle, false, 1.113}, {FilterType::SvBP24, Band::Middle, true, 0.759},
        {FilterType::SvHP12, Band::High, false, 0.609}, {FilterType::SvHP24, Band::High, true, 0.527}
    };
    for (const auto& item : cases)
    {
        CAPTURE(static_cast<int> (item.type));
        const auto config = enabled (item.type);
        const double low = response (config, 250.0);
        const double middle = response (config, 1000.0);
        const double high = response (config, 4000.0);
        CHECK(std::abs (middle - item.center) < 0.015);
        if (item.band == Band::Low || item.band == Band::High)
        {
            const double pass = item.band == Band::Low ? low : high;
            const double stop = item.band == Band::Low ? high : low;
            CHECK(pass > 0.80);
            CHECK(stop < (item.steep ? 0.005 : 0.10));
        }
        else if (item.band == Band::Middle)
        {
            CHECK(low < (item.steep ? 0.15 : 0.53));
            CHECK(high < (item.steep ? 0.15 : 0.53));
        }
        else
        {
            CHECK(low > 0.55);
            CHECK(middle < 0.01);
            CHECK(high > 0.55);
        }
    }
}

TEST_CASE("resonant filter responses follow cutoff across octaves")
{
    struct Case { FilterType type; double gain; };
    constexpr Case cases[] {
        {FilterType::BP, 1.54}, {FilterType::SvBP12, 1.50}, {FilterType::SvBP24, 1.04},
        {FilterType::HP12, 0.878}, {FilterType::HP24, 0.414},
        {FilterType::SvLP12, 0.72}, {FilterType::SvHP12, 0.78}, {FilterType::SvHP24, 0.72}
    };
    for (const auto& item : cases)
    {
        CAPTURE(static_cast<int> (item.type));
        auto config = enabled (item.type);
        config.resonance = 0.35;
        for (const double cutoff : {500.0, 1000.0})
        {
            config.cutoffHz = cutoff;
            CHECK(std::abs (response (config, cutoff) - item.gain) < 0.04);
        }
    }

    auto config = enabled (FilterType::SvLP12);
    config.resonance = 0.35;
    CHECK(response (config, 18000.0) == doctest::Approx (0.005).epsilon (0.1));
    config.type = FilterType::SvBP12;
    CHECK(response (config, 18000.0) == doctest::Approx (0.15).epsilon (0.1));
}

TEST_CASE("SV LP12 preserves the treble rise at high cutoff without changing SV LP24")
{
    auto config = enabled (FilterType::SvLP12);
    config.resonance = 0.0;
    config.cutoffHz = 12000.0;
    CHECK(response (config, 18000.0) == doctest::Approx (0.99).epsilon (0.02));

    config.cutoffHz = 15000.0;
    CHECK(response (config, 1000.0) == doctest::Approx (1.0).epsilon (0.01));
    CHECK(response (config, 18000.0) == doctest::Approx (1.87).epsilon (0.02));
    config.type = FilterType::SvLP24;
    CHECK(response (config, 18000.0) < 0.2);
}

TEST_CASE("keytracking follows the played note plus the preset key shift")
{
    const auto level = [] (FilterConfig config, int note)
    {
        std::array<float, 9600> left {}, right {};
        for (std::size_t i = 0; i < left.size(); ++i)
            left[i] = static_cast<float> (0.25 * std::sin (2.0 * pi * 1000.0 * static_cast<double> (i) / sampleRate));
        FilterProcessor filter (config, sampleRate);
        filter.startNote (note);
        filter.processBlock (left.data(), right.data(), left.size());
        double sum = 0.0;
        for (std::size_t i = 4800; i < left.size(); ++i)
            sum += left[i] * left[i];
        return sum;
    };
    auto config = enabled (FilterType::LP24);
    config.cutoffHz = 500.0;
    config.keytracking = 1.0;
    const double reference = level (config, 60);
    config.keytrackingShift = 12;
    CHECK(level (config, 48) == doctest::Approx (reference));
    CHECK(level (config, 60) > 4.0 * reference);
}

TEST_CASE("Creep Bell filters preserve the measured sine level through both stages")
{
    constexpr double hz = 523.25113;
    auto low = enabled (FilterType::LP12);
    low.cutoffHz = 20.0 * std::pow (750.0, 0.4364262521266937);
    auto high = enabled (FilterType::SvHP12);
    high.cutoffHz = 20.0;
    high.keytracking = 1.0;
    FilterProcessor first (low, sampleRate), second (high, sampleRate);
    first.startNote (60);
    second.startNote (60);
    std::array<float, 23000> left {}, right {};
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = static_cast<float> (0.1 * std::sin (2.0 * pi * hz * i / sampleRate));
    const auto energy = [&]
    {
        double sum = 0.0;
        for (std::size_t i = 4800; i < left.size(); ++i)
            sum += left[i] * left[i];
        return sum;
    };
    const double dry = energy();
    first.processBlock (left.data(), right.data(), left.size());
    CHECK(std::abs (10.0 * std::log10 (energy() / dry) + 5.742) < 0.05);
    second.processBlock (left.data(), right.data(), left.size());
    CHECK(std::abs (10.0 * std::log10 (energy() / dry) + 5.730) < 0.05);
    CHECK(std::all_of (right.begin(), right.end(), [] (float v) { return v == 0.0F; }));

    low.cutoffHz = hz * 2.0;
    CHECK(response (low, hz) == doctest::Approx (1.241).epsilon (0.015));
    low.resonance = 0.3;
    CHECK(response (low, hz) == doctest::Approx (1.316).epsilon (0.015));
}

TEST_CASE("cutoff and resonance move the pass band and drive adds harmonics")
{
    auto config = enabled (FilterType::LP12);
    config.resonance = 0.0;
    const double below = response (config, 2000.0);
    const double flatCutoff = response (config, 1000.0);
    config.resonance = 1.0;
    CHECK(response (config, 1000.0) > 2.0 * flatCutoff);
    config.cutoffHz = 4000.0;
    CHECK(response (config, 2000.0) > 1.1 * below);
    CHECK(response (config, 300.0, 900.0) < 0.00001);
    config.drive = 0.75;
    CHECK(response (config, 300.0, 900.0) > 0.1);
}

TEST_CASE("Drive leaves band-pass, notch and state-variable filters unchanged")
{
    // Equator2 renders of noise through these filters give the same level at Drive 0 and 1.
    for (const auto type : {FilterType::BP, FilterType::Notch, FilterType::SvLP12, FilterType::SvBP12,
                            FilterType::SvHP12, FilterType::SvLP24, FilterType::SvBP24, FilterType::SvHP24})
    {
        CAPTURE(static_cast<int> (type));
        auto config = enabled (type);
        const auto clean = response (config, 700.0);
        config.drive = 1.0;
        CHECK(response (config, 700.0) == doctest::Approx (clean));
        CHECK(response (config, 300.0, 900.0) < 0.00001);
    }
}

TEST_CASE("HP24 and LP24 keep the measured gain at low Drive")
{
    auto config = enabled (FilterType::HP24);
    const auto gain = [&] (double hz) { return response (config, hz, hz, 0.01); };
    const auto high = gain (4000.0);
    config.drive = 0.2012;
    CHECK(gain (4000.0) / high == doctest::Approx (1.148).epsilon (0.01));

    config = enabled (FilterType::LP24);
    const auto low = gain (250.0);
    config.drive = 0.232;
    CHECK(gain (250.0) / low == doctest::Approx (1.244).epsilon (0.01));
}

TEST_CASE("LP12, LP24, HP12 and HP24 share the measured Drive stage")
{
    // Equator2 sine sweeps give the same Drive gain and the same soft-clip limit for all four types.
    for (const auto& [type, hz] : std::initializer_list<std::pair<FilterType, double>> {
             {FilterType::LP12, 250.0}, {FilterType::LP24, 250.0},
             {FilterType::HP12, 4000.0}, {FilterType::HP24, 4000.0}})
    {
        CAPTURE(static_cast<int> (type));
        auto config = enabled (type);
        const auto clean = response (config, hz, hz, 0.001);
        config.drive = 1.0;
        CHECK(response (config, hz, hz, 0.001) / clean == doctest::Approx (13.28).epsilon (0.01));
        // A full-level input clips to a near-square wave of peak 2/3 * 0.659.
        CHECK(response (config, hz, hz, 1.0) / clean
              == doctest::Approx (4.0 / pi * 2.0 / 3.0 * 0.659).epsilon (0.05));
    }
}

TEST_CASE("Equator 1 ladder filters soften loud inputs without a Drive control")
{
    for (const auto type : {FilterType::LP12, FilterType::LP24, FilterType::HP12, FilterType::HP24})
    {
        const auto hz = type == FilterType::LP12 || type == FilterType::LP24 ? 250.0 : 4000.0;
        auto config = enabled (type);
        const auto clean = response (config, hz, hz, 0.001);
        config.legacyLadder = true;
        CHECK(response (config, hz, hz, 0.001) == doctest::Approx (clean).epsilon (0.001));
        // The fundamental at the cubic knee is three quarters of the linear response.
        CHECK(response (config, hz, hz, 0.9) / clean == doctest::Approx (0.75).epsilon (0.001));
    }
}

TEST_CASE("SV HP12 pass band rises with cutoff and damping as in Equator2")
{
    // Equator2 passes SV HP12 far above cutoff at 1.0 for Cutoff 0. At 530 Hz it gives
    // 1.065 at Resonance 0.1, 1.039 at 0.5 and 1.005 at 1.
    auto config = enabled (FilterType::SvHP12);
    config.cutoffHz = 10.0;
    CHECK(response (config, 12000.0) == doctest::Approx (1.0).epsilon (0.01));
    config.cutoffHz = 530.0;
    for (const auto& [resonance, gain] : std::initializer_list<std::pair<double, double>> {
             {0.1, 1.065}, {0.5, 1.039}, {1.0, 1.005}})
    {
        config.resonance = resonance;
        CHECK(response (config, 12000.0) == doctest::Approx (gain).epsilon (0.01));
    }
}

TEST_CASE("moving the Comb delay keeps a steady stereo return across sample boundaries")
{
    auto config = enabled (FilterType::Comb);
    config.additiveComb = true;
    config.combDelaySeconds = 0.00515;
    config.combMix = 1.0;
    FilterProcessor filter (config, sampleRate);
    std::array<float, 1024> left, right;
    left.fill (0.25F);
    right.fill (-0.125F);
    filter.processBlock (left.data(), right.data(), 512);
    for (std::size_t i = 512; i < left.size(); ++i)
    {
        filter.modulateCombDelay (static_cast<float> (i - 512) * 0.00001F);
        filter.processBlock (&left[i], &right[i], 1);
    }
    CHECK(std::all_of (left.begin() + 512, left.end(), [] (float x) { return x == 0.5F; }));
    CHECK(std::all_of (right.begin() + 512, right.end(), [] (float x) { return x == -0.25F; }));
}

TEST_CASE("an integer Comb delay clears the fractional return on both channels")
{
    auto config = enabled (FilterType::Comb);
    config.additiveComb = true;
    config.combDelaySeconds = 0.00515;
    config.combMix = 1.0;
    config.combFeedback = 0.0;
    FilterProcessor filter (config, sampleRate);
    std::array<float, 1100> left {}, right {};
    left[0] = 1.0F;
    right[0] = -0.5F;
    filter.processBlock (left.data(), right.data(), 249);
    REQUIRE(left[248] != 0.0F);
    REQUIRE(right[248] != 0.0F);

    filter.modulateCombDelay (1.0F);
    filter.processBlock (left.data() + 249, right.data() + 249, 800);
    filter.modulateCombDelay (0.0F);
    filter.processBlock (left.data() + 1049, right.data() + 1049, left.size() - 1049);
    CHECK(left[961] == left[0]);
    CHECK(right[961] == right[0]);
    const auto silent = [] (float x) { return x == 0.0F; };
    for (const auto* samples : {&left, &right})
    {
        CHECK(std::all_of (samples->begin() + 249, samples->begin() + 961, silent));
        CHECK(std::all_of (samples->begin() + 962, samples->end(), silent));
    }
}

TEST_CASE("comb mixes a fractional stereo delay and signed feedback")
{
    auto config = enabled (FilterType::Comb);
    config.combFeedback = -0.5;
    FilterProcessor filter (config, sampleRate);
    std::array<float, 721> left {}, right {};
    left[0] = 1.0F;
    filter.processBlock (left.data(), right.data(), 300);
    filter.processBlock (left.data() + 300, right.data() + 300, left.size() - 300);
    CHECK(left[0] == doctest::Approx (std::sqrt (0.5)));
    CHECK(left[239] == 0.0F);
    CHECK(left[240] == left[0]);
    CHECK(left[480] == -0.5F * left[0]);
    CHECK(left[720] == 0.25F * left[0]);
    CHECK(std::none_of (right.begin(), right.end(), [] (float value) { return value != 0.0F; }));

    for (const auto mix : {-1.0, 0.0, 1.0})
    {
        CAPTURE(mix);
        config.combMix = mix;
        config.combFeedback = 0.0;
        FilterProcessor fractional (config, 2100.0);
        left = {};
        left[0] = 1.0F;
        fractional.processBlock (left.data(), right.data(), 12);
        CHECK(left[0] == doctest::Approx ((1.0 - mix) * std::sqrt (0.5)));
        CHECK(left[9] == 0.0F);
        CHECK(left[10] == doctest::Approx (0.5 * (1.0 + mix) * std::sqrt (0.5)));
        CHECK(left[11] == left[10]);

        fractional.reset();
        left.fill (0.0F);
        fractional.processBlock (left.data(), right.data(), 12);
        CHECK(std::none_of (left.begin(), left.end(), [] (float value) { return value != 0.0F; }));
    }
}

TEST_CASE("a filter fades in each note without a startup silence or step")
{
    for (auto type : {FilterType::LP12, FilterType::LP24, FilterType::Notch, FilterType::SvLP12, FilterType::SvLP24})
    {
        CAPTURE(static_cast<int> (type));
        FilterProcessor filter (enabled (type), sampleRate);
        // The fade begins at the first frame, then reaches the steady response.
        std::array<float, 1024> left {}, right {};
        for (int note = 0; note < 2; ++note)
        {
            for (std::size_t i = 0; i < left.size(); ++i)
                left[i] = static_cast<float> (0.5 * std::sin (2.0 * pi * 93.75 * static_cast<double> (i) / sampleRate));
            filter.startNote (60);
            filter.processBlock (left.data(), right.data(), left.size());
            CHECK(std::any_of (left.begin(), left.begin() + 128,
                               [] (float value) { return value != 0.0F; }));
            CHECK(left[127] != 0.0F);
            float largestStep = 0.0F;
            for (std::size_t i = 1; i < left.size(); ++i)
                largestStep = std::max (largestStep, std::abs (left[i] - left[i - 1]));
            CHECK(largestStep < 0.02F);
        }
    }
}

TEST_CASE("saturation compresses and wavefolder folds with independent bias and level")
{
    auto saturation = enabled (FilterType::Saturation);
    auto wavefolder = enabled (FilterType::Wavefolder);
    for (auto* config : {&saturation, &wavefolder})
    {
        CAPTURE(static_cast<int> (config->type));
        config->drive = 0.5;
        FilterProcessor filter (*config, sampleRate);
        std::array<float, 128> left {}, right {};
        left.fill (0.08F);
        filter.processBlock (left.data(), right.data(), left.size());
        const auto low = left.back();
        left.fill (0.22F);
        filter.processBlock (left.data(), right.data(), left.size());
        CHECK(low > 0.0F);
        if (config->type == FilterType::Saturation)
        {
            CHECK(left.back() >= 0.0F);
        }
        else
            CHECK(left.back() < 0.6F * low);
        CHECK(response (*config, 1000.0, 2000.0, 0.5) < 0.00001);
        config->waveshaperBias = 0.8;
        const auto biased = response (*config, 1000.0, 2000.0, 0.5);
        CHECK(biased > 0.05);
        config->waveshaperLevel = 0.25;
        CHECK(response (*config, 1000.0, 2000.0, 0.5) == doctest::Approx (0.25 * biased));
    }
}

TEST_CASE("Wavefolder Drive follows the measured gain before the first fold")
{
    auto config = enabled (FilterType::Wavefolder);
    const auto gain = [&] { return response (config, 1000.0, 1000.0, 0.01); };
    const auto initial = gain();
    CHECK(initial == doctest::Approx (1.0).epsilon (0.01));
    config.drive = 0.175;
    CHECK(gain() / initial == doctest::Approx (2.234).epsilon (0.01));
    config.drive = 0.25;
    CHECK(gain() / initial == doctest::Approx (3.148).epsilon (0.01));
}

TEST_CASE("Wavefolder keeps the square fundamental but shifts a driven sine to its third harmonic")
{
    auto config = enabled (FilterType::Wavefolder);
    const auto squareFundamental = [&]
    {
        FilterProcessor filter (config, sampleRate);
        std::array<float, 4800> left {}, right {};
        double fundamental = 0.0;
        for (std::size_t i = 0; i < left.size(); ++i)
            left[i] = (i * 550 % 48000 < 24000) ? 0.12F : -0.12F;
        filter.processBlock (left.data(), right.data(), left.size());
        for (std::size_t i = 0; i < left.size(); ++i)
            fundamental += left[i] * std::sin (2.0 * pi * 550.0 * static_cast<double> (i) / sampleRate);
        return 2.0 * fundamental / left.size();
    };
    config.drive = 0.08;
    CHECK(squareFundamental() == doctest::Approx (0.22).epsilon (0.03));
    config.drive = 0.762283288;
    CHECK(squareFundamental() == doctest::Approx (-0.98).epsilon (0.03));
    const auto third = response (config, 550.0, 1650.0, 0.12);
    CHECK(third > response (config, 550.0, 550.0, 0.12));
    CHECK(third > response (config, 550.0, 2750.0, 0.12));
}

TEST_CASE("a normalized waveshaper level moves from its stored gain and restores it at zero")
{
    auto config = enabled (FilterType::Wavefolder);
    config.waveshaperLevel = 0.33387048;
    config.normalizedWaveshaperLevel = 0.5;
    const auto render = [&] (const float offset)
    {
        FilterProcessor filter (config, sampleRate);
        std::array<float, 128> left {}, right {};
        left.fill (0.1F);
        filter.modulateWaveshaperLevel (offset);
        filter.processBlock (left.data(), right.data(), left.size());
        return left.back();
    };
    const auto base = render (0.0F);
    CHECK(base > 0.0F);
    CHECK(render (0.5F) > 2.0F * base);
    CHECK(render (-0.5F) == 0.0F);
}

TEST_CASE("tone removes lows and highs and POST removes harmonics made by the shaper")
{
    auto config = enabled (FilterType::Wavefolder);
    config.toneHighpassHz = 500.0;
    config.toneLowpassHz = 1800.0;
    CHECK(response (config, 100.0) > 0.5);
    CHECK(response (config, 16000.0, 16000.0, 0.05) < 0.5);
    config.toneEnabled = true;
    CHECK(response (config, 100.0) < 0.1);
    CHECK(response (config, 1000.0) > 0.9);
    CHECK(response (config, 8000.0) < 0.07);

    config.type = FilterType::Saturation;
    config.drive = 0.75;
    const auto pre = response (config, 1000.0, 3000.0, 0.7);
    REQUIRE(pre > 0.2);
    config.tonePost = true;
    CHECK(response (config, 1000.0, 3000.0, 0.7) < 0.5 * pre);
}

TEST_CASE("a disabled or unrecognized filter bypasses tone and the main stage")
{
    auto config = enabled (FilterType::Saturation);
    config.enabled = false;
    config.toneEnabled = true;
    config.drive = 1.0;
    CHECK(response (config, 4000.0) == doctest::Approx (1.0));
    config.enabled = true;
    config.type = static_cast<FilterType> (99);
    CHECK(response (config, 4000.0) == doctest::Approx (1.0));
}

TEST_CASE("filters treat invalid samples as silence and remain stable at extreme settings")
{
    constexpr auto nan = std::numeric_limits<float>::quiet_NaN();
    constexpr auto infinity = std::numeric_limits<float>::infinity();
    for (int index = 0; index <= static_cast<int> (FilterType::Wavefolder); ++index)
    {
        CAPTURE(index);
        auto config = enabled (static_cast<FilterType> (index));
        config.cutoffHz = 1.0e100;
        config.resonance = 1.0;
        config.drive = nan;
        config.combDelaySeconds = infinity;
        config.combFeedback = -1.0;
        config.waveshaperBias = nan;
        config.waveshaperLevel = infinity;
        config.toneEnabled = true;
        config.tonePost = true;
        config.toneHighpassHz = nan;
        config.toneLowpassHz = infinity;

        FilterProcessor normal (config, sampleRate), invalid (config, nan);
        std::array<float, 512> baseline {}, corrupted {}, right {};
        baseline[10] = 1.0F;
        corrupted = baseline;
        corrupted[0] = nan;
        corrupted[1] = infinity;
        corrupted[2] = -infinity;
        corrupted[11] = std::numeric_limits<float>::denorm_min();
        normal.processBlock (baseline.data(), right.data(), baseline.size());
        invalid.processBlock (corrupted.data(), right.data(), corrupted.size());
        double maximum = 0.0;
        for (std::size_t sample = 0; sample < baseline.size(); ++sample)
        {
            REQUIRE(std::isfinite (baseline[sample]));
            REQUIRE(std::isfinite (corrupted[sample]));
            maximum = std::max (
                maximum, std::abs (static_cast<double> (corrupted[sample]) - baseline[sample]));
        }
        CHECK(maximum < 0.02);

        FilterProcessor nearNyquist (config, 16000.0);
        for (int block = 0; block < 64; ++block)
        {
            corrupted.fill (block < 32 ? 1.0F : 0.0F);
            nearNyquist.processBlock (corrupted.data(), right.data(), corrupted.size());
            REQUIRE(std::all_of (corrupted.begin(), corrupted.end(), [] (float value)
            {
                return std::isfinite (value) && std::abs (value) < 4.0F;
            }));
        }
        nearNyquist.reset();
        corrupted = {};
        nearNyquist.processBlock (corrupted.data(), right.data(), corrupted.size());
        CHECK(std::all_of (corrupted.begin(), corrupted.end(), [] (float value)
        {
            return std::isfinite (value) && std::abs (value) < 4.0F;
        }));
    }
}
