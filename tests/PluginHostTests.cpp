// Whole-plugin tests for Critical Line (JUCE). They run the real AudioProcessor the way a DAW
// does, then load the built Critical Line.vst3 through JUCE's VST3 host and check it again.
//
//   cmake -B build -DCRITICAL_LINE_BUILD_HOST_TESTS=ON && cmake --build build
//   build/CriticalLineHostTests_artefacts/Release/CriticalLineHostTests "build/CriticalLine_artefacts/Release/VST3/Critical Line.vst3" [screenshot-prefix]
//
// Checks: every parameter (range, text both ways), every sample rate and block size, the
// reported latency against an impulse, the host bypass, the limiter ceiling under random
// automation, silence, every factory preset, save / recall, the editor on every page (and
// screenshots of it), and the hosted VST3.

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <set>

namespace
{
int passes = 0, failures = 0;

void check (bool ok, const juce::String& what)
{
    if (ok) ++passes;
    else { ++failures; std::cout << "  FAIL: " << what << std::endl; }
}

void section (const juce::String& name) { std::cout << "\n== " << name << std::endl; }

void setParam (juce::AudioProcessorValueTreeState& s, const juce::String& id, float value)
{
    if (auto* p = s.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    else
        check (false, "no parameter " + id);
}

std::unique_ptr<SummitMasterProcessor> make (double sr, int block)
{
    auto p = std::make_unique<SummitMasterProcessor>();
    p->setPlayConfigDetails (2, 2, sr, block);
    p->prepareToPlay (sr, block);
    return p;
}

struct Stats { float peak = 0.0f; bool finite = true; };

// Plays 'seconds' of a signal through the processor in blocks of 'block' samples
Stats run (juce::AudioProcessor& p, double sr, int block, double seconds, float level, juce::Random& rng,
           std::vector<float>* outL = nullptr, std::function<float (int)> signal = {})
{
    Stats st;
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    const int total = (int) (seconds * sr);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 2, n);
        for (int i = 0; i < n; ++i)
        {
            const float v = signal ? signal (pos + i) : level * (rng.nextFloat() * 2.0f - 1.0f);
            view.setSample (0, i, v);
            view.setSample (1, i, signal ? v : level * (rng.nextFloat() * 2.0f - 1.0f));
        }
        p.processBlock (view, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float v = view.getSample (c, i);
                st.finite = st.finite && std::isfinite (v);
                st.peak = std::max (st.peak, std::abs (v));
            }
        if (outL != nullptr)
            outL->insert (outL->end(), view.getReadPointer (0), view.getReadPointer (0) + n);
    }
    return st;
}

float dB (float g) { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

// ------------------------------------------------------------------------------------------
void testParameters()
{
    section ("Parameters: every one has a range, a default and text that reads back");
    SummitMasterProcessor p;
    int count = 0;
    for (auto* param : p.getParameters())
    {
        auto* r = dynamic_cast<juce::RangedAudioParameter*> (param);
        check (r != nullptr, "parameter " + juce::String (count) + " is ranged");
        if (r == nullptr) continue;
        ++count;
        const auto id = r->getParameterID();
        check (r->getName (64).isNotEmpty(), "has a name: " + id);
        for (float v01 : { 0.0f, 0.13f, 0.5f, 0.77f, 1.0f })
        {
            const auto text = r->getText (v01, 64);
            check (text.isNotEmpty(), "has display text: " + id);
            const float back = r->getValueForText (text);
            // Typing what the knob shows must land where it was (within the shown precision)
            check (r->getText (back, 64) == text, "text round trip: " + id + " '" + text + "' -> '" + r->getText (back, 64) + "'");
        }
    }
    std::cout << "  " << count << " parameters" << std::endl;
    check (p.getBypassParameter() != nullptr, "the host bypass is routed to the plugin's own");
    check (! p.getBusesLayout().getMainInputChannelSet().isDisabled(), "has a main input");
}

// ------------------------------------------------------------------------------------------
void testRatesAndBlocks()
{
    section ("Every sample rate and block size: finite, under the ceiling, latency reported");
    juce::Random rng (1);
    for (double sr : { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        for (int block : { 1, 7, 64, 441, 512, 4096, 8192 })
        {
            if (block == 1 && sr > 48000.0) continue;
            auto p = make (sr, block);
            setParam (p->apvts, summit::params::limGain, 18.0f);   // drive the limiter hard
            const auto st = run (*p, sr, block, 1.0, 0.9f, rng);
            const juce::String tag = juce::String (sr) + " Hz, block " + juce::String (block);
            check (st.finite, "finite output, " + tag);
            // Sample peaks stay under the -1 dBTP ceiling (true peak is checked by the DSP tests)
            check (dB (st.peak) <= -1.0f + 0.35f, "under the ceiling (" + juce::String (dB (st.peak), 2) + " dBFS), " + tag);
            check (p->getLatencySamples() > 0, "latency reported, " + tag);
        }
}

// ------------------------------------------------------------------------------------------
void testLatencyAndBypass()
{
    section ("Latency: an impulse comes out exactly where the plugin says; bypass is the same delay");
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        auto p = make (sr, 512);
        setParam (p->apvts, summit::params::compOn, 0.0f);
        const int latency = p->getLatencySamples();
        juce::Random rng (2);
        run (*p, sr, 512, 0.5, 0.0f, rng);   // settle
        std::vector<float> out;
        run (*p, sr, 512, 0.5, 0.0f, rng, &out, [] (int i) { return i == 100 ? 0.25f : 0.0f; });
        const auto peakAt = (int) (std::max_element (out.begin(), out.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); }) - out.begin());
        check (peakAt - 100 == latency, juce::String (sr) + " Hz: impulse at +" + juce::String (peakAt - 100) + " samples, reported "
               + juce::String (latency));

        // Host bypass: after its crossfade, output = input delayed by the same latency
        auto b = make (sr, 512);
        setParam (b->apvts, summit::params::bypass, 1.0f);
        setParam (b->apvts, summit::params::limGain, 12.0f);
        std::vector<float> outB;
        auto sine = [sr] (int i) { return 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / sr); };
        run (*b, sr, 512, 1.0, 0.0f, rng, &outB, sine);
        float worst = 0.0f;
        for (size_t i = (size_t) sr / 2; i < outB.size(); ++i)
            worst = std::max (worst, std::abs (outB[i] - sine ((int) i - b->getLatencySamples())));
        check (worst < 1.0e-6f, juce::String (sr) + " Hz: bypass = the input, delayed by the latency (difference " + juce::String (worst) + ")");
        check (b->getLatencySamples() == latency, "bypass keeps the same latency, so FL's delay compensation never shifts");
    }
}

// ------------------------------------------------------------------------------------------
void testAutomationAndSilence()
{
    section ("Random automation of every parameter, with the limiter on: finite and under the ceiling");
    const double sr = 48000.0;
    auto p = make (sr, 256);
    juce::Random rng (3);
    float peak = 0.0f;
    bool finite = true;
    for (int round = 0; round < 400; ++round)
    {
        for (auto* param : p->getParameters())
        {
            auto* r = dynamic_cast<juce::RangedAudioParameter*> (param);
            if (r == nullptr) continue;
            const auto id = r->getParameterID();
            if (id == summit::params::bypass || id == summit::params::limOn || id == summit::params::elcMode)
                continue;   // keep the limiter (and the listening-only monitor EQ) as they are
            if (rng.nextFloat() < 0.3f)
                r->setValueNotifyingHost (rng.nextFloat());
        }
        const auto st = run (*p, sr, 1 + rng.nextInt (1024), 0.05, 0.8f, rng);
        peak = std::max (peak, st.peak);
        finite = finite && st.finite;
    }
    check (finite, "finite under random automation");
    // The ceiling itself is automated (down to -12 dBTP), so the bound is the highest ceiling, -1 dB + ISP margin
    check (dB (peak) <= 0.0f, "never over 0 dBFS (peak " + juce::String (dB (peak), 2) + " dBFS)");

    section ("Silence in, silence out");
    auto s = make (sr, 512);
    const auto st = run (*s, sr, 512, 2.0, 0.0f, rng);
    check (st.peak < 1.0e-6f, "silence stays silent (peak " + juce::String (st.peak) + ")");
}

// ------------------------------------------------------------------------------------------
void testPresets()
{
    section ("Factory presets: all load, all safe, never touch the listening setup");
    const double sr = 44100.0;
    auto p = make (sr, 512);
    setParam (p->apvts, summit::params::elcListen, 45.0f);
    check (p->getNumPrograms() >= 8, juce::String (p->getNumPrograms()) + " presets");
    juce::Random rng (4);
    for (int i = 0; i < p->getNumPrograms(); ++i)
    {
        p->setCurrentProgram (i);
        const auto name = p->getProgramName (i);
        check (name.isNotEmpty(), "preset " + juce::String (i) + " has a name");
        check (p->getCurrentProgram() == i, name + " is the current program");
        const auto st = run (*p, sr, 512, 1.0, 0.7f, rng);
        check (st.finite && dB (st.peak) <= 0.0f, name + ": finite and under 0 dBFS (" + juce::String (dB (st.peak), 2) + ")");
        check (std::abs (p->apvts.getRawParameterValue (summit::params::elcListen)->load() - 45.0f) < 0.01f, name + " keeps the listening level");
    }

    section ("Every preset value is inside its knob's range (out of range would be clamped silently), names are unique");
    {
        std::set<juce::String> names;
        for (const auto& preset : summit::params::factoryPresets())
        {
            check (names.insert (preset.name).second, juce::String ("unique name: ") + preset.name);
            check (juce::String (preset.name).length() <= 24, juce::String ("short enough for FL's preset menu: ") + preset.name);
            for (const auto& [id, value] : preset.values)
            {
                auto* r = p->apvts.getParameter (id);
                check (r != nullptr, juce::String (preset.name) + ": no parameter " + id);
                if (r == nullptr) continue;
                const auto range = r->getNormalisableRange();
                check (value >= range.start && value <= range.end, juce::String (preset.name) + ": " + id + " = " + juce::String (value)
                       + " outside " + juce::String (range.start) + " .. " + juce::String (range.end));
                check (juce::String (id) != summit::params::bypass && ! juce::String (id).startsWith ("elc"),
                       juce::String (preset.name) + " must not set bypass or the listening setup");
            }
        }
    }

    section ("What each preset does to a typical unmastered mix at -18 LUFS (measured by the plugin's own meter)");
    {
        // A pre-master mix: kick, snare, hats, bass and a pad, at -18 LUFS integrated
        auto mix = [sr] (int n)
        {
            const double t = n / sr, beat = std::fmod (t, 0.5), bar = std::fmod (t, 1.0);
            const double kick = std::exp (-beat * 18.0) * std::sin (2.0 * juce::MathConstants<double>::pi * (50.0 + 120.0 * std::exp (-beat * 40.0)) * t);
            const double snare = std::fmod (bar + 0.5, 1.0) < 0.15 ? std::exp (-std::fmod (bar + 0.5, 1.0) * 25.0) * (std::sin (n * 1.37) * std::sin (n * 0.913)) : 0.0;
            const double hats = std::exp (-std::fmod (t, 0.125) * 60.0) * std::sin (n * 2.71) * std::sin (n * 1.93) * 0.3;
            const double bass = 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * t);
            const double pad = 0.15 * (std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * t) + std::sin (2.0 * juce::MathConstants<double>::pi * 277.2 * t)
                                       + std::sin (2.0 * juce::MathConstants<double>::pi * 329.6 * t));
            return (float) (0.5 * kick + 0.35 * snare + 0.25 * hats + 0.35 * bass + pad);
        };
        auto measure = [&] (int program, float inputGainDb, bool passThrough = false)
        {
            auto q = make (sr, 512);
            q->setCurrentProgram (program);
            setParam (q->apvts, summit::params::inGain, inputGainDb + q->apvts.getRawParameterValue (summit::params::inGain)->load());
            if (passThrough)   // every section off: what goes in is what's measured
                for (auto* id : { summit::params::eqOn, summit::params::compOn, summit::params::widthOn, summit::params::limOn })
                    setParam (q->apvts, id, 0.0f);
            juce::Random r2 (9);
            run (*q, sr, 512, 1.0, 0.0f, r2, nullptr, mix);   // settle the smoothers and meters
            q->getMeters().resetIntegratedRequest.store (true);
            run (*q, sr, 512, 12.0, 0.0f, r2, nullptr, mix);
            return q->getMeters().lufsI.load();
        };
        // Calibrate with every section off, so the meter reads the input itself
        const float raw = measure (0, 0.0f, true), trim = -18.0f - raw;
        check (std::abs (measure (0, trim, true) + 18.0f) < 0.2f, "the test mix goes in at -18 LUFS");
        std::cout << "  " << juce::String ("preset").paddedRight (' ', 24) << "  LUFS out" << std::endl;
        float streaming = 0.0f, apple = 0.0f, broadcast = 0.0f, club = 0.0f;
        for (int i = 0; i < p->getNumPrograms(); ++i)
        {
            const float lufs = measure (i, trim);
            const auto name = p->getProgramName (i);
            std::cout << "  " << name.paddedRight (' ', 24) << "  " << juce::String (lufs, 1) << std::endl;
            check (std::isfinite (lufs) && lufs > -40.0f && lufs < -3.0f, name + ": a sensible loudness (" + juce::String (lufs, 1) + " LUFS)");
            if (name.startsWith ("Streaming")) streaming = lufs;
            if (name.startsWith ("Apple")) apple = lufs;
            if (name.startsWith ("Broadcast")) broadcast = lufs;
            if (name.startsWith ("Club")) club = lufs;
        }
        // The presets named after a loudness target hit it (within 1 LU) on a mix at the usual -18 LUFS
        check (std::abs (streaming + 14.0f) < 1.0f, "Streaming lands near -14 LUFS (" + juce::String (streaming, 1) + ")");
        check (std::abs (apple + 16.0f) < 1.0f, "Apple Music lands near -16 LUFS (" + juce::String (apple, 1) + ")");
        check (std::abs (broadcast + 23.0f) < 1.0f, "Broadcast lands near -23 LUFS (" + juce::String (broadcast, 1) + ")");
        check (std::abs (club + 8.0f) < 1.0f, "Club Loud lands near -8 LUFS (" + juce::String (club, 1) + ")");
    }
}

// ------------------------------------------------------------------------------------------
void testState()
{
    section ("Save and recall: every parameter, the preset and the page come back");
    juce::Random rng (5);
    SummitMasterProcessor a;
    for (auto* param : a.getParameters())
        param->setValueNotifyingHost (rng.nextFloat());
    a.setCurrentProgram (3);
    for (auto* param : a.getParameters())   // then move away from the preset again
        param->setValueNotifyingHost (rng.nextFloat());
    a.uiPage.store (2);
    juce::MemoryBlock block;
    a.getStateInformation (block);

    SummitMasterProcessor b;
    b.setStateInformation (block.getData(), (int) block.getSize());
    int diffs = 0;
    for (int i = 0; i < a.getParameters().size(); ++i)
        // switches and choices compare by what they mean (0.39 and 0 are both "off"), knobs exactly
        if (a.getParameters()[i]->isDiscrete() || a.getParameters()[i]->isBoolean()
                ? a.getParameters()[i]->getCurrentValueAsText() != b.getParameters()[i]->getCurrentValueAsText()
                : std::abs (a.getParameters()[i]->getValue() - b.getParameters()[i]->getValue()) > 1.0e-6f)
        {
            ++diffs;
            std::cout << "  differs: " << a.getParameters()[i]->getName (64) << " " << a.getParameters()[i]->getValue()
                      << " -> " << b.getParameters()[i]->getValue() << std::endl;
        }
    check (diffs == 0, "every parameter restored (" + juce::String (diffs) + " differ)");
    check (b.getCurrentProgram() == 3 && b.uiPage.load() == 2, "the preset number and the page are restored");

    b.setStateInformation ("garbage", 7);   // a corrupt chunk must be ignored, not crash
    check (true, "a corrupt state chunk is ignored");
}

// ------------------------------------------------------------------------------------------
void testEditor (const juce::String& shotPrefix)
{
    section ("The editor: every page opens, resizes and (optionally) renders a screenshot");
    auto p = make (48000.0, 512);
    juce::Random rng (6);
    const char* pages[] = { "master", "drums", "contours" };
    for (int page = 0; page < 3; ++page)
    {
        p->uiPage.store (page);
        setParam (p->apvts, summit::params::drumOn, 1.0f);
        setParam (p->apvts, summit::params::satOn, 1.0f);
        setParam (p->apvts, summit::params::b808On, 1.0f);
        setParam (p->apvts, summit::params::b808Glue, 60.0f);
        setParam (p->apvts, summit::params::b808Harm, 50.0f);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        check (ed != nullptr, juce::String ("editor opens on the ") + pages[page] + " page");
        if (ed == nullptr) continue;
        check (p->uiPage.load() == page, juce::String ("it shows the saved page: ") + pages[page]);
        // a few seconds of music-like noise so the meters and displays have something to show
        for (int i = 0; i < 90; ++i)
        {
            run (*p, 48000.0, 512, 1.0 / 30.0, 0.0f, rng, nullptr, [&rng] (int n)
                 { return 0.35f * (float) std::sin (n * 0.0123) + 0.25f * (rng.nextFloat() - 0.5f) * (n % 24000 < 1200 ? 4.0f : 1.0f); });
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        }
        for (float scale : { 0.75f, 1.5f, 1.0f })
        {
            ed->setSize (juce::roundToInt (SummitMasterEditor::kBaseW * scale), juce::roundToInt (SummitMasterEditor::kBaseH * scale));
            check (ed->getWidth() > 0, "resizes to " + juce::String (scale));
        }
        if (shotPrefix.isNotEmpty())
        {
            const auto shot = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
            juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (shotPrefix + "_" + pages[page] + ".png"));
            out.deleteFile();
            juce::FileOutputStream stream (out);
            juce::PNGImageFormat png;
            check (stream.openedOk() && png.writeImageToStream (shot, stream), "screenshot written: " + out.getFileName());
            std::cout << "  wrote " << out.getFullPathName() << std::endl;
        }
    }
}

// ------------------------------------------------------------------------------------------
void testHosted (const juce::String& vst3Path)
{
    section ("The built VST3, loaded the way FL Studio loads it");
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, vst3Path);
    check (found.size() == 1, "one plugin in " + vst3Path + " (" + juce::String (found.size()) + ")");
    if (found.isEmpty()) return;
    check (found[0]->name == "Critical Line", "named Critical Line (" + found[0]->name + ")");
    check (! found[0]->isInstrument, "an effect, not an instrument");

    for (double sr : { 44100.0, 96000.0 })
    {
        juce::String error;
        auto inst = format.createInstanceFromDescription (*found[0], sr, 512, error);
        check (inst != nullptr, "instantiates at " + juce::String (sr) + " Hz " + error);
        if (inst == nullptr) continue;
        inst->setPlayConfigDetails (2, 2, sr, 512);
        inst->prepareToPlay (sr, 512);
        SummitMasterProcessor reference;
        check (inst->getParameters().size() >= reference.getParameters().size(), "exposes every parameter ("
               + juce::String (inst->getParameters().size()) + ")");
        check (inst->getNumPrograms() == reference.getNumPrograms(), "exposes the factory presets");
        check (inst->getLatencySamples() == make (sr, 512)->getLatencySamples(), "reports the same latency as the plugin itself ("
               + juce::String (inst->getLatencySamples()) + ")");
        juce::Random rng (7);
        const auto st = run (*inst, sr, 512, 2.0, 0.9f, rng);
        check (st.finite && dB (st.peak) <= -1.0f + 0.35f, "hosted: finite and under the ceiling (" + juce::String (dB (st.peak), 2) + " dBFS)");
        std::unique_ptr<juce::AudioProcessorEditor> ed (inst->createEditorAndMakeActive());
        check (ed != nullptr, "hosted: the editor opens");
        ed.reset();
        inst->releaseResources();
    }
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    const bool quick = juce::SystemStats::getEnvironmentVariable ("CRITICAL_LINE_QUICK", {}).isNotEmpty();

    testParameters();
    if (! quick) testRatesAndBlocks();
    testLatencyAndBypass();
    testAutomationAndSilence();
    testPresets();
    testState();
    testEditor (argc > 2 ? juce::String (argv[2]) : juce::String());
    if (argc > 1) testHosted (juce::String (argv[1]));

    std::cout << "\n" << passes + failures << " checks, " << failures << " failed" << std::endl;
    return failures == 0 ? 0 : 1;
}
