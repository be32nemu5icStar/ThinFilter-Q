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

    stereoBuffer.setSize (2, samplesPerBlock, false, true, false);
    midSideBuffer.setSize (2, samplesPerBlock, false, true, false);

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
    updateFilters();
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

    for (auto channel = getTotalNumInputChannels(); channel < getTotalNumOutputChannels(); ++channel)
        buffer.clear (channel, 0, buffer.getNumSamples());

    if (stereoBuffer.getNumSamples() < buffer.getNumSamples())
    {
        stereoBuffer.setSize (2, buffer.getNumSamples(), false, false, true);
        midSideBuffer.setSize (2, buffer.getNumSamples(), false, false, true);
    }

    constexpr float inverseRootTwo = 0.70710678118f;
    const auto hasRightChannel = buffer.getNumChannels() > 1;

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        const auto left = buffer.getSample (0, sample);
        const auto right = hasRightChannel ? buffer.getSample (1, sample) : left;
        stereoBuffer.setSample (0, sample, left);
        stereoBuffer.setSample (1, sample, right);

        if (hasRightChannel)
        {
            midSideBuffer.setSample (0, sample, (left + right) * inverseRootTwo);
            midSideBuffer.setSample (1, sample, (left - right) * inverseRootTwo);
        }
        else
        {
            midSideBuffer.setSample (0, sample, left);
            midSideBuffer.setSample (1, sample, 0.0f);
        }
    }

    constexpr int dynamicChunkSize = 32;
    std::array<float, eq::numBands> stereoGainReduction {};
    std::array<float, eq::numBands> midGainReduction {};
    std::array<float, eq::numBands> sideGainReduction {};

    midSideMix.setTargetValue (eq::isMidSideMode (apvts) ? 1.0f : 0.0f);

    for (int startSample = 0; startSample < buffer.getNumSamples(); startSample += dynamicChunkSize)
    {
        const auto numSamples = juce::jmin (dynamicChunkSize, buffer.getNumSamples() - startSample);
        updateDynamicGainReduction (stereoBuffer, eq::ParameterGroup::stereo,
                                    0, 1, startSample, numSamples, stereoGainReduction);
        updateDynamicGainReduction (midSideBuffer, eq::ParameterGroup::mid,
                                    0, -1, startSample, numSamples, midGainReduction);
        updateDynamicGainReduction (midSideBuffer, eq::ParameterGroup::side,
                                    1, -1, startSample, numSamples, sideGainReduction);

        updateChain (stereoLeftChain, eq::ParameterGroup::stereo, stereoGainReduction);
        updateChain (stereoRightChain, eq::ParameterGroup::stereo, stereoGainReduction);
        updateChain (midChain, eq::ParameterGroup::mid, midGainReduction);
        updateChain (sideChain, eq::ParameterGroup::side, sideGainReduction);

        processChainChannel (stereoLeftChain, stereoBuffer, 0, startSample, numSamples);
        processChainChannel (stereoRightChain, stereoBuffer, 1, startSample, numSamples);
        processChainChannel (midChain, midSideBuffer, 0, startSample, numSamples);
        processChainChannel (sideChain, midSideBuffer, 1, startSample, numSamples);

        for (int sample = startSample; sample < startSample + numSamples; ++sample)
        {
            const auto mix = midSideMix.getNextValue();
            const auto stereoLeft = stereoBuffer.getSample (0, sample);
            const auto stereoRight = stereoBuffer.getSample (1, sample);
            const auto mid = midSideBuffer.getSample (0, sample);
            const auto side = midSideBuffer.getSample (1, sample);
            const auto msLeft = hasRightChannel ? (mid + side) * inverseRootTwo : mid;
            const auto msRight = (mid - side) * inverseRootTwo;

            buffer.setSample (0, sample, juce::jmap (mix, stereoLeft, msLeft));

            if (hasRightChannel)
                buffer.setSample (1, sample, juce::jmap (mix, stereoRight, msRight));
        }
    }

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
        }
    }
}

void ContourEQAudioProcessor::parameterChanged (const juce::String&, float)
{
    filtersNeedUpdate.store (true);
}

void ContourEQAudioProcessor::updateFilters()
{
    if (currentSampleRate <= 0.0)
        return;

    std::array<float, eq::numBands> noGainReduction {};
    updateChain (stereoLeftChain, eq::ParameterGroup::stereo, noGainReduction);
    updateChain (stereoRightChain, eq::ParameterGroup::stereo, noGainReduction);
    updateChain (midChain, eq::ParameterGroup::mid, noGainReduction);
    updateChain (sideChain, eq::ParameterGroup::side, noGainReduction);

    for (const auto group : { eq::ParameterGroup::stereo,
                              eq::ParameterGroup::mid,
                              eq::ParameterGroup::side })
        updateDetectorFilters (group);
}

void ContourEQAudioProcessor::updateChain (
    MonoChain& chain,
    eq::ParameterGroup group,
    const std::array<float, eq::numBands>& gainReductionDb)
{
    auto applyBand = [&] <size_t Index> ()
    {
        auto settings = eq::getBandSettings (apvts, static_cast<int> (Index), group);

        if (eq::bandTypeUsesGain (settings.type))
            settings.gainDecibels -= gainReductionDb[Index];

        *chain.template get<Index>().state = eq::makeCoefficientArray (settings, currentSampleRate);
        chain.template setBypassed<Index> (! settings.active || ! settings.enabled);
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
        const auto settings = eq::getBandSettings (apvts, band, group);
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
        const auto bandSettings = eq::getBandSettings (apvts, band, group);
        const auto settings = eq::getDynamicSettings (apvts, band, group);
        const auto canProcess = settings.enabled && bandSettings.active && bandSettings.enabled
                             && eq::bandTypeUsesGain (bandSettings.type);

        if (! canProcess)
        {
            state.envelopeSquared = 0.0f;
            state.gainReductionDb = 0.0f;
            state.meterDb.store (0.0f);
            gainReductionDb[static_cast<size_t> (band)] = 0.0f;
            continue;
        }

        const auto attackSeconds = juce::jmax (0.0001f, settings.attackMilliseconds * 0.001f);
        const auto releaseSeconds = juce::jmax (0.001f, settings.releaseMilliseconds * 0.001f);
        const auto attackCoefficient = std::exp (-1.0f / (attackSeconds * static_cast<float> (currentSampleRate)));
        const auto releaseCoefficient = std::exp (-1.0f / (releaseSeconds * static_cast<float> (currentSampleRate)));
        const auto ratio = eq::ratioForIndex (settings.ratioIndex);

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
                ? attackCoefficient
                : releaseCoefficient;

            state.envelopeSquared = coefficient * state.envelopeSquared
                                  + (1.0f - coefficient) * inputSquared;
            const auto levelDb = 10.0f * std::log10 (juce::jmax (state.envelopeSquared, 1.0e-12f));
            const auto overThreshold = juce::jmax (0.0f, levelDb - settings.thresholdDecibels);
            state.gainReductionDb = overThreshold * (1.0f - 1.0f / ratio);
        }

        gainReductionDb[static_cast<size_t> (band)] = state.gainReductionDb;
        state.meterDb.store (state.gainReductionDb);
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

float ContourEQAudioProcessor::getBandGainReductionDb (
    int bandIndex,
    eq::ParameterGroup group) const noexcept
{
    if (! juce::isPositiveAndBelow (bandIndex, eq::numBands))
        return 0.0f;

    return dynamicBands[static_cast<size_t> (group)][static_cast<size_t> (bandIndex)].meterDb.load();
}

void ContourEQAudioProcessor::addParameterListeners()
{
    apvts.addParameterListener (eq::msModeParamID, this);

    for (const auto group : { eq::ParameterGroup::stereo,
                              eq::ParameterGroup::mid,
                              eq::ParameterGroup::side })
    {
        for (int band = 0; band < eq::numBands; ++band)
        {
            for (const auto* suffix : { "Active", "Enabled", "Type", "Freq", "Gain", "Q" })
                apvts.addParameterListener (eq::makeBandParamID (band, suffix, group), this);
        }
    }
}

void ContourEQAudioProcessor::removeParameterListeners()
{
    apvts.removeParameterListener (eq::msModeParamID, this);

    for (const auto group : { eq::ParameterGroup::stereo,
                              eq::ParameterGroup::mid,
                              eq::ParameterGroup::side })
    {
        for (int band = 0; band < eq::numBands; ++band)
        {
            for (const auto* suffix : { "Active", "Enabled", "Type", "Freq", "Gain", "Q" })
                apvts.removeParameterListener (eq::makeBandParamID (band, suffix, group), this);
        }
    }
}

void ContourEQAudioProcessor::pushAnalyzerSamples (const juce::AudioBuffer<float>& buffer)
{
    int start1 = 0;
    int size1 = 0;
    int start2 = 0;
    int size2 = 0;
    analyzerFifo.prepareToWrite (buffer.getNumSamples(), start1, size1, start2, size2);

    const auto copyBlock = [&] (int destinationStart, int sourceStart, int count)
    {
        const auto editedGroup = eq::getEditedParameterGroup (apvts);
        constexpr float inverseRootTwo = 0.70710678118f;

        for (int sample = 0; sample < count; ++sample)
        {
            const auto left = buffer.getSample (0, sourceStart + sample);
            const auto right = buffer.getNumChannels() > 1
                ? buffer.getSample (1, sourceStart + sample)
                : left;
            float analyzerSample = 0.0f;

            switch (editedGroup)
            {
                case eq::ParameterGroup::stereo:
                    analyzerSample = (left + right) * 0.5f;
                    break;

                case eq::ParameterGroup::mid:
                    analyzerSample = buffer.getNumChannels() > 1
                        ? (left + right) * inverseRootTwo
                        : left;
                    break;

                case eq::ParameterGroup::side:
                    analyzerSample = buffer.getNumChannels() > 1
                        ? (left - right) * inverseRootTwo
                        : 0.0f;
                    break;
            }

            analyzerSamples[static_cast<size_t> (destinationStart + sample)]
                = analyzerSample;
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
