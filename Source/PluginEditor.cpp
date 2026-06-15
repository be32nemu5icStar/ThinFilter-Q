#include "PluginEditor.h"

namespace
{
const auto backgroundColour = juce::Colour (0xff0e1116);
const auto panelColour = juce::Colour (0xff151b24);
const auto gridColour = juce::Colour (0xff2d3644);
const auto textColour = juce::Colour (0xffedf2f7);
const auto accentColour = juce::Colour (0xff59c3c3);
const auto curveColour = juce::Colour (0xfff7b267);
const auto inactiveColour = juce::Colour (0xff748094);
constexpr float minGain = -24.0f;
constexpr float maxGain = 24.0f;

juce::Colour bandColour (int bandIndex)
{
    static const std::array<juce::Colour, eq::numInitialBands> initialColours {
        juce::Colour (0xff4ecdc4),
        juce::Colour (0xffff6b6b),
        juce::Colour (0xffffd166),
        juce::Colour (0xff8ac926),
        juce::Colour (0xff70a1ff)
    };

    if (juce::isPositiveAndBelow (bandIndex, eq::numInitialBands))
        return initialColours[static_cast<size_t> (bandIndex)];

    // A stable pseudo-random hue keeps new bands distinct without changing
    // their colour every time the editor is reopened.
    juce::Random random (0x5f3759df + bandIndex * 7919);
    return juce::Colour::fromHSV (random.nextFloat(), 0.72f, 0.96f, 1.0f);
}
}

ContinuousRotarySlider::ContinuousRotarySlider()
{
    setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);
}

void ContinuousRotarySlider::resized()
{
    juce::Slider::resized();

    // The value label is a child component, so listen to its mouse events as well.
    for (auto* child : getChildren())
        child->addMouseListener (this, false);
}

juce::Point<float> ContinuousRotarySlider::eventPositionInSlider (
    const juce::MouseEvent& event) const
{
    return event.getEventRelativeTo (
        const_cast<ContinuousRotarySlider*> (this)).position;
}

bool ContinuousRotarySlider::isTextBoxEvent (const juce::MouseEvent& event) const
{
    const auto layout = getLookAndFeel().getSliderLayout (*const_cast<ContinuousRotarySlider*> (this));
    return layout.textBoxBounds.contains (
        eventPositionInSlider (event).roundToInt());
}

double ContinuousRotarySlider::angleForPosition (juce::Point<float> position) const
{
    const auto layout = getLookAndFeel().getSliderLayout (*const_cast<ContinuousRotarySlider*> (this));
    const auto centre = layout.sliderBounds.toFloat().getCentre();
    const auto offset = position - centre;

    // Clockwise angles increase, with zero at 12 o'clock.
    return std::atan2 (static_cast<double> (offset.x),
                       static_cast<double> (-offset.y));
}

void ContinuousRotarySlider::beginCustomDrag()
{
    if (dragNotification == nullptr)
        dragNotification = std::make_unique<ScopedDragNotification> (*this);
}

void ContinuousRotarySlider::mouseDown (const juce::MouseEvent& event)
{
    if (isTextBoxEvent (event))
    {
        dragSource = DragSource::textBox;
        dragStartValue = getValue();
        textDragStartY = event.getScreenPosition().toFloat().y;
        textDragStarted = false;
        return;
    }

    dragSource = DragSource::knob;
    dragStartValue = getValue();
    continuousProportion = valueToProportionOfLength (dragStartValue);
    previousAngle = angleForPosition (eventPositionInSlider (event));
    beginCustomDrag();
}

void ContinuousRotarySlider::mouseDrag (const juce::MouseEvent& event)
{
    const auto fineAdjustment = event.mods.isShiftDown();

    if (dragSource == DragSource::knob)
    {
        updateFromAngle (
            angleForPosition (eventPositionInSlider (event)),
            fineAdjustment);
        return;
    }

    if (dragSource == DragSource::textBox)
    {
        const auto verticalDistance = textDragStartY - event.getScreenPosition().toFloat().y;

        if (! textDragStarted && std::abs (verticalDistance) >= 3.0f)
        {
            textDragStarted = true;
            beginCustomDrag();
        }

        if (textDragStarted)
            updateFromTextDrag (verticalDistance, fineAdjustment);
    }
}

void ContinuousRotarySlider::updateFromAngle (double angle, bool fineAdjustment)
{
    auto delta = angle - previousAngle;

    while (delta > juce::MathConstants<double>::pi)
        delta -= juce::MathConstants<double>::twoPi;

    while (delta < -juce::MathConstants<double>::pi)
        delta += juce::MathConstants<double>::twoPi;

    previousAngle = angle;

    constexpr auto rotaryTravel = juce::MathConstants<double>::pi * 1.5;
    continuousProportion += delta / rotaryTravel * (fineAdjustment ? 0.15 : 1.0);
    continuousProportion = juce::jlimit (0.0, 1.0, continuousProportion);
    setValue (proportionOfLengthToValue (continuousProportion),
              juce::sendNotificationSync);
}

void ContinuousRotarySlider::updateFromTextDrag (
    float verticalDistance,
    bool fineAdjustment)
{
    constexpr float normalPixelsForFullRange = 180.0f;
    const auto sensitivity = fineAdjustment ? 0.15f : 1.0f;
    const auto startProportion = valueToProportionOfLength (dragStartValue);
    const auto targetProportion = juce::jlimit (
        0.0,
        1.0,
        startProportion
            + static_cast<double> (verticalDistance / normalPixelsForFullRange * sensitivity));

    setValue (proportionOfLengthToValue (targetProportion),
              juce::sendNotificationSync);
}

void ContinuousRotarySlider::mouseUp (const juce::MouseEvent&)
{
    endCustomDrag();
}

void ContinuousRotarySlider::mouseDoubleClick (const juce::MouseEvent& event)
{
    if (event.eventComponent == this)
        juce::Slider::mouseDoubleClick (event);
}

void ContinuousRotarySlider::endCustomDrag()
{
    dragNotification.reset();
    dragSource = DragSource::none;
    textDragStarted = false;
}

ResponseCurveComponent::ResponseCurveComponent (ContourEQAudioProcessor& p)
    : processor (p)
{
    setSpectrumResolution (spectrumFftOrder);
    lastParameterRevision = processor.getParameterRevision();
    lastSampleRate = processor.getCurrentSampleRate();
    startTimerHz (24);
}

void ResponseCurveComponent::paint (juce::Graphics& g)
{
    auto bounds = getPlotBounds();

    g.setColour (panelColour);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 18.0f);

    g.setColour (textColour.withAlpha (0.62f));
    g.setFont (juce::FontOptions (11.0f));

    for (auto gain : { 24.0f, 12.0f, 0.0f, -12.0f, -24.0f })
    {
        const auto y = gainToY (gain, bounds);
        const auto value = gain > 0.0f
            ? "+" + juce::String (juce::roundToInt (gain))
            : juce::String (juce::roundToInt (gain));
        const auto labelBounds = juce::Rectangle<int> (
            4,
            juce::roundToInt (y) - 8,
            juce::jmax (1, juce::roundToInt (bounds.getX()) - 10),
            16);

        g.drawFittedText (value + " dB", labelBounds,
                          juce::Justification::centredRight, 1);
    }

    juce::Graphics::ScopedSaveState plotClip (g);
    g.reduceClipRegion (bounds.toNearestInt());

    g.setColour (gridColour);

    for (auto frequency : { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f })
    {
        const auto x = frequencyToX (frequency, bounds);
        g.drawVerticalLine (juce::roundToInt (x), bounds.getY(), bounds.getBottom());
    }

    for (auto gain : { -24.0f, -12.0f, 0.0f, 12.0f, 24.0f })
    {
        const auto y = gainToY (gain, bounds);
        g.setColour (gain == 0.0f ? accentColour.withAlpha (0.35f) : gridColour);
        g.drawHorizontalLine (juce::roundToInt (y), bounds.getX(), bounds.getRight());
    }

    auto spectrum = createSpectrumPath (bounds);
    if (! spectrum.isEmpty())
    {
        auto spectrumFill = spectrum;
        spectrumFill.lineTo (bounds.getRight(), bounds.getBottom());
        spectrumFill.lineTo (bounds.getX(), bounds.getBottom());
        spectrumFill.closeSubPath();

        g.setColour (spectrumColour.withAlpha (0.12f));
        g.fillPath (spectrumFill);
        g.setColour (spectrumColour.withAlpha (0.34f));
        g.strokePath (spectrum, juce::PathStrokeType (1.25f));
    }

    drawGainReductionOverlay (g, bounds);

    g.setColour (textColour.withAlpha (0.65f));
    g.setFont (juce::FontOptions (12.0f));

    for (auto frequency : { 20.0f, 100.0f, 1000.0f, 10000.0f, 20000.0f })
    {
        const auto x = frequencyToX (frequency, bounds);
        const auto label = frequency >= 1000.0f
            ? juce::String (frequency / 1000.0f, frequency == 1000.0f ? 0 : 1) + "k"
            : juce::String (juce::roundToInt (frequency));
        g.drawFittedText (label, juce::Rectangle<int> (juce::roundToInt (x - 20.0f), juce::roundToInt (bounds.getBottom() - 20.0f), 40, 16), juce::Justification::centred, 1);
    }

    auto response = createResponsePath (bounds);
    g.setColour (curveColour);
    g.strokePath (response, juce::PathStrokeType (2.5f));

    auto nodes = buildNodes (bounds);
    for (int i = 0; i < nodes.size(); ++i)
    {
        const auto& node = nodes.getReference (i);
        const auto isSelected = node.bandIndex == selectedBand;
        const auto nodeColour = node.settings.enabled ? bandColour (node.bandIndex) : inactiveColour;

        g.setColour (nodeColour.withAlpha (isSelected ? 0.95f : 0.65f));
        g.fillEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre (node.position));

        g.setColour (backgroundColour);
        g.drawEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre (node.position), isSelected ? 3.0f : 1.5f);
    }
}

void ResponseCurveComponent::mouseDown (const juce::MouseEvent& event)
{
    auto bounds = getPlotBounds();
    activeDragBand = hitTestBand (event.position, bounds);

    if (activeDragBand >= 0)
    {
        setSelectedBand (activeDragBand);
        auto& apvts = processor.getValueTreeState();
        const auto group = eq::getEditedParameterGroup (apvts);
        dragStartSettings = eq::getBandSettings (apvts, activeDragBand, group);

        if (auto* frequency = apvts.getParameter (
                eq::makeBandParamID (activeDragBand, "Freq", group)))
            frequency->beginChangeGesture();

        const auto verticalParameter = eq::bandTypeUsesGain (dragStartSettings.type) ? "Gain" : "Q";
        if (auto* parameter = apvts.getParameter (
                eq::makeBandParamID (activeDragBand, verticalParameter, group)))
            parameter->beginChangeGesture();
    }
}

void ResponseCurveComponent::mouseDoubleClick (const juce::MouseEvent& event)
{
    const auto bounds = getPlotBounds();

    if (! bounds.contains (event.position) || hitTestBand (event.position, bounds) >= 0)
        return;

    const auto newBand = addBandAt (event.position, bounds);

    if (newBand >= 0)
    {
        if (onBandListChanged != nullptr)
            onBandListChanged();

        setSelectedBand (newBand);
    }
}

void ResponseCurveComponent::mouseDrag (const juce::MouseEvent& event)
{
    if (activeDragBand < 0)
        return;

    auto bounds = getPlotBounds();
    const auto band = activeDragBand;

    setSelectedBand (band);

    auto& apvts = processor.getValueTreeState();
    const auto group = eq::getEditedParameterGroup (apvts);
    auto settings = eq::getBandSettings (apvts, band, group);

    const auto newFrequency = xToFrequency (juce::jlimit (bounds.getX(), bounds.getRight(), event.position.x), bounds);
    if (auto* freq = apvts.getParameter (eq::makeBandParamID (band, "Freq", group)))
        freq->setValueNotifyingHost (freq->convertTo0to1 (newFrequency));

    if (eq::bandTypeUsesGain (settings.type))
    {
        const auto newGain = yToGain (juce::jlimit (bounds.getY(), bounds.getBottom(), event.position.y), bounds);
        if (auto* gain = apvts.getParameter (eq::makeBandParamID (band, "Gain", group)))
            gain->setValueNotifyingHost (gain->convertTo0to1 (newGain));
    }
    else
    {
        const auto delta = (event.mouseDownPosition.y - event.position.y) / 180.0f;
        const auto newQ = juce::jlimit (0.15f, 10.0f, dragStartSettings.quality + delta);
        if (auto* q = apvts.getParameter (eq::makeBandParamID (band, "Q", group)))
            q->setValueNotifyingHost (q->convertTo0to1 (newQ));
    }
}

void ResponseCurveComponent::mouseUp (const juce::MouseEvent&)
{
    if (activeDragBand >= 0)
    {
        auto& apvts = processor.getValueTreeState();
        const auto group = eq::getEditedParameterGroup (apvts);
        if (auto* frequency = apvts.getParameter (
                eq::makeBandParamID (activeDragBand, "Freq", group)))
            frequency->endChangeGesture();

        const auto verticalParameter = eq::bandTypeUsesGain (dragStartSettings.type) ? "Gain" : "Q";
        if (auto* parameter = apvts.getParameter (
                eq::makeBandParamID (activeDragBand, verticalParameter, group)))
            parameter->endChangeGesture();
    }

    activeDragBand = -1;
}

void ResponseCurveComponent::selectBand (int newIndex)
{
    const auto group = eq::getEditedParameterGroup (processor.getValueTreeState());
    if (! juce::isPositiveAndBelow (newIndex, eq::numBands)
        || ! eq::getBandSettings (processor.getValueTreeState(), newIndex, group).active
        || selectedBand == newIndex)
        return;

    selectedBand = newIndex;
    repaint();
}

void ResponseCurveComponent::refreshEditedGroup()
{
    const auto group = eq::getEditedParameterGroup (processor.getValueTreeState());

    if (! eq::getBandSettings (processor.getValueTreeState(), selectedBand, group).active)
    {
        for (int band = 0; band < eq::numBands; ++band)
        {
            if (eq::getBandSettings (processor.getValueTreeState(), band, group).active)
            {
                selectedBand = band;
                break;
            }
        }
    }

    std::fill (gainReductionPixels.begin(), gainReductionPixels.end(), 0.0f);
    responseCoefficientsDirty = true;
    responsePathDirty = true;
    repaint();
}

void ResponseCurveComponent::setSpectrumColour (juce::Colour newColour)
{
    spectrumColour = newColour;
    repaint();
}

void ResponseCurveComponent::setSpectrumResolution (int fftOrder)
{
    spectrumFftOrder = juce::jlimit (10, 12, fftOrder);
    spectrumFftSize = 1 << spectrumFftOrder;
    analyzerInputIndex = 0;

    spectrumFft = std::make_unique<juce::dsp::FFT> (spectrumFftOrder);
    spectrumWindow = std::make_unique<juce::dsp::WindowingFunction<float>> (
        static_cast<size_t> (spectrumFftSize),
        juce::dsp::WindowingFunction<float>::hann,
        false);

    analyzerInput.assign (static_cast<size_t> (spectrumFftSize), 0.0f);
    completedAnalyzerInput.assign (static_cast<size_t> (spectrumFftSize), 0.0f);
    fftData.assign (static_cast<size_t> (spectrumFftSize * 2), 0.0f);
    spectrumDecibels.assign (static_cast<size_t> (spectrumFftSize / 2 + 1), -100.0f);
    spectrumNeedsUpdate = false;
    spectrumPathDirty = true;
}

juce::Rectangle<float> ResponseCurveComponent::getPlotBounds() const
{
    return getLocalBounds().toFloat().reduced (18.0f, 18.0f).withTrimmedLeft (38.0f);
}

juce::Path ResponseCurveComponent::createResponsePath (juce::Rectangle<float> bounds)
{
    if (! responsePathDirty && bounds == cachedResponseBounds)
        return cachedResponsePath;

    juce::Path path;
    auto& apvts = processor.getValueTreeState();
    const auto group = eq::getEditedParameterGroup (apvts);
    const auto sampleRate = processor.getCurrentSampleRate();

    if (responseCoefficientsDirty)
    {
        for (int band = 0; band < eq::numBands; ++band)
        {
            const auto settings = eq::getBandSettings (apvts, band, group);

            if (settings.active && settings.enabled)
                cachedResponseCoefficients[static_cast<size_t> (band)]
                    = eq::makeCoefficients (settings, sampleRate);
            else
                cachedResponseCoefficients[static_cast<size_t> (band)] = nullptr;
        }

        responseCoefficientsDirty = false;
    }

    for (int x = 0; x < static_cast<int> (bounds.getWidth()); ++x)
    {
        const auto frequency = xToFrequency (bounds.getX() + static_cast<float> (x), bounds);
        double magnitude = 1.0;

        for (int band = 0; band < eq::numBands; ++band)
        {
            if (const auto& coefficients = cachedResponseCoefficients[static_cast<size_t> (band)])
                magnitude *= static_cast<double> (
                    coefficients->getMagnitudeForFrequency (frequency, sampleRate));
        }

        const auto gain = juce::Decibels::gainToDecibels (static_cast<float> (magnitude), minGain);
        const auto y = gainToY (juce::jlimit (minGain, maxGain, gain), bounds);

        if (x == 0)
            path.startNewSubPath (bounds.getX(), y);
        else
            path.lineTo (bounds.getX() + static_cast<float> (x), y);
    }

    cachedResponseBounds = bounds;
    cachedResponsePath = path;
    responsePathDirty = false;
    return path;
}

juce::Path ResponseCurveComponent::createSpectrumPath (juce::Rectangle<float> bounds)
{
    if (! spectrumPathDirty && bounds == cachedSpectrumBounds)
        return cachedSpectrumPath;

    juce::Path path;

    if (spectrumDecibels.empty() || processor.getCurrentSampleRate() <= 0.0)
        return path;

    const auto sampleRate = processor.getCurrentSampleRate();
    const auto numPixels = juce::roundToInt (bounds.getWidth());
    spectrumYValues.assign (static_cast<size_t> (numPixels), 0.0f);
    spectrumSmoothedY.assign (static_cast<size_t> (numPixels), 0.0f);

    for (int pixel = 0; pixel < numPixels; ++pixel)
    {
        const auto x = bounds.getX() + static_cast<float> (pixel);
        const auto frequency = xToFrequency (x, bounds);
        const auto exactBin = juce::jlimit (
            0.0,
            static_cast<double> (spectrumDecibels.size() - 1),
            frequency * static_cast<double> (spectrumFftSize) / sampleRate);
        const auto lowerBin = static_cast<size_t> (std::floor (exactBin));
        const auto upperBin = juce::jmin (lowerBin + 1, spectrumDecibels.size() - 1);
        const auto binFraction = static_cast<float> (exactBin - static_cast<double> (lowerBin));
        const auto interpolatedDb = juce::jmap (
            binFraction,
            spectrumDecibels[lowerBin],
            spectrumDecibels[upperBin]);
        const auto decibels = juce::jlimit (-72.0f, 0.0f, interpolatedDb);

        spectrumYValues[static_cast<size_t> (pixel)]
            = juce::jmap (decibels, -72.0f, 0.0f, bounds.getBottom(), bounds.getY());
    }

    constexpr std::array<float, 5> smoothingWeights { 1.0f, 2.0f, 3.0f, 2.0f, 1.0f };
    constexpr float totalWeight = 9.0f;

    for (int pixel = 0; pixel < numPixels; ++pixel)
    {
        float weightedY = 0.0f;

        for (int offset = -2; offset <= 2; ++offset)
        {
            const auto sourcePixel = juce::jlimit (0, numPixels - 1, pixel + offset);
            weightedY += spectrumYValues[static_cast<size_t> (sourcePixel)]
                       * smoothingWeights[static_cast<size_t> (offset + 2)];
        }

        spectrumSmoothedY[static_cast<size_t> (pixel)] = weightedY / totalWeight;
    }

    path.startNewSubPath (bounds.getX(), spectrumSmoothedY.front());

    for (int pixel = 1; pixel < numPixels - 1; ++pixel)
    {
        const juce::Point<float> controlPoint {
            bounds.getX() + static_cast<float> (pixel),
            spectrumSmoothedY[static_cast<size_t> (pixel)]
        };
        const juce::Point<float> nextPoint {
            bounds.getX() + static_cast<float> (pixel + 1),
            spectrumSmoothedY[static_cast<size_t> (pixel + 1)]
        };

        const juce::Point<float> midpoint {
            (controlPoint.x + nextPoint.x) * 0.5f,
            (controlPoint.y + nextPoint.y) * 0.5f
        };

        path.quadraticTo (controlPoint, midpoint);
    }

    path.lineTo (bounds.getRight(), spectrumSmoothedY.back());
    cachedSpectrumBounds = bounds;
    cachedSpectrumPath = path;
    spectrumPathDirty = false;
    return path;
}

juce::Path ResponseCurveComponent::createGainReductionPath (juce::Rectangle<float> bounds) const
{
    juce::Path path;
    const auto numPixels = juce::jmax (2, juce::roundToInt (bounds.getWidth()));

    if (static_cast<int> (gainReductionPixels.size()) != numPixels)
        return path;

    constexpr float topInset = 3.0f;
    constexpr float maximumDisplayedReductionDb = 18.0f;
    const auto baselineY = bounds.getY() + topInset;
    const auto maximumDepth = juce::jmin (74.0f, bounds.getHeight() * 0.28f);

    const auto reductionToY = [&] (float reductionDb)
    {
        const auto proportion = juce::jlimit (0.0f, 1.0f, reductionDb / maximumDisplayedReductionDb);
        return baselineY + proportion * maximumDepth;
    };

    path.startNewSubPath (bounds.getX(), reductionToY (gainReductionPixels.front()));

    for (int pixel = 1; pixel < numPixels - 1; ++pixel)
    {
        const juce::Point<float> point {
            bounds.getX() + static_cast<float> (pixel),
            reductionToY (gainReductionPixels[static_cast<size_t> (pixel)])
        };
        const juce::Point<float> nextPoint {
            bounds.getX() + static_cast<float> (pixel + 1),
            reductionToY (gainReductionPixels[static_cast<size_t> (pixel + 1)])
        };

        path.quadraticTo (point, {
            (point.x + nextPoint.x) * 0.5f,
            (point.y + nextPoint.y) * 0.5f
        });
    }

    path.lineTo (bounds.getRight(), reductionToY (gainReductionPixels.back()));
    return path;
}

void ResponseCurveComponent::drawGainReductionOverlay (
    juce::Graphics& g,
    juce::Rectangle<float> bounds) const
{
    auto curve = createGainReductionPath (bounds);

    if (curve.isEmpty())
        return;

    const auto baselineY = bounds.getY() + 3.0f;
    auto fill = curve;
    fill.lineTo (bounds.getRight(), baselineY);
    fill.lineTo (bounds.getX(), baselineY);
    fill.closeSubPath();

    const auto glass = juce::Colour (0xffdce3e8);
    juce::ColourGradient fillGradient (
        glass.withAlpha (0.24f), bounds.getX(), baselineY,
        glass.withAlpha (0.045f), bounds.getX(), baselineY + 76.0f,
        false);
    fillGradient.addColour (0.34, glass.withAlpha (0.14f));
    fillGradient.addColour (0.78, glass.withAlpha (0.065f));
    g.setGradientFill (fillGradient);
    g.fillPath (fill);

    // Broad translucent strokes give the edge a soft refracted-glass halo.
    g.setColour (glass.withAlpha (0.055f));
    g.strokePath (curve, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    g.setColour (glass.withAlpha (0.13f));
    g.strokePath (curve, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    g.setColour (juce::Colours::white.withAlpha (0.46f));
    g.strokePath (curve, juce::PathStrokeType (1.15f, juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));

    g.setColour (glass.withAlpha (0.18f));
    g.drawHorizontalLine (juce::roundToInt (baselineY), bounds.getX(), bounds.getRight());
}

juce::Array<ResponseCurveComponent::BandNode> ResponseCurveComponent::buildNodes (juce::Rectangle<float> bounds) const
{
    juce::Array<BandNode> nodes;
    auto& apvts = processor.getValueTreeState();
    const auto group = eq::getEditedParameterGroup (apvts);

    for (int band = 0; band < eq::numBands; ++band)
    {
        const auto settings = eq::getBandSettings (apvts, band, group);

        if (! settings.active)
            continue;

        const auto gain = eq::bandTypeUsesGain (settings.type) ? settings.gainDecibels : 0.0f;
        nodes.add ({ band, { frequencyToX (settings.frequency, bounds), gainToY (gain, bounds) }, settings });
    }

    return nodes;
}

float ResponseCurveComponent::xToFrequency (float x, juce::Rectangle<float> bounds) const
{
    const auto proportion = (x - bounds.getX()) / bounds.getWidth();
    return eq::frequencyRange().convertFrom0to1 (proportion);
}

float ResponseCurveComponent::yToGain (float y, juce::Rectangle<float> bounds) const
{
    const auto proportion = (y - bounds.getY()) / bounds.getHeight();
    return juce::jmap (1.0f - proportion, minGain, maxGain);
}

float ResponseCurveComponent::frequencyToX (float frequency, juce::Rectangle<float> bounds) const
{
    const auto proportion = eq::frequencyRange().convertTo0to1 (frequency);
    return bounds.getX() + proportion * bounds.getWidth();
}

float ResponseCurveComponent::gainToY (float gain, juce::Rectangle<float> bounds) const
{
    const auto proportion = juce::jmap (gain, minGain, maxGain, 0.0f, 1.0f);
    return bounds.getBottom() - proportion * bounds.getHeight();
}

int ResponseCurveComponent::hitTestBand (juce::Point<float> point, juce::Rectangle<float> bounds) const
{
    auto nodes = buildNodes (bounds);
    auto nearestBand = -1;
    auto nearestDistance = std::numeric_limits<float>::max();

    for (int i = 0; i < nodes.size(); ++i)
    {
        const auto distance = nodes.getReference (i).position.getDistanceFrom (point);

        if (distance < nearestDistance)
        {
            nearestDistance = distance;
            nearestBand = nodes.getReference (i).bandIndex;
        }
    }

    return nearestDistance <= 18.0f ? nearestBand : -1;
}

void ResponseCurveComponent::setSelectedBand (int newIndex)
{
    const auto group = eq::getEditedParameterGroup (processor.getValueTreeState());
    if (! juce::isPositiveAndBelow (newIndex, eq::numBands)
        || ! eq::getBandSettings (processor.getValueTreeState(), newIndex, group).active)
        return;

    if (selectedBand == newIndex)
        return;

    selectedBand = newIndex;

    if (onBandSelectionChanged != nullptr)
        onBandSelectionChanged (selectedBand);

    repaint();
}

int ResponseCurveComponent::addBandAt (juce::Point<float> position, juce::Rectangle<float> bounds)
{
    auto& apvts = processor.getValueTreeState();
    const auto group = eq::getEditedParameterGroup (apvts);
    auto newBand = -1;

    for (int band = 0; band < eq::numBands; ++band)
    {
        if (! eq::getBandSettings (apvts, band, group).active)
        {
            newBand = band;
            break;
        }
    }

    if (newBand < 0)
        return -1;

    const auto setParameter = [&] (const juce::String& suffix, float plainValue)
    {
        if (auto* parameter = apvts.getParameter (
                eq::makeBandParamID (newBand, suffix, group)))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (plainValue));
            parameter->endChangeGesture();
        }
    };

    setParameter ("Type", static_cast<float> (eq::BandType::bell));
    setParameter ("Freq", xToFrequency (position.x, bounds));
    setParameter ("Gain", yToGain (position.y, bounds));
    setParameter ("Q", 0.71f);
    setParameter ("Enabled", 1.0f);
    setParameter ("Active", 1.0f);
    return newBand;
}

void ResponseCurveComponent::timerCallback()
{
    const auto parameterRevision = processor.getParameterRevision();
    const auto sampleRate = processor.getCurrentSampleRate();

    if (parameterRevision != lastParameterRevision)
    {
        lastParameterRevision = parameterRevision;
        responseCoefficientsDirty = true;
        responsePathDirty = true;
    }

    if (std::abs (sampleRate - lastSampleRate) > 0.5)
    {
        lastSampleRate = sampleRate;
        responseCoefficientsDirty = true;
        responsePathDirty = true;
        spectrumPathDirty = true;
    }

    processAnalyzerSamples();

    const auto bounds = getPlotBounds();
    const auto numPixels = juce::jmax (2, juce::roundToInt (bounds.getWidth()));
    rawGainReductionPixels.assign (static_cast<size_t> (numPixels), 0.0f);

    if (static_cast<int> (pixelLogFrequencies.size()) != numPixels
        || cachedPixelFrequencyBounds != bounds)
    {
        pixelLogFrequencies.resize (static_cast<size_t> (numPixels));

        for (int pixel = 0; pixel < numPixels; ++pixel)
        {
            const auto frequency = xToFrequency (
                bounds.getX() + static_cast<float> (pixel), bounds);
            pixelLogFrequencies[static_cast<size_t> (pixel)] = std::log2 (frequency);
        }

        cachedPixelFrequencyBounds = bounds;
    }

    auto& apvts = processor.getValueTreeState();
    const auto group = eq::getEditedParameterGroup (apvts);

    for (int band = 0; band < eq::numBands; ++band)
    {
        const auto bandSettings = eq::getBandSettings (apvts, band, group);
        const auto dynamicSettings = eq::getDynamicSettings (apvts, band, group);
        const auto reductionDb = processor.getBandGainReductionDb (band, group);

        if (! bandSettings.active || ! bandSettings.enabled || ! dynamicSettings.enabled
            || ! eq::bandTypeUsesGain (bandSettings.type) || reductionDb <= 0.01f)
            continue;

        const auto centreLog = std::log2 (juce::jmax (20.0f, bandSettings.frequency));
        const auto widthOctaves = juce::jlimit (0.12f, 3.5f, 1.15f / bandSettings.quality);

        for (int pixel = 0; pixel < numPixels; ++pixel)
        {
            const auto octaveDistance =
                pixelLogFrequencies[static_cast<size_t> (pixel)] - centreLog;
            float influence = 0.0f;

            switch (bandSettings.type)
            {
                case eq::BandType::bell:
                {
                    const auto normalisedDistance = octaveDistance / widthOctaves;
                    influence = std::exp (-0.5f * normalisedDistance * normalisedDistance);
                    break;
                }

                case eq::BandType::lowShelf:
                    influence = 1.0f / (1.0f + std::exp (octaveDistance * 5.0f / widthOctaves));
                    break;

                case eq::BandType::highShelf:
                    influence = 1.0f / (1.0f + std::exp (-octaveDistance * 5.0f / widthOctaves));
                    break;

                case eq::BandType::lowCut:
                case eq::BandType::highCut:
                    break;
            }

            rawGainReductionPixels[static_cast<size_t> (pixel)] += reductionDb * influence;
        }
    }

    gainReductionPixels.resize (static_cast<size_t> (numPixels), 0.0f);

    constexpr int smoothingRadius = 5;
    for (int pixel = 0; pixel < numPixels; ++pixel)
    {
        float weightedReduction = 0.0f;
        float totalWeight = 0.0f;

        for (int offset = -smoothingRadius; offset <= smoothingRadius; ++offset)
        {
            const auto sourcePixel = juce::jlimit (0, numPixels - 1, pixel + offset);
            const auto weight = static_cast<float> (smoothingRadius + 1 - std::abs (offset));
            weightedReduction += rawGainReductionPixels[static_cast<size_t> (sourcePixel)] * weight;
            totalWeight += weight;
        }

        const auto target = weightedReduction / totalWeight;
        auto& displayed = gainReductionPixels[static_cast<size_t> (pixel)];
        const auto interpolation = target > displayed ? 0.62f : 0.24f;
        displayed += interpolation * (target - displayed);
    }

    repaint();
}

void ResponseCurveComponent::processAnalyzerSamples()
{
    std::array<float, 4096> incoming {};

    for (;;)
    {
        const auto samplesRead = processor.pullAnalyzerSamples (incoming.data(), static_cast<int> (incoming.size()));

        if (samplesRead == 0)
            break;

        for (int sample = 0; sample < samplesRead; ++sample)
        {
            analyzerInput[static_cast<size_t> (analyzerInputIndex++)] = incoming[static_cast<size_t> (sample)];

            if (analyzerInputIndex == spectrumFftSize)
            {
                analyzerInput.swap (completedAnalyzerInput);
                analyzerInputIndex = 0;
                spectrumNeedsUpdate = true;
            }
        }
    }

    if (spectrumNeedsUpdate)
    {
        generateSpectrum();
        spectrumNeedsUpdate = false;
    }
}

void ResponseCurveComponent::generateSpectrum()
{
    std::fill (fftData.begin(), fftData.end(), 0.0f);
    std::copy (completedAnalyzerInput.begin(), completedAnalyzerInput.end(), fftData.begin());

    spectrumWindow->multiplyWithWindowingTable (fftData.data(), static_cast<size_t> (spectrumFftSize));
    spectrumFft->performFrequencyOnlyForwardTransform (fftData.data(), true);

    const auto normalisation = 2.0f / static_cast<float> (spectrumFftSize);

    for (size_t bin = 0; bin < spectrumDecibels.size(); ++bin)
    {
        const auto decibels = juce::Decibels::gainToDecibels (fftData[bin] * normalisation, -100.0f);
        const auto smoothing = decibels > spectrumDecibels[bin] ? 0.55f : 0.16f;
        spectrumDecibels[bin] += smoothing * (decibels - spectrumDecibels[bin]);
    }

    spectrumPathDirty = true;
}

ContourEQAudioProcessorEditor::ContourEQAudioProcessorEditor (ContourEQAudioProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      responseCurve (p)
{
    audioProcessor.setAnalyzerEnabled (true);
    setOpaque (true);
    setSize (920, 760);

    titleLabel.setText ("ContourEQ", juce::dontSendNotification);
    titleLabel.setColour (juce::Label::textColourId, textColour);
    titleLabel.setFont (juce::FontOptions (28.0f, juce::Font::bold));

    subtitleLabel.setText ("VST3 parametric EQ prototype for fast DAW iteration", juce::dontSendNotification);
    subtitleLabel.setColour (juce::Label::textColourId, textColour.withAlpha (0.72f));

    selectedBandLabel.setText ("Band", juce::dontSendNotification);
    selectedBandColourLabel.setJustificationType (juce::Justification::centred);
    selectedBandColourLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    typeLabel.setText ("Type", juce::dontSendNotification);
    frequencyLabel.setText ("Frequency", juce::dontSendNotification);
    gainLabel.setText ("Gain", juce::dontSendNotification);
    qLabel.setText ("Q", juce::dontSendNotification);
    analyzerLabel.setText ("Spectrum", juce::dontSendNotification);
    redLabel.setText ("R", juce::dontSendNotification);
    greenLabel.setText ("G", juce::dontSendNotification);
    blueLabel.setText ("B", juce::dontSendNotification);
    precisionLabel.setText ("Precision", juce::dontSendNotification);
    dynamicLabel.setText ("DYNAMIC EQ", juce::dontSendNotification);
    dynamicLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    thresholdLabel.setText ("Threshold", juce::dontSendNotification);
    attackLabel.setText ("Attack", juce::dontSendNotification);
    releaseLabel.setText ("Release", juce::dontSendNotification);
    ratioLabel.setText ("Ratio", juce::dontSendNotification);
    gainReductionTitleLabel.setText ("GAIN REDUCTION", juce::dontSendNotification);
    gainReductionTitleLabel.setJustificationType (juce::Justification::centred);
    gainReductionValueLabel.setText ("0.0 dB", juce::dontSendNotification);
    gainReductionValueLabel.setJustificationType (juce::Justification::centred);
    gainReductionValueLabel.setFont (juce::FontOptions (24.0f, juce::Font::bold));
    modeLabel.setText ("MODE", juce::dontSendNotification);
    modeLabel.setColour (juce::Label::textColourId, textColour.withAlpha (0.8f));
    midSideModeButton.setColour (juce::ToggleButton::textColourId, textColour);
    midSideChannelBox.addItem ("Mid", 1);
    midSideChannelBox.addItem ("Side", 2);
    midSideChannelBox.addListener (this);

    for (auto* label : { &selectedBandLabel, &typeLabel, &frequencyLabel, &gainLabel, &qLabel,
                         &analyzerLabel, &redLabel, &greenLabel, &blueLabel, &precisionLabel,
                         &dynamicLabel, &thresholdLabel, &attackLabel, &releaseLabel, &ratioLabel,
                         &gainReductionTitleLabel })
        label->setColour (juce::Label::textColourId, textColour.withAlpha (0.8f));

    gainReductionValueLabel.setColour (juce::Label::backgroundColourId, backgroundColour.withAlpha (0.7f));
    gainReductionValueLabel.setColour (juce::Label::outlineColourId, gridColour);

    addAndMakeVisible (titleLabel);
    addAndMakeVisible (subtitleLabel);
    addAndMakeVisible (responseCurve);
    addAndMakeVisible (modeLabel);
    addAndMakeVisible (midSideModeButton);
    addAndMakeVisible (midSideChannelBox);

    selectedBandBox.addListener (this);
    refreshBandList();

    auto types = eq::bandTypeChoices();
    for (int i = 0; i < types.size(); ++i)
        typeBox.addItem (types[i], i + 1);

    auto ratios = eq::ratioChoices();
    for (int i = 0; i < ratios.size(); ++i)
        ratioBox.addItem (ratios[i], i + 1);

    precisionBox.addItem ("1024", 1);
    precisionBox.addItem ("2048", 2);
    precisionBox.addItem ("4096", 3);
    precisionBox.setSelectedId (2, juce::dontSendNotification);
    precisionBox.addListener (this);

    styleAnalyzerEditor (redEditor);
    styleAnalyzerEditor (greenEditor);
    styleAnalyzerEditor (blueEditor);
    redEditor.setText ("90", false);
    greenEditor.setText ("169", false);
    blueEditor.setText ("214", false);

    const auto updateColour = [this]
    {
        updateSpectrumColour();
    };

    redEditor.onReturnKey = updateColour;
    greenEditor.onReturnKey = updateColour;
    blueEditor.onReturnKey = updateColour;
    redEditor.onFocusLost = updateColour;
    greenEditor.onFocusLost = updateColour;
    blueEditor.onFocusLost = updateColour;

    addAndMakeVisible (selectedBandBox);
    addAndMakeVisible (selectedBandColourLabel);
    addAndMakeVisible (typeBox);
    addAndMakeVisible (enabledButton);
    addAndMakeVisible (frequencySlider);
    addAndMakeVisible (gainSlider);
    addAndMakeVisible (qSlider);
    addAndMakeVisible (dynamicButton);
    addAndMakeVisible (thresholdSlider);
    addAndMakeVisible (attackSlider);
    addAndMakeVisible (releaseSlider);
    addAndMakeVisible (ratioBox);
    addAndMakeVisible (selectedBandLabel);
    addAndMakeVisible (typeLabel);
    addAndMakeVisible (frequencyLabel);
    addAndMakeVisible (gainLabel);
    addAndMakeVisible (qLabel);
    addAndMakeVisible (analyzerLabel);
    addAndMakeVisible (redLabel);
    addAndMakeVisible (greenLabel);
    addAndMakeVisible (blueLabel);
    addAndMakeVisible (precisionLabel);
    addAndMakeVisible (dynamicLabel);
    addAndMakeVisible (thresholdLabel);
    addAndMakeVisible (attackLabel);
    addAndMakeVisible (releaseLabel);
    addAndMakeVisible (ratioLabel);
    addAndMakeVisible (gainReductionTitleLabel);
    addAndMakeVisible (gainReductionValueLabel);
    addAndMakeVisible (redEditor);
    addAndMakeVisible (greenEditor);
    addAndMakeVisible (blueEditor);
    addAndMakeVisible (precisionBox);

    for (juce::Slider* slider : { &frequencySlider, &gainSlider, &qSlider, &thresholdSlider,
                                  &attackSlider, &releaseSlider })
    {
        slider->setColour (juce::Slider::rotarySliderFillColourId, accentColour);
        slider->setColour (juce::Slider::textBoxTextColourId, textColour);
        slider->setColour (juce::Slider::textBoxOutlineColourId, gridColour);
        slider->setColour (juce::Slider::textBoxBackgroundColourId, panelColour.brighter (0.08f));
    }

    enabledButton.setColour (juce::ToggleButton::textColourId, textColour);
    dynamicButton.setColour (juce::ToggleButton::textColourId, textColour);

    auto& apvts = audioProcessor.getValueTreeState();
    midSideModeAttachment = std::make_unique<ButtonAttachment> (
        apvts, eq::msModeParamID, midSideModeButton);
    midSideChannelAttachment = std::make_unique<ComboBoxAttachment> (
        apvts, eq::msEditChannelParamID, midSideChannelBox);
    midSideModeButton.onClick = [safeThis = juce::Component::SafePointer (this)]
    {
        juce::MessageManager::callAsync ([safeThis]
        {
            if (safeThis != nullptr)
                safeThis->updateModeControls();
        });
    };

    responseCurve.onBandSelectionChanged = [this] (int band)
    {
        setSelectedBand (band);
    };

    responseCurve.onBandListChanged = [this]
    {
        refreshBandList();
    };

    setSelectedBand (selectedBand);
    updateModeControls();
    startTimerHz (15);
}

ContourEQAudioProcessorEditor::~ContourEQAudioProcessorEditor()
{
    audioProcessor.setAnalyzerEnabled (false);
}

void ContourEQAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (backgroundColour);

    auto bounds = getLocalBounds().toFloat();
    juce::ColourGradient gradient (backgroundColour.brighter (0.08f), bounds.getTopLeft(), backgroundColour.darker (0.2f), bounds.getBottomRight(), false);
    g.setGradientFill (gradient);
    g.fillRect (getLocalBounds());

    auto controlArea = getLocalBounds().removeFromBottom (315).reduced (20, 0);
    g.setColour (panelColour.withAlpha (0.96f));
    g.fillRoundedRectangle (controlArea.toFloat().reduced (0.0f, 10.0f), 18.0f);
}

void ContourEQAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds().reduced (20);
    auto header = bounds.removeFromTop (56);

    titleLabel.setBounds (header.removeFromLeft (150));
    modeLabel.setBounds (header.removeFromLeft (44));
    midSideModeButton.setBounds (header.removeFromLeft (58).reduced (0, 13));
    midSideChannelBox.setBounds (header.removeFromLeft (82).reduced (2, 13));
    header.removeFromLeft (8);
    auto analyzerArea = header.removeFromRight (470);
    subtitleLabel.setBounds (header);

    analyzerLabel.setBounds (analyzerArea.removeFromLeft (66));

    const auto layoutRgbEditor = [&] (juce::Label& label, juce::TextEditor& editor)
    {
        label.setBounds (analyzerArea.removeFromLeft (16));
        editor.setBounds (analyzerArea.removeFromLeft (42).reduced (0, 13));
        analyzerArea.removeFromLeft (5);
    };

    layoutRgbEditor (redLabel, redEditor);
    layoutRgbEditor (greenLabel, greenEditor);
    layoutRgbEditor (blueLabel, blueEditor);

    precisionLabel.setBounds (analyzerArea.removeFromLeft (66));
    precisionBox.setBounds (analyzerArea.removeFromLeft (90).reduced (0, 13));

    auto controlsArea = bounds.removeFromBottom (305);
    responseCurve.setBounds (bounds);

    controlsArea.reduce (16, 16);
    auto staticControls = controlsArea.removeFromTop (137);
    controlsArea.removeFromTop (10);

    auto leftStrip = staticControls.removeFromLeft (180);
    selectedBandLabel.setBounds (leftStrip.removeFromTop (20));
    selectedBandBox.setBounds (leftStrip.removeFromTop (28));
    leftStrip.removeFromTop (6);
    selectedBandColourLabel.setBounds (leftStrip.removeFromTop (24));
    leftStrip.removeFromTop (8);
    typeLabel.setBounds (leftStrip.removeFromTop (20));
    typeBox.setBounds (leftStrip.removeFromTop (28));
    leftStrip.removeFromTop (18);
    enabledButton.setBounds (leftStrip.removeFromTop (28));

    auto knobWidth = staticControls.getWidth() / 3;
    auto freqArea = staticControls.removeFromLeft (knobWidth);
    auto gainArea = staticControls.removeFromLeft (knobWidth);
    auto qArea = staticControls;

    frequencyLabel.setBounds (freqArea.removeFromTop (20));
    frequencySlider.setBounds (freqArea.reduced (10, 0));

    gainLabel.setBounds (gainArea.removeFromTop (20));
    gainSlider.setBounds (gainArea.reduced (10, 0));

    qLabel.setBounds (qArea.removeFromTop (20));
    qSlider.setBounds (qArea.reduced (10, 0));

    auto dynamicInfo = controlsArea.removeFromLeft (180);
    dynamicLabel.setBounds (dynamicInfo.removeFromTop (20));
    dynamicButton.setBounds (dynamicInfo.removeFromTop (26));
    dynamicInfo.removeFromTop (4);
    gainReductionTitleLabel.setBounds (dynamicInfo.removeFromTop (18));
    gainReductionValueLabel.setBounds (dynamicInfo.removeFromTop (42).reduced (4, 2));

    auto dynamicControlWidth = controlsArea.getWidth() / 4;
    auto thresholdArea = controlsArea.removeFromLeft (dynamicControlWidth);
    auto attackArea = controlsArea.removeFromLeft (dynamicControlWidth);
    auto releaseArea = controlsArea.removeFromLeft (dynamicControlWidth);
    auto ratioArea = controlsArea;

    thresholdLabel.setBounds (thresholdArea.removeFromTop (20));
    thresholdSlider.setBounds (thresholdArea.reduced (8, 0));
    attackLabel.setBounds (attackArea.removeFromTop (20));
    attackSlider.setBounds (attackArea.reduced (8, 0));
    releaseLabel.setBounds (releaseArea.removeFromTop (20));
    releaseSlider.setBounds (releaseArea.reduced (8, 0));
    ratioLabel.setBounds (ratioArea.removeFromTop (20));
    ratioBox.setBounds (ratioArea.removeFromTop (30).reduced (8, 1));
}

void ContourEQAudioProcessorEditor::comboBoxChanged (juce::ComboBox* comboBoxThatHasChanged)
{
    if (comboBoxThatHasChanged == &selectedBandBox)
        setSelectedBand (selectedBandBox.getSelectedId() - 1);
    else if (comboBoxThatHasChanged == &typeBox)
        updateControlLabels();
    else if (comboBoxThatHasChanged == &precisionBox)
        responseCurve.setSpectrumResolution (precisionBox.getSelectedId() + 9);
    else if (comboBoxThatHasChanged == &midSideChannelBox)
    {
        juce::MessageManager::callAsync (
            [safeThis = juce::Component::SafePointer (this)]
            {
                if (safeThis != nullptr)
                    safeThis->updateModeControls();
            });
    }
}

void ContourEQAudioProcessorEditor::setSelectedBand (int newBandIndex)
{
    const auto group = eq::getEditedParameterGroup (audioProcessor.getValueTreeState());
    if (! juce::isPositiveAndBelow (newBandIndex, eq::numBands)
        || ! eq::getBandSettings (audioProcessor.getValueTreeState(), newBandIndex, group).active)
        return;

    // Destroy every old attachment before a new one updates the shared controls.
    // Otherwise the old attachment can write the new band's value back to the previous band.
    enabledAttachment.reset();
    typeAttachment.reset();
    frequencyAttachment.reset();
    gainAttachment.reset();
    qAttachment.reset();
    dynamicAttachment.reset();
    thresholdAttachment.reset();
    attackAttachment.reset();
    releaseAttachment.reset();
    ratioAttachment.reset();

    selectedBand = newBandIndex;
    selectedBandBox.setSelectedId (selectedBand + 1, juce::dontSendNotification);
    responseCurve.selectBand (selectedBand);

    auto& apvts = audioProcessor.getValueTreeState();

    enabledAttachment = std::make_unique<ButtonAttachment> (apvts, eq::makeBandParamID (selectedBand, "Enabled", group), enabledButton);
    typeAttachment = std::make_unique<ComboBoxAttachment> (apvts, eq::makeBandParamID (selectedBand, "Type", group), typeBox);
    frequencyAttachment = std::make_unique<SliderAttachment> (apvts, eq::makeBandParamID (selectedBand, "Freq", group), frequencySlider);
    gainAttachment = std::make_unique<SliderAttachment> (apvts, eq::makeBandParamID (selectedBand, "Gain", group), gainSlider);
    qAttachment = std::make_unique<SliderAttachment> (apvts, eq::makeBandParamID (selectedBand, "Q", group), qSlider);
    dynamicAttachment = std::make_unique<ButtonAttachment> (apvts, eq::makeBandParamID (selectedBand, "Dynamic", group), dynamicButton);
    thresholdAttachment = std::make_unique<SliderAttachment> (apvts, eq::makeBandParamID (selectedBand, "Threshold", group), thresholdSlider);
    attackAttachment = std::make_unique<SliderAttachment> (apvts, eq::makeBandParamID (selectedBand, "Attack", group), attackSlider);
    releaseAttachment = std::make_unique<SliderAttachment> (apvts, eq::makeBandParamID (selectedBand, "Release", group), releaseSlider);
    ratioAttachment = std::make_unique<ComboBoxAttachment> (apvts, eq::makeBandParamID (selectedBand, "Ratio", group), ratioBox);

    updateControlLabels();
    repaint();
}

void ContourEQAudioProcessorEditor::refreshBandList()
{
    const auto group = eq::getEditedParameterGroup (audioProcessor.getValueTreeState());
    selectedBandBox.clear (juce::dontSendNotification);

    for (int band = 0; band < eq::numBands; ++band)
    {
        if (eq::getBandSettings (audioProcessor.getValueTreeState(), band, group).active)
            selectedBandBox.addItem ("Band " + juce::String (band + 1), band + 1);
    }

    selectedBandBox.setSelectedId (selectedBand + 1, juce::dontSendNotification);
}

void ContourEQAudioProcessorEditor::updateControlLabels()
{
    const auto group = eq::getEditedParameterGroup (audioProcessor.getValueTreeState());
    const auto settings = eq::getBandSettings (audioProcessor.getValueTreeState(), selectedBand, group);
    const auto colour = bandColour (selectedBand);
    const auto colourText = colour.toDisplayString (false).toUpperCase();

    selectedBandColourLabel.setText (eq::groupName (group) + "  Band "
                                     + juce::String (selectedBand + 1) + "  #" + colourText,
                                     juce::dontSendNotification);
    selectedBandColourLabel.setColour (juce::Label::backgroundColourId, colour);
    selectedBandColourLabel.setColour (juce::Label::textColourId,
                                       colour.getPerceivedBrightness() > 0.62f ? backgroundColour : textColour);
    selectedBandColourLabel.setColour (juce::Label::outlineColourId, colour.brighter (0.25f));

    for (auto* slider : { &frequencySlider, &gainSlider, &qSlider, &thresholdSlider,
                          &attackSlider, &releaseSlider })
        slider->setColour (juce::Slider::rotarySliderFillColourId, colour);

    gainReductionValueLabel.setColour (juce::Label::textColourId, colour);

    gainSlider.setEnabled (eq::bandTypeUsesGain (settings.type));
    gainLabel.setEnabled (eq::bandTypeUsesGain (settings.type));
    dynamicButton.setEnabled (eq::bandTypeUsesGain (settings.type));
    const auto dynamicControlsEnabled = eq::bandTypeUsesGain (settings.type);
    thresholdSlider.setEnabled (dynamicControlsEnabled);
    attackSlider.setEnabled (dynamicControlsEnabled);
    releaseSlider.setEnabled (dynamicControlsEnabled);
    ratioBox.setEnabled (dynamicControlsEnabled);
}

void ContourEQAudioProcessorEditor::timerCallback()
{
    const auto group = eq::getEditedParameterGroup (audioProcessor.getValueTreeState());
    const auto gainReduction = audioProcessor.getBandGainReductionDb (selectedBand, group);
    gainReductionValueLabel.setText (
        gainReduction > 0.05f ? "-" + juce::String (gainReduction, 1) + " dB" : "0.0 dB",
        juce::dontSendNotification);
}

void ContourEQAudioProcessorEditor::updateModeControls()
{
    const auto isMidSide = eq::isMidSideMode (audioProcessor.getValueTreeState());
    midSideChannelBox.setEnabled (isMidSide);
    midSideChannelBox.setAlpha (isMidSide ? 1.0f : 0.35f);
    midSideModeButton.setButtonText (isMidSide ? "M/S" : "Stereo");

    responseCurve.refreshEditedGroup();
    refreshBandList();

    const auto group = eq::getEditedParameterGroup (audioProcessor.getValueTreeState());
    if (! eq::getBandSettings (audioProcessor.getValueTreeState(), selectedBand, group).active)
    {
        for (int band = 0; band < eq::numBands; ++band)
        {
            if (eq::getBandSettings (audioProcessor.getValueTreeState(), band, group).active)
            {
                selectedBand = band;
                break;
            }
        }
    }

    setSelectedBand (selectedBand);
    repaint();
}

void ContourEQAudioProcessorEditor::updateSpectrumColour()
{
    const auto readChannel = [] (juce::TextEditor& editor)
    {
        const auto value = juce::jlimit (0, 255, editor.getText().getIntValue());
        editor.setText (juce::String (value), false);
        return static_cast<juce::uint8> (value);
    };

    responseCurve.setSpectrumColour (juce::Colour (
        readChannel (redEditor),
        readChannel (greenEditor),
        readChannel (blueEditor)));
}

void ContourEQAudioProcessorEditor::styleAnalyzerEditor (juce::TextEditor& editor)
{
    editor.setInputRestrictions (3, "0123456789");
    editor.setJustification (juce::Justification::centred);
    editor.setColour (juce::TextEditor::backgroundColourId, panelColour.brighter (0.08f));
    editor.setColour (juce::TextEditor::textColourId, textColour);
    editor.setColour (juce::TextEditor::outlineColourId, gridColour);
    editor.setColour (juce::TextEditor::focusedOutlineColourId, accentColour);
}
