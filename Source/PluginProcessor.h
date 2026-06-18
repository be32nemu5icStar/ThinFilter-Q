#pragma once

#include <JuceHeader.h>
#include "EQParameters.h"

class ContourEQAudioProcessor final : public juce::AudioProcessor,
                                      private juce::AudioProcessorValueTreeState::Listener
{
public:
    ContourEQAudioProcessor();
    ~ContourEQAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts; }
    double getCurrentSampleRate() const noexcept { return currentSampleRate; }
    uint32_t getParameterRevision() const noexcept { return parameterRevision.load(); }
    void setAnalyzerEnabled (bool shouldBeEnabled) noexcept;
    int pullAnalyzerSamples (float* destination, int maxSamples);
    float getBandGainReductionDb (
        int bandIndex,
        eq::ParameterGroup group = eq::ParameterGroup::stereo) const noexcept;

private:
    static constexpr int analyzerFifoSize = 32768;

    using Filter = juce::dsp::IIR::Filter<float>;
    using CutStageFilters = std::array<std::array<Filter, eq::numBands>, eq::maxCutFilterStages - 1>;
    using CutStageBypass = std::array<std::array<bool, eq::numBands>, eq::maxCutFilterStages - 1>;
    using MonoChain = juce::dsp::ProcessorChain<
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>,
        juce::dsp::ProcessorDuplicator<Filter, eq::Coefficients>>;

    struct DynamicBandState
    {
        Filter leftDetector;
        Filter rightDetector;
        float envelopeSquared = 0.0f;
        float gainReductionDb = 0.0f;
        float thresholdDecibels = -18.0f;
        float attackCoefficient = 0.0f;
        float releaseCoefficient = 0.0f;
        float reductionSlope = 0.5f;
        bool enabled = false;
        std::atomic<float> meterDb { 0.0f };
    };

    void parameterChanged (const juce::String&, float) override;
    void updateFilters();
    void updateDynamicSettings();
    void updateGroupChains (
        MonoChain& firstChain,
        MonoChain* secondChain,
        eq::ParameterGroup group,
        const std::array<float, eq::numBands>& gainReductionDb,
        bool dynamicBandsOnly);
    void updateDetectorFilters (eq::ParameterGroup group);
    void updateDynamicGainReduction (const juce::AudioBuffer<float>& detectorSource,
                                     eq::ParameterGroup group,
                                     int firstChannel,
                                     int secondChannel,
                                     int startSample,
                                     int numSamples,
                                     std::array<float, eq::numBands>& gainReductionDb);
    void processChainChannel (MonoChain& chain,
                              juce::AudioBuffer<float>& buffer,
                              int channel,
                              int startSample,
                              int numSamples);
    void processExtraCutStages (CutStageFilters& stages,
                                eq::ParameterGroup group,
                                juce::AudioBuffer<float>& buffer,
                                int channel,
                                int startSample,
                                int numSamples);
    void addParameterListeners();
    void removeParameterListeners();
    void pushAnalyzerSamples (const juce::AudioBuffer<float>& buffer);

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<bool> filtersNeedUpdate { true };
    std::atomic<bool> dynamicSettingsNeedUpdate { true };
    std::atomic<uint32_t> parameterRevision { 1 };
    double currentSampleRate = 44100.0;
    std::array<std::array<eq::BandSettings, eq::numBands>, 3> cachedBandSettings;
    std::array<bool, 3> groupHasDynamicBands {};

    MonoChain stereoLeftChain;
    MonoChain stereoRightChain;
    MonoChain midChain;
    MonoChain sideChain;
    CutStageFilters stereoLeftCutStages;
    CutStageFilters stereoRightCutStages;
    CutStageFilters midCutStages;
    CutStageFilters sideCutStages;
    std::array<CutStageBypass, 3> cutStageBypassed {};
    std::array<std::array<DynamicBandState, eq::numBands>, 3> dynamicBands;
    juce::AudioBuffer<float> stereoBuffer;
    juce::AudioBuffer<float> midSideBuffer;
    juce::AudioBuffer<float> dryBuffer;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> midSideMix;

    juce::AbstractFifo analyzerFifo { analyzerFifoSize };
    std::array<float, analyzerFifoSize> analyzerSamples {};
    std::atomic<int> analyzerClientCount { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ContourEQAudioProcessor)
};
