#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

class StemLevelerLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           const juce::Slider::SliderStyle style, juce::Slider& slider) override;
};

class StemLevelerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                        private juce::Timer
{
public:
    explicit StemLevelerAudioProcessorEditor (StemLevelerAudioProcessor&);
    ~StemLevelerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateButtonStyles();
    juce::String formatDb (float db) const;

    StemLevelerAudioProcessor& audioProcessor;
    StemLevelerLookAndFeel customLnf;

    juce::TextButton autoBtn       { "Auto" };
    juce::TextButton peakBtn       { "Peak" };
    juce::TextButton rmsBtn        { "RMS" };
    juce::TextButton origAbBtn     { "Original" };
    juce::TextButton procAbBtn     { "Nivelado" };
    juce::TextButton restoreBtn    { "Restaurar Auto" };
    juce::TextButton resetMetersBtn{ "Reset Medidores" };
    juce::TextButton infoBtn       { "!" };
    juce::TextButton closeInfoBtn  { "Cerrar" };

    juce::Slider targetSlider;
    juce::Slider smoothSlider;
    juce::Slider floorSlider;
    juce::Slider maxRangeSlider;
    juce::Slider trimSlider;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> targetAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> smoothAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> floorAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> maxRangeAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> trimAtt;

    juce::Rectangle<int> displayBounds;
    juce::Rectangle<int> meterBounds;
    juce::Rectangle<int> statsBounds;
    juce::Rectangle<int> controlsBounds;

    float meterRmsSmooth = -70.0f;
    float meterPeakSmooth = -70.0f;
    float meterHoldDb = -70.0f;
    int meterHoldCounter = 0;
    bool showInfoOverlay = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StemLevelerAudioProcessorEditor)
};
