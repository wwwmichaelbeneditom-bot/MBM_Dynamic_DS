#include "PluginEditor.h"

void MBMRotaryLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle, juce::Slider&)
{
    auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (6.0f);
    auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    auto centre = bounds.getCentre();
    auto angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    juce::Path trackArc;
    trackArc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (0xff1F242D));
    g.strokePath (trackArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valueArc;
    valueArc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, rotaryStartAngle, angle, true);
    g.setColour (juce::Colour (0xffF59E0B));
    g.strokePath (valueArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    auto capR = radius * 0.72f;
    juce::ColourGradient capGrad (juce::Colour (0xff3B4150), centre.x - capR * 0.4f, centre.y - capR * 0.4f,
                                  juce::Colour (0xff12141A), centre.x + capR, centre.y + capR, true);
    g.setGradientFill (capGrad);
    g.fillEllipse (centre.x - capR, centre.y - capR, capR * 2.0f, capR * 2.0f);

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -capR + 3.0f, 3.0f, capR * 0.65f, 1.5f);
    pointer.applyTransform (juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    g.setColour (juce::Colour (0xffFDE68A));
    g.fillPath (pointer);
}

MBMDynamicDSEditor::MBMDynamicDSEditor (MBMDynamicDSProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p)
{
    setSize (860, 420);

    auto setupKnob = [this] (juce::Slider& s, juce::Label& l, const juce::String& name, const juce::String& paramId)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 18);
        s.setLookAndFeel (&rotaryLAF);
        s.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffD1D5DB));
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (s);

        l.setText (name, juce::dontSendNotification);
        l.setJustificationType (juce::Justification::centred);
        l.setColour (juce::Label::textColourId, juce::Colour (0xff9CA3AF));
        l.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        addAndMakeVisible (l);

        attachments.push_back (std::make_unique<Attachment> (processorRef.apvts, paramId, s));
    };

    setupKnob (freqKnob, freqLabel, "FREQUENCIA", "frequency");
    setupKnob (qKnob, qLabel, "LARGURA Q", "bandwidth");
    setupKnob (threshKnob, threshLabel, "THRESHOLD", "threshold");
    setupKnob (rangeKnob, rangeLabel, "RANGE MAX", "range");
    setupKnob (ratioKnob, ratioLabel, "RATIO", "ratio");
    setupKnob (attackKnob, attackLabel, "ATTACK", "attack");
    setupKnob (releaseKnob, releaseLabel, "RELEASE", "release");
    setupKnob (inKnob, inLabel, "INPUT", "inputGain");
    setupKnob (mixKnob, mixLabel, "MIX", "mix");
    setupKnob (outKnob, outLabel, "OUTPUT", "outputGain");

    startTimerHz (30);
}

MBMDynamicDSEditor::~MBMDynamicDSEditor()
{
    for (auto* s : { &freqKnob, &qKnob, &threshKnob, &rangeKnob, &ratioKnob, &attackKnob, &releaseKnob, &inKnob, &mixKnob, &outKnob })
        s->setLookAndFeel (nullptr);
}

void MBMDynamicDSEditor::timerCallback()
{
    displayedGr = processorRef.currentGainReductionDb.load();
    repaint();
}

void MBMDynamicDSEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff13151B));
    g.setColour (juce::Colour (0xff0D0F14));
    g.fillRect (0, 0, getWidth(), 56);
    g.setColour (juce::Colour (0xffF59E0B));
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText ("MBM DYNAMIC DS  |  SIGNATURE EDITION", 22, 14, 480, 28, juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff0A0C10));
    g.fillRoundedRectangle (22.0f, 74.0f, static_cast<float> (getWidth() - 44), 34.0f, 6.0f);
    float grNorm = juce::jlimit (0.0f, 1.0f, displayedGr / 24.0f);
    g.setColour (juce::Colour (0xffF59E0B));
    g.fillRoundedRectangle (26.0f, 78.0f, grNorm * (getWidth() - 52), 26.0f, 4.0f);

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText ("GR: -" + juce::String (displayedGr, 1) + " dB", 34, 78, 160, 26, juce::Justification::centredLeft);
}

void MBMDynamicDSEditor::resized()
{
    auto area = getLocalBounds().reduced (20);
    area.removeFromTop (112);

    auto rowTop = area.removeFromTop (135);
    auto rowBottom = area;

    const int topW = rowTop.getWidth() / 5;
    std::pair<juce::Slider*, juce::Label*> topKnobs[] = {
        { &freqKnob, &freqLabel }, { &qKnob, &qLabel }, { &threshKnob, &threshLabel },
        { &rangeKnob, &rangeLabel }, { &ratioKnob, &ratioLabel }
    };
    for (auto& [s, l] : topKnobs)
    {
        auto cell = rowTop.removeFromLeft (topW);
        l->setBounds (cell.removeFromTop (18));
        s->setBounds (cell);
    }

    const int botW = rowBottom.getWidth() / 5;
    std::pair<juce::Slider*, juce::Label*> botKnobs[] = {
        { &attackKnob, &attackLabel }, { &releaseKnob, &releaseLabel },
        { &inKnob, &inLabel }, { &mixKnob, &mixLabel }, { &outKnob, &outLabel }
    };
    for (auto& [s, l] : botKnobs)
    {
        auto cell = rowBottom.removeFromLeft (botW);
        l->setBounds (cell.removeFromTop (18));
        s->setBounds (cell);
    }
}
