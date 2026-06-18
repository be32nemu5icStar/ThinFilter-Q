#pragma once
#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <memory>

namespace eq
{
constexpr int numInitialBands = 5;
constexpr int numBands = 12;
constexpr int maxCutFilterStages = 4;

inline constexpr auto msModeParamID = "MSMode";
inline constexpr auto msEditChannelParamID = "MSEditChannel";
inline constexpr auto deltaModeParamID = "DeltaMode";

enum class ParameterGroup
{
    stereo = 0,
    mid,
    side
};

enum class BandType
{
    bell = 0,
    lowShelf,
    highShelf,
    lowCut,
    highCut
};

struct BandSettings
{
    bool active = true;
    bool enabled = true;
    BandType type = BandType::bell;
    float frequency = 1000.0f;
    float gainDecibels = 0.0f;
    float quality = 1.0f;
    int slopeIndex = 1;
};

struct DynamicSettings
{
    bool enabled = false;
    float thresholdDecibels = -18.0f;
    float attackMilliseconds = 20.0f;
    float releaseMilliseconds = 150.0f;
    int ratioIndex = 0;
};

inline juce::String bandParameterPrefix (ParameterGroup group)
{
    switch (group)
    {
        case ParameterGroup::stereo: return "band";
        case ParameterGroup::mid:    return "midBand";
        case ParameterGroup::side:   return "sideBand";
    }

    return "band";
}

inline juce::String groupName (ParameterGroup group)
{
    switch (group)
    {
        case ParameterGroup::stereo: return "Stereo";
        case ParameterGroup::mid:    return "Mid";
        case ParameterGroup::side:   return "Side";
    }

    return "Stereo";
}

inline juce::String makeBandParamID (
    int bandIndex,
    const juce::String& suffix,
    ParameterGroup group = ParameterGroup::stereo)
{
    return bandParameterPrefix (group) + juce::String (bandIndex + 1) + suffix;
}

inline juce::StringArray bandTypeChoices()
{
    return { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut" };
}

inline juce::NormalisableRange<float> frequencyRange()
{
    return { 20.0f, 20000.0f, 0.0f, 0.25f };
}

inline juce::NormalisableRange<float> gainRange()
{
    return { -24.0f, 24.0f, 0.01f };
}

inline juce::NormalisableRange<float> qualityRange()
{
    return { 0.15f, 10.0f, 0.01f, 0.4f };
}

inline juce::NormalisableRange<float> thresholdRange()
{
    return { -60.0f, 0.0f, 0.1f };
}

inline juce::NormalisableRange<float> attackRange()
{
    return { 0.1f, 200.0f, 0.1f, 0.35f };
}

inline juce::NormalisableRange<float> releaseRange()
{
    return { 10.0f, 2000.0f, 1.0f, 0.35f };
}

inline juce::StringArray ratioChoices()
{
    return { "2:1", "4:1", "10:1" };
}

inline juce::StringArray slopeChoices()
{
    return { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "48 dB/oct" };
}

inline float ratioForIndex (int ratioIndex)
{
    constexpr std::array<float, 3> ratios { 2.0f, 4.0f, 10.0f };
    return ratios[static_cast<size_t> (juce::jlimit (0, 2, ratioIndex))];
}

inline int cutSlopeForIndex (int slopeIndex)
{
    constexpr std::array<int, 5> slopes { 6, 12, 18, 24, 48 };
    return slopes[static_cast<size_t> (juce::jlimit (0, 4, slopeIndex))];
}

inline bool bandTypeUsesSlope (BandType type)
{
    return type == BandType::lowCut || type == BandType::highCut;
}

inline juce::String typeToString (BandType type)
{
    switch (type)
    {
        case BandType::bell:      return "Bell";
        case BandType::lowShelf:  return "Low Shelf";
        case BandType::highShelf: return "High Shelf";
        case BandType::lowCut:    return "Low Cut";
        case BandType::highCut:   return "High Cut";
    }

    return "Bell";
}

inline bool bandTypeUsesGain (BandType type)
{
    return type == BandType::bell
        || type == BandType::lowShelf
        || type == BandType::highShelf;
}

inline float readParameter (
    const juce::AudioProcessorValueTreeState& apvts,
    const juce::String& parameterID,
    float fallback) noexcept
{
    if (const auto* value = apvts.getRawParameterValue (parameterID))
        return value->load();

    jassertfalse;
    return fallback;
}

inline bool isMidSideMode (const juce::AudioProcessorValueTreeState& apvts) noexcept
{
    return readParameter (apvts, msModeParamID, 0.0f) > 0.5f;
}

inline bool isDeltaMode (const juce::AudioProcessorValueTreeState& apvts) noexcept
{
    return readParameter (apvts, deltaModeParamID, 0.0f) > 0.5f;
}

inline ParameterGroup getEditedParameterGroup (
    const juce::AudioProcessorValueTreeState& apvts) noexcept
{
    if (! isMidSideMode (apvts))
        return ParameterGroup::stereo;

    return readParameter (apvts, msEditChannelParamID, 0.0f) < 0.5f
        ? ParameterGroup::mid
        : ParameterGroup::side;
}

inline BandSettings getBandSettings (
    const juce::AudioProcessorValueTreeState& apvts,
    int bandIndex,
    ParameterGroup group = ParameterGroup::stereo)
{
    BandSettings settings;
    settings.active = readParameter (apvts, makeBandParamID (bandIndex, "Active", group), 0.0f) > 0.5f;
    settings.enabled = readParameter (apvts, makeBandParamID (bandIndex, "Enabled", group), 1.0f) > 0.5f;
    settings.type = static_cast<BandType> (juce::jlimit (
        0, 4, static_cast<int> (readParameter (
            apvts, makeBandParamID (bandIndex, "Type", group), 0.0f))));
    settings.frequency = readParameter (apvts, makeBandParamID (bandIndex, "Freq", group), 1000.0f);
    settings.gainDecibels = readParameter (apvts, makeBandParamID (bandIndex, "Gain", group), 0.0f);
    settings.quality = readParameter (apvts, makeBandParamID (bandIndex, "Q", group), 0.71f);
    settings.slopeIndex = juce::jlimit (0, 4, static_cast<int> (readParameter (
        apvts, makeBandParamID (bandIndex, "Slope", group), 1.0f)));
    return settings;
}

inline DynamicSettings getDynamicSettings (
    const juce::AudioProcessorValueTreeState& apvts,
    int bandIndex,
    ParameterGroup group = ParameterGroup::stereo)
{
    DynamicSettings settings;
    settings.enabled = readParameter (
        apvts, makeBandParamID (bandIndex, "Dynamic", group), 0.0f) > 0.5f;
    settings.thresholdDecibels = readParameter (
        apvts, makeBandParamID (bandIndex, "Threshold", group), -18.0f);
    settings.attackMilliseconds = readParameter (
        apvts, makeBandParamID (bandIndex, "Attack", group), 20.0f);
    settings.releaseMilliseconds = readParameter (
        apvts, makeBandParamID (bandIndex, "Release", group), 150.0f);
    settings.ratioIndex = juce::jlimit (0, 2, static_cast<int> (readParameter (
        apvts, makeBandParamID (bandIndex, "Ratio", group), 0.0f)));
    return settings;
}

inline float defaultFrequencyForBand (int band)
{
    constexpr std::array<float, numInitialBands> frequencies {
        80.0f, 250.0f, 1000.0f, 4000.0f, 12000.0f
    };

    return juce::isPositiveAndBelow (band, numInitialBands)
        ? frequencies[static_cast<size_t> (band)]
        : 1000.0f;
}

inline void addBandParameters (
    juce::AudioProcessorValueTreeState::ParameterLayout& layout,
    int band,
    ParameterGroup group,
    const juce::StringArray& types,
    const juce::StringArray& ratios,
    const juce::StringArray& slopes)
{
    const auto prefix = groupName (group) + " Band " + juce::String (band + 1) + " ";

    const auto id = [band, group] (const juce::String& suffix)
    {
        return makeBandParamID (band, suffix, group);
    };

    layout.add (std::make_unique<juce::AudioParameterBool> (
        id ("Active"), prefix + "Active", band < numInitialBands));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        id ("Enabled"), prefix + "Enabled", true));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        id ("Type"), prefix + "Type", types,
        band == 0 ? 1 : band == numInitialBands - 1 ? 2 : 0));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        id ("Freq"), prefix + "Frequency", frequencyRange(), defaultFrequencyForBand (band),
        juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int)
        {
            return value >= 1000.0f
                ? juce::String (value / 1000.0f, 2) + " kHz"
                : juce::String (juce::roundToInt (value)) + " Hz";
        })));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        id ("Gain"), prefix + "Gain", gainRange(), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        id ("Q"), prefix + "Q", qualityRange(), 0.71f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int)
        {
            return juce::String (value, 2);
        })));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        id ("Slope"), prefix + "Slope", slopes, 1));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        id ("Dynamic"), prefix + "Dynamic", false));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        id ("Threshold"), prefix + "Threshold", thresholdRange(), -18.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        id ("Attack"), prefix + "Attack", attackRange(), 20.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ms")));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        id ("Release"), prefix + "Release", releaseRange(), 150.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ms")));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        id ("Ratio"), prefix + "Ratio", ratios, 0));
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto types = bandTypeChoices();
    auto ratios = ratioChoices();
    auto slopes = slopeChoices();

    layout.add (std::make_unique<juce::AudioParameterBool> (
        msModeParamID, "Mid Side Mode", false));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        msEditChannelParamID, "Mid Side Edit Channel",
        juce::StringArray { "Mid", "Side" }, 0));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        deltaModeParamID, "Delta Mode", false));

    for (const auto group : { ParameterGroup::stereo, ParameterGroup::mid, ParameterGroup::side })
        for (int band = 0; band < numBands; ++band)
            addBandParameters (layout, band, group, types, ratios, slopes);

    return layout;
}

using Coefficients = juce::dsp::IIR::Coefficients<float>;
using CoefficientArray = juce::dsp::IIR::ArrayCoefficients<float>;

inline std::array<float, 6> makeCoefficientArray (const BandSettings& settings, double sampleRate)
{
    const auto frequency = juce::jlimit (20.0f, static_cast<float> (sampleRate * 0.49), settings.frequency);
    const auto q = juce::jmax (0.1f, settings.quality);
    const auto gain = juce::Decibels::decibelsToGain (settings.gainDecibels);

    switch (settings.type)
    {
        case BandType::bell:
            return CoefficientArray::makePeakFilter (sampleRate, frequency, q, gain);

        case BandType::lowShelf:
            return CoefficientArray::makeLowShelf (sampleRate, frequency, q, gain);

        case BandType::highShelf:
            return CoefficientArray::makeHighShelf (sampleRate, frequency, q, gain);

        case BandType::lowCut:
            return CoefficientArray::makeHighPass (sampleRate, frequency, q);

        case BandType::highCut:
            return CoefficientArray::makeLowPass (sampleRate, frequency, q);
    }

    return CoefficientArray::makePeakFilter (sampleRate, frequency, q, gain);
}

inline Coefficients::Ptr makeCutStageCoefficients (
    const BandSettings& settings,
    double sampleRate,
    int stageIndex)
{
    const auto frequency = juce::jlimit (
        20.0f,
        static_cast<float> (sampleRate * 0.49),
        settings.frequency);
    const auto q = juce::jmax (0.1f, settings.quality);
    const auto slope = cutSlopeForIndex (settings.slopeIndex);

    if (! bandTypeUsesSlope (settings.type)
        || stageIndex < 0
        || stageIndex >= maxCutFilterStages
        || (slope == 6 && stageIndex > 0)
        || (slope == 12 && stageIndex > 0)
        || (slope == 18 && stageIndex > 1)
        || (slope == 24 && stageIndex > 1))
        return nullptr;

    if (settings.type == BandType::lowCut)
    {
        if ((slope == 6 && stageIndex == 0) || (slope == 18 && stageIndex == 0))
            return Coefficients::makeFirstOrderHighPass (sampleRate, frequency);

        return Coefficients::makeHighPass (sampleRate, frequency, q);
    }

    if ((slope == 6 && stageIndex == 0) || (slope == 18 && stageIndex == 0))
        return Coefficients::makeFirstOrderLowPass (sampleRate, frequency);

    return Coefficients::makeLowPass (sampleRate, frequency, q);
}

inline Coefficients::Ptr makeCoefficients (const BandSettings& settings, double sampleRate)
{
    if (auto coefficients = makeCutStageCoefficients (settings, sampleRate, 0))
        return coefficients;

    return Coefficients::Ptr (new Coefficients (makeCoefficientArray (settings, sampleRate)));
}

inline float magnitudeForBand (const BandSettings& settings, double sampleRate, double frequency)
{
    if (! settings.active || ! settings.enabled)
        return 1.0f;

    float magnitude = 1.0f;

    for (int stage = 0; stage < maxCutFilterStages; ++stage)
    {
        auto coefficients = stage == 0
            ? makeCoefficients (settings, sampleRate)
            : makeCutStageCoefficients (settings, sampleRate, stage);

        if (coefficients == nullptr)
            continue;

        magnitude *= static_cast<float> (
            coefficients->getMagnitudeForFrequency (frequency, sampleRate));
    }

    return magnitude;
}
}
