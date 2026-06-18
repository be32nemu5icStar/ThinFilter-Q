#include "PluginProcessor.h"
#include "PluginEditor.h"

ContourEQAudioProcessor::ContourEQAudioProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", eq::createParameterLayout())
{
    addParameterListeners();
}

ContourEQAudioProcessor::~ContourEQAudioProcessor()
{
    removeParameterListeners();
}

const juce::String ContourEQAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool ContourEQAudioProcessor::acceptsMidi() const
{
    return false;
}

bool ContourEQAudioProcessor::producesMidi() const
{
    return false;
}

bool ContourEQAudioProcessor::isMidiEffect() const
{
    return false;
}

double ContourEQAudioProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int ContourEQAudioProcessor::getNumPrograms()
{
    return 1;
}

int ContourEQAudioProcessor::getCurrentProgram()
{
    return 0;
}

void ContourEQAudioProcessor::setCurrentProgram (int)
{
}

const juce::String ContourEQAudioProcessor::getProgramName (int)
{
    return {};
}

void ContourEQAudioProcessor::changeProgramName (int, const juce::String&)
{
}

void ContourEQAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = 1;

    for (auto* chain : { &stereoLeftChain, &stereoRightChain, &midChain, &sideChain })
    {
        chain->prepare (spec);
        chain->reset();
    }

    for (auto* stages : { &stereoLeftCutStages, &stereoRightCutStages, &midCutStages, &sideCutStages })
    {
        for (auto& stage : *stages)
        {
            for (auto& filter : stage)
            {
                filter.prepare (spec);
                filter.reset();
            }
        }
    }

    for (auto& group : cutStageBypassed)
        for (auto& stage : group)
            stage.fill (true);

    stereoBuffer.setSize (2, samplesPerBlock, false, true, false);
    midSideBuffer.setSize (2, samplesPerBlock, false, true, false);
    dryBuffer.setSize (juce::jmax (1, getTotalNumOutputChannels()), samplesPerBlock, false, true, false);

    for (auto& group : dynamicBands)
    {
        for (auto& band : group)
        {
            band.leftDetector.prepare (spec);
            band.rightDetector.prepare (spec);
            band.leftDetector.reset();
            band.rightDetector.reset();
            band.envelopeSquared = 0.0f;
            band.gainReductionDb = 0.0f;
            band.meterDb.store (0.0f);
        }
    }

    midSideMix.reset (sampleRate, 0.02);
    midSideMix.setCurrentAndTargetValue (eq::isMidSideMode (apvts) ? 1.0f : 0.0f);

    filtersNeedUpdate.store (true);
    dynamicSettingsNeedUpdate.store (true);
    updateFilters();
    filtersNeedUpdate.store (false);
    dynamicSettingsNeedUpdate.store (false);
}

void ContourEQAudioProcessor::releaseResources()
{
}

bool ContourEQAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mainIn = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    return mainIn == mainOut
        && (mainIn == juce::AudioChannelSet::mono() || mainIn == juce::AudioChannelSet::stereo());
}

void ContourEQAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    if (filtersNeedUpdate.exchange (false))
        updateFilters();
    else if (dynamicSettingsNeedUpdate.exchange (false))
        updateDynamicSettings();

    for (auto channel = getTotalNumInputChannels(); channel < getTotalNumOutputChannels(); ++channel)
        buffer.clear (channel, 0, buffer.getNumSamples());

    if (stereoBuffer.getNumSamples() < buffer.getNumSamples())
    {
        stereoBuffer.setSize (2, buffer.getNumSamples(), false, false, true);
        midSideBuffer.setSize (2, buffer.getNumSamples(), false, false, true);
    }

    if (dryBuffer.getNumChannels() < buffer.getNumChannels()
        || dryBuffer.getNumSamples() < buffer.getNumSamples())
        dryBuffer.setSize (buffer.getNumChannels(), buffer.getNumSamples(), false, false, true);

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        dryBuffer.copyFrom (channel, 0, buffer, channel, 0, buffer.getNumSamples());

    constexpr float inverseRootTwo = 0.70710678118f;
    const auto hasRightChannel = buffer.getNumChannels() > 1;
    const auto midSideTarget = eq::isMidSideMode (apvts);
    midSideMix.setTargetValue (midSideTarget ? 1.0f : 0.0f);
    const auto isTransitioning = midSideMix.isSmoothing();
    const auto processStereo = ! midSideTarget || isTransitioning;
    const auto processMidSide = midSideTarget || isTransitioning;

    if (processStereo)
    {
        stereoBuffer.copyFrom (0, 0, buffer, 0, 0, buffer.getNumSamples());

        if (hasRightChannel)
            stereoBuffer.copyFrom (1, 0, buffer, 1, 0, buffer.getNumSamples());
        else
            stereoBuffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
    }

    if (processMidSide)
    {
        const auto* left = buffer.getReadPointer (0);
        const auto* right = hasRightChannel ? buffer.getReadPointer (1) : left;
        auto* mid = midSideBuffer.getWritePointer (0);
        auto* side = midSideBuffer.getWritePointer (1);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            mid[sample] = hasRightChannel
                ? (left[sample] + right[sample]) * inverseRootTwo
                : left[sample];
            side[sample] = hasRightChannel
                ? (left[sample] - right[sample]) * inverseRootTwo
                : 0.0f;
        }
    }

    constexpr int dynamicChunkSize = 32;
    std::array<float, eq::numBands> stereoGainReduction {};
    std::array<float, eq::numBands> midGainReduction {};
    std::array<float, eq::numBands> sideGainReduction {};

    for (int startSample = 0; startSample < buffer.getNumSamples(); startSample += dynamicChunkSize)
    {
        const auto numSamples = juce::jmin (dynamicChunkSize, buffer.getNumSamples() - startSample);

        if (processStereo)
        {
            if (groupHasDynamicBands[static_cast<size_t> (eq::ParameterGroup::stereo)])
            {
                updateDynamicGainReduction (stereoBuffer, eq::ParameterGroup::stereo,
                                            0, hasRightChannel ? 1 : -1,
                                            startSample, numSamples, stereoGainReduction);
                updateGroupChains (stereoLeftChain,
                                   hasRightChannel ? &stereoRightChain : nullptr,
                                   eq::ParameterGroup::stereo, stereoGainReduction, true);
            }

            processChainChannel (stereoLeftChain, stereoBuffer, 0, startSample, numSamples);
            processExtraCutStages (stereoLeftCutStages, eq::ParameterGroup::stereo,
                                   stereoBuffer, 0, startSample, numSamples);

            if (hasRightChannel)
            {
                processChainChannel (stereoRightChain, stereoBuffer, 1, startSample, numSamples);
                processExtraCutStages (stereoRightCutStages, eq::ParameterGroup::stereo,
                                       stereoBuffer, 1, startSample, numSamples);
            }
        }

        if (processMidSide)
        {
            if (groupHasDynamicBands[static_cast<size_t> (eq::ParameterGroup::mid)])
            {
                updateDynamicGainReduction (midSideBuffer, eq::ParameterGroup::mid,
                                            0, -1, startSample, numSamples, midGainReduction);
                updateGroupChains (midChain, nullptr, eq::ParameterGroup::mid,
                                   midGainReduction, true);
            }

            if (groupHasDynamicBands[static_cast<size_t> (eq::ParameterGroup::side)])
            {
                updateDynamicGainReduction (midSideBuffer, eq::ParameterGroup::side,
                                            1, -1, startSample, numSamples, sideGainReduction);
                updateGroupChains (sideChain, nullptr, eq::ParameterGroup::side,
                                   sideGainReduction, true);
            }

            processChainChannel (midChain, midSideBuffer, 0, startSample, numSamples);
            processExtraCutStages (midCutStages, eq::ParameterGroup::mid,
                                   midSideBuffer, 0, startSample, numSamples);
            processChainChannel (sideChain, midSideBuffer, 1, startSample, numSamples);
            processExtraCutStages (sideCutStages, eq::ParameterGroup::side,
                                   midSideBuffer, 1, startSample, numSamples);
        }

        for (int sample = startSample; sample < startSample + numSamples; ++sample)
        {
            if (isTransitioning)
            {
                const auto mix = midSideMix.getNextValue();
                const auto mid = midSideBuffer.getSample (0, sample);
                const auto side = midSideBuffer.getSample (1, sample);
                const auto msLeft = hasRightChannel ? (mid + side) * inverseRootTwo : mid;
                const auto msRight = (mid - side) * inverseRootTwo;
                buffer.setSample (0, sample, juce::jmap (
                    mix, stereoBuffer.getSample (0, sample), msLeft));

                if (hasRightChannel)
                    buffer.setSample (1, sample, juce::jmap (
                        mix, stereoBuffer.getSample (1, sample), msRight));
            }
            else if (processStereo)
            {
                buffer.setSample (0, sample, stereoBuffer.getSample (0, sample));

                if (hasRightChannel)
                    buffer.setSample (1, sample, stereoBuffer.getSample (1, sample));
            }
            else
            {
                const auto mid = midSideBuffer.getSample (0, sample);
                const auto side = midSideBuffer.getSample (1, sample);
                buffer.setSample (0, sample, hasRightChannel
                    ? (mid + side) * inverseRootTwo
                    : mid);

                if (hasRightChannel)
                    buffer.setSample (1, sample, (mid - side) * inverseRootTwo);
            }
        }
    }

    if (eq::isDeltaMode (apvts))
    {
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            auto* wet = buffer.getWritePointer (channel);
            const auto* dry = dryBuffer.getReadPointer (channel);

            for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
                wet[sample] = dry[sample] - wet[sample];
        }
    }

    if (analyzerClientCount.load (std::memory_order_relaxed) > 0)
        pushAnalyzerSamples (buffer);
}

bool ContourEQAudioProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* ContourEQAudioProcessor::createEditor()
{
    return new ContourEQAudioProcessorEditor (*this);
}

void ContourEQAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ContourEQAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            filtersNeedUpdate.store (true);
            dynamicSettingsNeedUpdate.store (true);
        }
    }
}

void ContourEQAudioProcessor::parameterChanged (
    const juce::String& parameterID,
    float)
{
    const auto changesDynamicTopology = parameterID.endsWith ("Dynamic");
    const auto isDynamicControl = changesDynamicTopology
                               || parameterID.endsWith ("Threshold")
                               || parameterID.endsWith ("Attack")
                               || parameterID.endsWith ("Release")
                               || parameterID.endsWith ("Ratio");

    if (changesDynamicTopology)
    {
        filtersNeedUpdate.store (true);
        dynamicSettingsNeedUpdate.store (true);
    }
    else if (isDynamicControl)
        dynamicSettingsNeedUpdate.store (true);
    else if (parameterID != eq::msModeParamID && parameterID != eq::deltaModeParamID)
        filtersNeedUpdate.store (true);

    parameterRevision.fetch_add (1, std::memory_order_relaxed);
}

void ContourEQAudioProcessor::updateFilters()
{
    if (currentSampleRate <= 0.0)
        return;

    for (const auto group : { eq::ParameterGroup::stereo,
                              eq::ParameterGroup::mid,
                              eq::ParameterGroup::side })
    {
        for (int band = 0; band < eq::numBands; ++band)
            cachedBandSettings[static_cast<size_t> (group)][static_cast<size_t> (band)]
                = eq::getBandSettings (apvts, band, group);

        updateDetectorFilters (group);
    }

    updateDynamicSettings();
    dynamicSettingsNeedUpdate.store (false);

    std::array<float, eq::numBands> noGainReduction {};
    updateGroupChains (stereoLeftChain, &stereoRightChain,
                       eq::ParameterGroup::stereo, noGainReduction, false);
    updateGroupChains (midChain, nullptr, eq::ParameterGroup::mid,
                       noGainReduction, false);
    updateGroupChains (sideChain, nullptr, eq::ParameterGroup::side,
                       noGainReduction, false);
}

void ContourEQAudioProcessor::updateDynamicSettings()
{
    for (const auto group : { eq::ParameterGroup::stereo,
                              eq::ParameterGroup::mid,
                              eq::ParameterGroup::side })
    {
        groupHasDynamicBands[static_cast<size_t> (group)] = false;

        for (int band = 0; band < eq::numBands; ++band)
        {
            const auto dynamicSettings = eq::getDynamicSettings (apvts, band, group);
            auto& state = dynamicBands[static_cast<size_t> (group)][static_cast<size_t> (band)];
            state.enabled = dynamicSettings.enabled
                         && cachedBandSettings[static_cast<size_t> (group)][static_cast<size_t> (band)].active
                         && cachedBandSettings[static_cast<size_t> (group)][static_cast<size_t> (band)].enabled
                         && eq::bandTypeUsesGain (
                             cachedBandSettings[static_cast<size_t> (group)][static_cast<size_t> (band)].type);
            groupHasDynamicBands[static_cast<size_t> (group)] |= state.enabled;
            state.thresholdDecibels = dynamicSettings.thresholdDecibels;
            state.attackCoefficient = std::exp (
                -1.0f / (juce::jmax (0.0001f, dynamicSettings.attackMilliseconds * 0.001f)
                         * static_cast<float> (currentSampleRate)));
            state.releaseCoefficient = std::exp (
                -1.0f / (juce::jmax (0.001f, dynamicSettings.releaseMilliseconds * 0.001f)
                         * static_cast<float> (currentSampleRate)));
            const auto ratio = eq::ratioForIndex (dynamicSettings.ratioIndex);
            state.reductionSlope = 1.0f - 1.0f / ratio;

            if (! state.enabled)
            {
                state.envelopeSquared = 0.0f;
                state.gainReductionDb = 0.0f;
                state.meterDb.store (0.0f, std::memory_order_relaxed);
            }
        }
    }
}

void ContourEQAudioProcessor::updateGroupChains (
    MonoChain& firstChain,
    MonoChain* secondChain,
    eq::ParameterGroup group,
    const std::array<float, eq::numBands>& gainReductionDb,
    bool dynamicBandsOnly)
{
    auto applyBand = [&] <size_t Index> ()
    {
        const auto& state = dynamicBands[static_cast<size_t> (group)][Index];

        if (dynamicBandsOnly && ! state.enabled)
            return;

        auto settings = cachedBandSettings[static_cast<size_t> (group)][Index];

        if (eq::bandTypeUsesGain (settings.type))
            settings.gainDecibels -= gainReductionDb[Index];

        const auto coefficients = eq::makeCoefficients (settings, currentSampleRate);
        *firstChain.template get<Index>().state = *coefficients;

        if (secondChain != nullptr)
            *secondChain->template get<Index>().state = *coefficients;

        if (! dynamicBandsOnly)
        {
            const auto setExtraCutStage = [&] (size_t extraStageIndex,
                                               eq::Coefficients::Ptr extraCoefficients)
            {
                const auto bypassed = extraCoefficients == nullptr
                                   || ! settings.active
                                   || ! settings.enabled;
                cutStageBypassed[static_cast<size_t> (group)][extraStageIndex][Index] = bypassed;

                if (bypassed)
                    return;

                const auto assign = [&] (Filter& filter)
                {
                    *filter.coefficients = *extraCoefficients;
                };

                switch (group)
                {
                    case eq::ParameterGroup::stereo:
                        assign (stereoLeftCutStages[extraStageIndex][Index]);
                        assign (stereoRightCutStages[extraStageIndex][Index]);
                        break;

                    case eq::ParameterGroup::mid:
                        assign (midCutStages[extraStageIndex][Index]);
                        break;

                    case eq::ParameterGroup::side:
                        assign (sideCutStages[extraStageIndex][Index]);
                        break;
                }
            };

            for (size_t extraStage = 0; extraStage < eq::maxCutFilterStages - 1; ++extraStage)
                setExtraCutStage (
                    extraStage,
                    eq::makeCutStageCoefficients (
                        settings,
                        currentSampleRate,
                        static_cast<int> (extraStage + 1)));

            const auto isIdentityGainFilter = eq::bandTypeUsesGain (settings.type)
                                           && std::abs (settings.gainDecibels) < 0.0001f
                                           && ! state.enabled;
            const auto bypassed = ! settings.active || ! settings.enabled
                               || isIdentityGainFilter;
            firstChain.template setBypassed<Index> (bypassed);

            if (secondChain != nullptr)
                secondChain->template setBypassed<Index> (bypassed);
        }
    };

    applyBand.operator()<0>();
    applyBand.operator()<1>();
    applyBand.operator()<2>();
    applyBand.operator()<3>();
    applyBand.operator()<4>();
    applyBand.operator()<5>();
    applyBand.operator()<6>();
    applyBand.operator()<7>();
    applyBand.operator()<8>();
    applyBand.operator()<9>();
    applyBand.operator()<10>();
    applyBand.operator()<11>();
}

void ContourEQAudioProcessor::updateDetectorFilters (eq::ParameterGroup group)
{
    for (int band = 0; band < eq::numBands; ++band)
    {
        const auto& settings =
            cachedBandSettings[static_cast<size_t> (group)][static_cast<size_t> (band)];
        const auto frequency = juce::jlimit (20.0f, static_cast<float> (currentSampleRate * 0.49),
                                             settings.frequency);
        const auto q = juce::jmax (0.1f, settings.quality);
        std::array<float, 6> coefficients {};

        switch (settings.type)
        {
            case eq::BandType::lowShelf:
                coefficients = eq::CoefficientArray::makeLowPass (currentSampleRate, frequency, q);
                break;

            case eq::BandType::highShelf:
                coefficients = eq::CoefficientArray::makeHighPass (currentSampleRate, frequency, q);
                break;

            case eq::BandType::bell:
            case eq::BandType::lowCut:
            case eq::BandType::highCut:
                coefficients = eq::CoefficientArray::makeBandPass (currentSampleRate, frequency, q);
                break;
        }

        auto& state = dynamicBands[static_cast<size_t> (group)][static_cast<size_t> (band)];
        *state.leftDetector.coefficients = coefficients;
        *state.rightDetector.coefficients = coefficients;
    }
}

void ContourEQAudioProcessor::updateDynamicGainReduction (
    const juce::AudioBuffer<float>& detectorSource,
    eq::ParameterGroup group,
    int firstChannel,
    int secondChannel,
    int startSample,
    int numSamples,
    std::array<float, eq::numBands>& gainReductionDb)
{
    const auto useSecondChannel = juce::isPositiveAndBelow (
        secondChannel, detectorSource.getNumChannels());

    for (int band = 0; band < eq::numBands; ++band)
    {
        auto& state = dynamicBands[static_cast<size_t> (group)][static_cast<size_t> (band)];
        if (! state.enabled)
        {
            gainReductionDb[static_cast<size_t> (band)] = 0.0f;
            continue;
        }

        for (int sample = startSample; sample < startSample + numSamples; ++sample)
        {
            const auto left = state.leftDetector.processSample (
                detectorSource.getSample (firstChannel, sample));
            const auto right = useSecondChannel
                ? state.rightDetector.processSample (
                    detectorSource.getSample (secondChannel, sample))
                : left;
            const auto inputSquared = juce::jmax (left * left, right * right);
            const auto coefficient = inputSquared > state.envelopeSquared
                ? state.attackCoefficient
                : state.releaseCoefficient;

            state.envelopeSquared = coefficient * state.envelopeSquared
                                  + (1.0f - coefficient) * inputSquared;
        }

        const auto levelDb = 10.0f * std::log10 (
            juce::jmax (state.envelopeSquared, 1.0e-12f));
        const auto overThreshold = juce::jmax (
            0.0f, levelDb - state.thresholdDecibels);
        state.gainReductionDb = overThreshold * state.reductionSlope;
        gainReductionDb[static_cast<size_t> (band)] = state.gainReductionDb;
        state.meterDb.store (state.gainReductionDb, std::memory_order_relaxed);
    }
}

void ContourEQAudioProcessor::processChainChannel (
    MonoChain& chain,
    juce::AudioBuffer<float>& buffer,
    int channel,
    int startSample,
    int numSamples)
{
    juce::dsp::AudioBlock<float> block (buffer);
    auto channelBlock = block.getSingleChannelBlock (static_cast<size_t> (channel)).getSubBlock (
        static_cast<size_t> (startSample), static_cast<size_t> (numSamples));
    juce::dsp::ProcessContextReplacing<float> context (channelBlock);
    chain.process (context);
}

void ContourEQAudioProcessor::processExtraCutStages (
    CutStageFilters& stages,
    eq::ParameterGroup group,
    juce::AudioBuffer<float>& buffer,
    int channel,
    int startSample,
    int numSamples)
{
    juce::dsp::AudioBlock<float> block (buffer);
    auto channelBlock = block.getSingleChannelBlock (static_cast<size_t> (channel)).getSubBlock (
        static_cast<size_t> (startSample), static_cast<size_t> (numSamples));
    juce::dsp::ProcessContextReplacing<float> context (channelBlock);
    const auto& bypassed = cutStageBypassed[static_cast<size_t> (group)];

    for (size_t stage = 0; stage < stages.size(); ++stage)
        for (size_t band = 0; band < stages[stage].size(); ++band)
            if (! bypassed[stage][band])
                stages[stage][band].process (context);
}

float ContourEQAudioProcessor::getBandGainReductionDb (
    int bandIndex,
    eq::ParameterGroup group) const noexcept
{
    if (! juce::isPositiveAndBelow (bandIndex, eq::numBands))
        return 0.0f;

    return dynamicBands[static_cast<size_t> (group)][static_cast<size_t> (bandIndex)]
        .meterDb.load (std::memory_order_relaxed);
}

void ContourEQAudioProcessor::addParameterListeners()
{
    apvts.addParameterListener (eq::msModeParamID, this);
    apvts.addParameterListener (eq::deltaModeParamID, this);

    for (const auto group : { eq::ParameterGroup::stereo,
                              eq::ParameterGroup::mid,
                              eq::ParameterGroup::side })
    {
        for (int band = 0; band < eq::numBands; ++band)
        {
            for (const auto* suffix : { "Active", "Enabled", "Type", "Freq", "Gain", "Q", "Slope",
                                        "Dynamic", "Threshold", "Attack", "Release", "Ratio" })
                apvts.addParameterListener (eq::makeBandParamID (band, suffix, group), this);
        }
    }
}

void ContourEQAudioProcessor::removeParameterListeners()
{
    apvts.removeParameterListener (eq::msModeParamID, this);
    apvts.removeParameterListener (eq::deltaModeParamID, this);

    for (const auto group : { eq::ParameterGroup::stereo,
                              eq::ParameterGroup::mid,
                              eq::ParameterGroup::side })
    {
        for (int band = 0; band < eq::numBands; ++band)
        {
            for (const auto* suffix : { "Active", "Enabled", "Type", "Freq", "Gain", "Q", "Slope",
                                        "Dynamic", "Threshold", "Attack", "Release", "Ratio" })
                apvts.removeParameterListener (eq::makeBandParamID (band, suffix, group), this);
        }
    }
}

void ContourEQAudioProcessor::setAnalyzerEnabled (bool shouldBeEnabled) noexcept
{
    if (shouldBeEnabled)
    {
        analyzerClientCount.fetch_add (1, std::memory_order_relaxed);
    }
    else
    {
        const auto previous = analyzerClientCount.fetch_sub (1, std::memory_order_relaxed);
        jassert (previous > 0);

        if (previous <= 1)
            analyzerClientCount.store (0, std::memory_order_relaxed);
    }
}

void ContourEQAudioProcessor::pushAnalyzerSamples (const juce::AudioBuffer<float>& buffer)
{
    int start1 = 0;
    int size1 = 0;
    int start2 = 0;
    int size2 = 0;
    analyzerFifo.prepareToWrite (buffer.getNumSamples(), start1, size1, start2, size2);

    const auto editedGroup = eq::getEditedParameterGroup (apvts);
    const auto hasStereoInput = buffer.getNumChannels() > 1;
    constexpr float inverseRootTwo = 0.70710678118f;

    const auto copyBlock = [&] (int destinationStart, int sourceStart, int count)
    {
        switch (editedGroup)
        {
            case eq::ParameterGroup::stereo:
                for (int sample = 0; sample < count; ++sample)
                {
                    const auto left = buffer.getSample (0, sourceStart + sample);
                    const auto right = hasStereoInput
                        ? buffer.getSample (1, sourceStart + sample)
                        : left;
                    analyzerSamples[static_cast<size_t> (destinationStart + sample)]
                        = (left + right) * 0.5f;
                }
                break;

            case eq::ParameterGroup::mid:
                for (int sample = 0; sample < count; ++sample)
                {
                    const auto left = buffer.getSample (0, sourceStart + sample);
                    const auto right = hasStereoInput
                        ? buffer.getSample (1, sourceStart + sample)
                        : left;
                    analyzerSamples[static_cast<size_t> (destinationStart + sample)]
                        = hasStereoInput ? (left + right) * inverseRootTwo : left;
                }
                break;

            case eq::ParameterGroup::side:
            {
                if (! hasStereoInput)
                {
                    std::fill_n (analyzerSamples.begin() + destinationStart,
                                 static_cast<size_t> (count),
                                 0.0f);
                    break;
                }

                for (int sample = 0; sample < count; ++sample)
                {
                    const auto left = buffer.getSample (0, sourceStart + sample);
                    const auto right = buffer.getSample (1, sourceStart + sample);
                    analyzerSamples[static_cast<size_t> (destinationStart + sample)]
                        = (left - right) * inverseRootTwo;
                }
                break;
            }
        }
    };

    copyBlock (start1, 0, size1);
    copyBlock (start2, size1, size2);
    analyzerFifo.finishedWrite (size1 + size2);
}

int ContourEQAudioProcessor::pullAnalyzerSamples (float* destination, int maxSamples)
{
    int start1 = 0;
    int size1 = 0;
    int start2 = 0;
    int size2 = 0;
    analyzerFifo.prepareToRead (maxSamples, start1, size1, start2, size2);

    std::copy_n (analyzerSamples.data() + start1, size1, destination);
    std::copy_n (analyzerSamples.data() + start2, size2, destination + size1);

    const auto samplesRead = size1 + size2;
    analyzerFifo.finishedRead (samplesRead);
    return samplesRead;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ContourEQAudioProcessor();
}
