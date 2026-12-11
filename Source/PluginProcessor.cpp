#include "PluginProcessor.h"
#include "PluginEditor.h"

SummitMasterProcessor::SummitMasterProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "SummitMasterState", summit::params::createLayout()),   // name from before the rename: saved projects depend on it
      reader (apvts)
{
}

void SummitMasterProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    // Load current parameter values first so smoothers start at the right place
    // (otherwise every transport start would fade in from the defaults).
    auto settings = reader.read();
    settings.offlineRender = isNonRealtime();
    engine.setSettings (settings);
    engine.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (engine.getLatency()); // FL Studio uses this for plugin delay compensation
}

void SummitMasterProcessor::reset()
{
    engine.reset();
}

bool SummitMasterProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
}

juce::AudioProcessorParameter* SummitMasterProcessor::getBypassParameter() const
{
    return apvts.getParameter (summit::params::bypass);
}

void SummitMasterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    // Reset integrated loudness whenever playback (re)starts, so each play / render
    // pass is measured on its own.
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            const bool playing = pos->getIsPlaying();
            if (playing && ! wasPlaying)
                engine.getMeters().resetIntegratedRequest.store (true);
            wasPlaying = playing;
        }
    }

    if (buffer.getNumChannels() < 2 || buffer.getNumSamples() == 0)
        return; // only stereo is supported (see isBusesLayoutSupported)

    auto settings = reader.read();
    // The equal-loudness monitor EQ must never end up in an export: FL Studio flags
    // offline rendering through the VST3 process mode, which JUCE reports here.
    settings.offlineRender = isNonRealtime();
    engine.setSettings (settings);
    engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
}

//==============================================================================
int SummitMasterProcessor::getNumPrograms()
{
    return (int) summit::params::factoryPresets().size();
}

const juce::String SummitMasterProcessor::getProgramName (int index)
{
    const auto& p = summit::params::factoryPresets();
    return juce::isPositiveAndBelow (index, (int) p.size()) ? juce::String (p[(size_t) index].name) : juce::String();
}

void SummitMasterProcessor::setCurrentProgram (int index)
{
    const auto& presets = summit::params::factoryPresets();
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return;
    currentProgram = index;

    // Reset everything to defaults except bypass and the contours-page monitor settings
    // (those describe the listening setup, not the master), then apply the preset.
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (rp->getParameterID() != summit::params::bypass
                && ! rp->getParameterID().startsWith ("elc"))
                rp->setValueNotifyingHost (rp->getDefaultValue());

    for (const auto& [id, value] : presets[(size_t) index].values)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

//==============================================================================
void SummitMasterProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    state.setProperty ("uiPage", uiPage.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void SummitMasterProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            currentProgram = (int) tree.getProperty ("program", 0);
            uiPage.store ((int) tree.getProperty ("uiPage", 0));
            apvts.replaceState (tree);
        }
    }
}

//==============================================================================
juce::AudioProcessorEditor* SummitMasterProcessor::createEditor()
{
    return new SummitMasterEditor (*this);
}

// This creates new instances of the plugin
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SummitMasterProcessor();
}
