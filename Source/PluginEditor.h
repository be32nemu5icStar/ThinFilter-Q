#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

class ContinuousRotarySlider final : public juce::Slider
{
public:
    ContinuousRotarySlider();

    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    enum class DragSource
    {
        none,
        knob,
        textBox
    };

    juce::Point<float> eventPositionInSlider (const juce::MouseEvent&) const;
    bool isTextBoxEvent (const juce::MouseEvent&) const;
    double angleForPosition (juce::Point<float>) const;
    void beginCustomDrag();
    void updateFromAngle (double angle, bool fineAdjustment);
    void updateFromTextDrag (float verticalDistance, bool fineAdjustment);
    void endCustomDrag();

    DragSource dragSource = DragSource::none;
    double dragStartValue = 0.0;
    double previousAngle = 0.0;
    double continuousProportion = 0.0;
    float textDragStartY = 0.0f;
    bool textDragStarted = false;
    std::unique_ptr<ScopedDragNotification> dragNotification;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ContinuousRotarySlider)
};

class ResponseCurveComponent final : public juce::Component,
                                     private juce::Timer
{
public:
    explicit ResponseCurveComponent (ContourEQAudioProcessor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    int getSelectedBand() const noexcept { return selectedBand; }
    void selectBand (int newIndex);
    void setSpectrumColour (juce::Colour newColour);
    void refreshEditedGroup();
    std::function<void (int)> onBandSelectionChanged;
    std::function<void()> onBandListChanged;

private:
    struct BandNode
    {
        int bandIndex = -1;
        juce::Point<float> position;
        eq::BandSettings settings;
    };

    struct BandNodeList
    {
        std::array<BandNode, eq::numBands> items {};
        int size = 0;
    };

    juce::Rectangle<float> getPlotBounds() const;
    void initialiseSpectrumAnalyzer();
    juce::Path createResponsePath (juce::Rectangle<float> bounds);
    juce::Path createSpectrumPath (juce::Rectangle<float> bounds);
    juce::Path createGainReductionPath (juce::Rectangle<float> bounds) const;
    void drawGainReductionOverlay (juce::Graphics&, juce::Rectangle<float> bounds) const;
    BandNodeList buildNodes (juce::Rectangle<float> bounds) const;
    void processAnalyzerSamples();
    void generateSpectrum();
    float xToFrequency (float x, juce::Rectangle<float> bounds) const;
    float yToGain (float y, juce::Rectangle<float> bounds) const;
    float frequencyToX (float frequency, juce::Rectangle<float> bounds) const;
    float gainToY (float gain, juce::Rectangle<float> bounds) const;
    int hitTestBand (juce::Point<float> point, juce::Rectangle<float> bounds) const;
    void setSelectedBand (int newIndex);
    int addBandAt (juce::Point<float> position, juce::Rectangle<float> bounds);
    void timerCallback() override;

    ContourEQAudioProcessor& processor;
    int selectedBand = 2;
    int activeDragBand = -1;
    eq::BandSettings dragStartSettings;

    int spectrumFftOrder = 11;
    int spectrumFftSize = 1 << spectrumFftOrder;
    int analyzerInputIndex = 0;
    juce::Colour spectrumColour { 0xff5aa9d6 };
    std::unique_ptr<juce::dsp::FFT> spectrumFft;
    std::unique_ptr<juce::dsp::WindowingFunction<float>> spectrumWindow;
    std::vector<float> analyzerInput;
    std::vector<float> completedAnalyzerInput;
    std::vector<float> fftData;
    std::vector<float> spectrumDecibels;
    std::vector<float> gainReductionPixels;
    std::vector<float> rawGainReductionPixels;
    std::vector<float> pixelLogFrequencies;

    bool spectrumNeedsUpdate = false;
    bool spectrumPathDirty = true;
    bool responsePathDirty = true;
    std::vector<float> spectrumYValues;
    std::vector<float> spectrumSmoothedY;
    std::array<juce::dsp::IIR::Coefficients<float>::Ptr, eq::numBands> cachedResponseCoefficients;
    bool responseCoefficientsDirty = true;
    uint32_t lastParameterRevision = 0;
    double lastSampleRate = 0.0;
    juce::Rectangle<float> cachedSpectrumBounds;
    juce::Rectangle<float> cachedResponseBounds;
    juce::Rectangle<float> cachedPixelFrequencyBounds;
    juce::Path cachedSpectrumPath;
    juce::Path cachedResponsePath;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ResponseCurveComponent)
};

class ContourEQAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::ComboBox::Listener,
                                            private juce::Button::Listener,
                                            private juce::Timer
{
public:
    explicit ContourEQAudioProcessorEditor (ContourEQAudioProcessor&);
    ~ContourEQAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    void comboBoxChanged (juce::ComboBox* comboBoxThatHasChanged) override;
    void buttonClicked (juce::Button* buttonThatWasClicked) override;
    void setSelectedBand (int newBandIndex);
    void updateControlLabels();
    void updateDynamicControlEnablement();
    void refreshBandList();
    void updateModeControls();
    void timerCallback() override;

    std::unique_ptr<juce::LookAndFeel_V4> serifLookAndFeel;
    ContourEQAudioProcessor& audioProcessor;
    ResponseCurveComponent responseCurve;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label selectedBandLabel;
    juce::Label selectedBandColourLabel;
    juce::Label typeLabel;
    juce::Label frequencyLabel;
    juce::Label gainLabel;
    juce::Label qLabel;
    juce::Label slopeLabel;
    juce::Label dynamicLabel;
    juce::Label thresholdLabel;
    juce::Label attackLabel;
    juce::Label releaseLabel;
    juce::Label ratioLabel;
    juce::Label gainReductionTitleLabel;
    juce::Label gainReductionValueLabel;
    juce::Label modeLabel;

    juce::ComboBox selectedBandBox;
    juce::ComboBox typeBox;
    juce::ToggleButton enabledButton { "Enabled" };
    juce::ToggleButton dynamicButton { "Dynamic" };
    juce::ToggleButton deltaModeButton { "Delta" };
    ContinuousRotarySlider frequencySlider;
    ContinuousRotarySlider gainSlider;
    ContinuousRotarySlider qSlider;
    ContinuousRotarySlider slopeSlider;
    ContinuousRotarySlider thresholdSlider;
    ContinuousRotarySlider attackSlider;
    ContinuousRotarySlider releaseSlider;
    ContinuousRotarySlider ratioSlider;
    juce::ComboBox midSideChannelBox;
    juce::ToggleButton midSideModeButton { "M/S" };

    int selectedBand = 2;

    std::unique_ptr<ButtonAttachment> enabledAttachment;
    std::unique_ptr<ComboBoxAttachment> typeAttachment;
    std::unique_ptr<SliderAttachment> frequencyAttachment;
    std::unique_ptr<SliderAttachment> gainAttachment;
    std::unique_ptr<SliderAttachment> qAttachment;
    std::unique_ptr<SliderAttachment> slopeAttachment;
    std::unique_ptr<ButtonAttachment> dynamicAttachment;
    std::unique_ptr<SliderAttachment> thresholdAttachment;
    std::unique_ptr<SliderAttachment> attackAttachment;
    std::unique_ptr<SliderAttachment> releaseAttachment;
    std::unique_ptr<SliderAttachment> ratioAttachment;
    std::unique_ptr<ButtonAttachment> midSideModeAttachment;
    std::unique_ptr<ComboBoxAttachment> midSideChannelAttachment;
    std::unique_ptr<ButtonAttachment> deltaModeAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ContourEQAudioProcessorEditor)
};
