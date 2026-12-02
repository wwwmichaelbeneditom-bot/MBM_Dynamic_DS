#include "PluginProcessor.h"
#include "PluginEditor.h"

MBMDynamicDSProcessor::MBMDynamicDSProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "MBM_DS_STATE", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout MBMDynamicDSProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat> ("threshold", "Threshold", -48.0f, 0.0f, -33.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("range", "Range", 0.0f, 24.0f, 10.5f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("ratio", "Ratio", 1.0f, 10.0f, 4.5f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "frequency", "Frequencia",
        juce::NormalisableRange<float> (1500.0f, 16000.0f, 1.0f, 0.35f), 1500.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("bandwidth", "Largura Q", 0.4f, 6.0f, 1.90f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "attack", "Attack",
        juce::NormalisableRange<float> (0.1f, 50.0f, 0.1f, 0.4f), 1.2f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        "release", "Release",
        juce::NormalisableRange<float> (10.0f, 400.0f, 1.0f, 0.4f), 55.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("inputGain", "Input Gain", -12.0f, 12.0f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("outputGain", "Output Gain", -12.0f, 12.0f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("mix", "Mix", 0.0f, 100.0f, 100f));
    params.push_back (std::make_unique<juce::AudioParameterChoice> ("mode", "Modo", juce::StringArray { "Split-Band", "Wideband" }, 0));
    params.push_back (std::make_unique<juce::AudioParameterChoice> ("filterType", "Filtro", juce::StringArray { "Bell", "High-Shelf" }, 0));
    params.push_back (std::make_unique<juce::AudioParameterBool> ("lookahead", "Lookahead", true));
    params.push_back (std::make_unique<juce::AudioParameterBool> ("audition", "Audition", false));
    params.push_back (std::make_unique<juce::AudioParameterBool> ("bypass", "Bypass", false));

    return { params.begin(), params.end() };
}

void MBMDynamicDSProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32> (samplesPerBlock), static_cast<juce::uint32> (getTotalNumOutputChannels()) };

    sidechainFilter.prepare (spec);
    dynamicEqFilter.prepare (spec);
    lookaheadDelay.prepare (spec);
    lookaheadDelay.setMaximumDelayInSamples (static_cast<int> (sampleRate * 0.02));
    envelopeDb = 0.0f;
}

void MBMDynamicDSProcessor::releaseResources() {}

bool MBMDynamicDSProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void MBMDynamicDSProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const bool isBypassed = apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    if (isBypassed)
    {
        currentGainReductionDb.store (0.0f);
        return;
    }

    const float threshold = apvts.getRawParameterValue ("threshold")->load();
    const float range = apvts.getRawParameterValue ("range")->load();
    const float ratio = apvts.getRawParameterValue ("ratio")->load();
    const float freq = apvts.getRawParameterValue ("frequency")->load();
    const float q = apvts.getRawParameterValue ("bandwidth")->load();
    const float attackMs = apvts.getRawParameterValue ("attack")->load();
    const float releaseMs = apvts.getRawParameterValue ("release")->load();
    const float inputDb = apvts.getRawParameterValue ("inputGain")->load();
    const float outputDb = apvts.getRawParameterValue ("outputGain")->load();
    const float mixNorm = apvts.getRawParameterValue ("mix")->load() * 0.01f;
    const int mode = static_cast<int> (apvts.getRawParameterValue ("mode")->load());
    const int filterType = static_cast<int> (apvts.getRawParameterValue ("filterType")->load());
    const bool lookahead = apvts.getRawParameterValue ("lookahead")->load() > 0.5f;
    const bool audition = apvts.getRawParameterValue ("audition")->load() > 0.5f;

    const float inGain = juce::Decibels::decibelsToGain (inputDb);
    const float outGain = juce::Decibels::decibelsToGain (outputDb);
    buffer.applyGain (inGain);

    juce::AudioBuffer<float> dryBuffer;
    dryBuffer.makeCopyOf (buffer);

    juce::AudioBuffer<float> scBuffer;
    scBuffer.makeCopyOf (buffer);

    if (filterType == 0)
        *sidechainFilter.state = *juce::dsp::IIR::Coefficients<float>::makeBandPass (currentSampleRate, freq, q);
    else
        *sidechainFilter.state = *juce::dsp::IIR::Coefficients<float>::makeHighPass (currentSampleRate, freq, juce::jmax (0.5f, q * 0.45f));

    juce::dsp::AudioBlock<float> scBlock (scBuffer);
    sidechainFilter.process (juce::dsp::ProcessContextReplacing<float> (scBlock));

    if (audition)
    {
        buffer.makeCopyOf (scBuffer);
        buffer.applyGain (outGain * 1.35f);
        return;
    }

    lookaheadDelay.setDelay (lookahead ? static_cast<float> (currentSampleRate * 0.0025) : 0.0f);

    const float attCoeff = std::exp (-1.0f / (static_cast<float> (currentSampleRate) * (attackMs * 0.001f)));
    const float relCoeff = std::exp (-1.0f / (static_cast<float> (currentSampleRate) * (releaseMs * 0.001f)));
    const float slope = 1.0f - (1.0f / juce::jmax (1.0f, ratio));
    const float knee = 3.0f;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    for (int i = 0; i < numSamples; ++i)
    {
        float peak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            peak = juce::jmax (peak, std::abs (scBuffer.getSample (ch, i)));

        const float scDb = juce::Decibels::gainToDecibels (peak, -96.0f);
        float targetGr = 0.0f;

        if (scDb > threshold - knee * 0.5f)
        {
            if (scDb < threshold + knee * 0.5f)
            {
                const float diff = scDb - threshold + knee * 0.5f;
                targetGr = slope * ((diff * diff) / (2.0f * knee));
            }
            else
            {
                targetGr = (scDb - threshold) * slope;
            }
        }
        targetGr = juce::jlimit (0.0f, range, targetGr);

        const float coeff = (targetGr > envelopeDb) ? attCoeff : relCoeff;
        envelopeDb = targetGr + (envelopeDb - targetGr) * coeff;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            lookaheadDelay.pushSample (ch, buffer.getSample (ch, i));
            buffer.setSample (ch, i, lookaheadDelay.popSample (ch));
        }
    }

    currentGainReductionDb.store (envelopeDb);

    if (mode == 0)
    {
        const float eqGain = juce::Decibels::decibelsToGain (-envelopeDb);
        if (filterType == 0)
            *dynamicEqFilter.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter (currentSampleRate, freq, q, eqGain);
        else
            *dynamicEqFilter.state = *juce::dsp::IIR::Coefficients<float>::makeHighShelf (currentSampleRate, freq, q, eqGain);

        juce::dsp::AudioBlock<float> audioBlock (buffer);
        dynamicEqFilter.process (juce::dsp::ProcessContextReplacing<float> (audioBlock));
    }
    else
    {
        buffer.applyGain (juce::Decibels::decibelsToGain (-envelopeDb));
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* wet = buffer.getWritePointer (ch);
        const auto* dry = dryBuffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
            wet[i] = (wet[i] * mixNorm + dry[i] * (1.0f - mixNorm)) * outGain;
    }
}

juce::AudioProcessorEditor* MBMDynamicDSProcessor::createEditor()
{
    return new MBMDynamicDSEditor (*this);
}

void MBMDynamicDSProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void MBMDynamicDSProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState && xmlState->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MBMDynamicDSProcessor();
}
