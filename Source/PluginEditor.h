#pragma once
#include "PluginProcessor.h"

class MBMRotaryLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider&) override;
};

class MBMDynamicDSEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MBMDynamicDSEditor (MBMDynamicDSProcessor&);
    ~MBMDynamicDSEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    MBMDynamicDSProcessor& processorRef;
    MBMRotaryLookAndFeel rotaryLAF;

    juce::Slider freqKnob, qKnob, threshKnob, rangeKnob, ratioKnob, attackKnob, releaseKnob, inKnob, mixKnob, outKnob;
    juce::Label freqLabel, qLabel, threshLabel, rangeLabel, ratioLabel, attackLabel, releaseLabel, inLabel, mixLabel, outLabel;

    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::vector<std::unique_ptr<Attachment>> attachments;

    float displayedGr = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MBMDynamicDSEditor)
};
