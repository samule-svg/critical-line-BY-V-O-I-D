// Critical Line - parameter IDs, layout, factory presets
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/MasteringEngine.h"

namespace summit::params
{
// IDs are part of saved projects: never rename them.
#define SUMMIT_PARAM(name) inline constexpr const char* name = #name;
SUMMIT_PARAM (inGain)
SUMMIT_PARAM (eqOn)  SUMMIT_PARAM (lowCut) SUMMIT_PARAM (lsFreq) SUMMIT_PARAM (lsGain)
SUMMIT_PARAM (midFreq) SUMMIT_PARAM (midGain) SUMMIT_PARAM (midQ) SUMMIT_PARAM (hsFreq) SUMMIT_PARAM (hsGain)
SUMMIT_PARAM (compOn) SUMMIT_PARAM (compThr) SUMMIT_PARAM (compRatio) SUMMIT_PARAM (compAtt) SUMMIT_PARAM (compRel)
SUMMIT_PARAM (compKnee) SUMMIT_PARAM (compMakeup) SUMMIT_PARAM (compMix) SUMMIT_PARAM (compScHpf)
SUMMIT_PARAM (satOn) SUMMIT_PARAM (satDrive) SUMMIT_PARAM (satMix)
SUMMIT_PARAM (widthOn) SUMMIT_PARAM (width) SUMMIT_PARAM (monoBass)
SUMMIT_PARAM (limOn) SUMMIT_PARAM (limGain) SUMMIT_PARAM (limCeiling) SUMMIT_PARAM (limRelease)
SUMMIT_PARAM (outGain) SUMMIT_PARAM (bypass)
// drums page
SUMMIT_PARAM (drumOn) SUMMIT_PARAM (xoverLow) SUMMIT_PARAM (xoverHigh)
SUMMIT_PARAM (kickAtk) SUMMIT_PARAM (kickSus) SUMMIT_PARAM (kickGain) SUMMIT_PARAM (kickSolo)
SUMMIT_PARAM (snrAtk) SUMMIT_PARAM (snrSus) SUMMIT_PARAM (snrGain) SUMMIT_PARAM (snrSolo)
SUMMIT_PARAM (hatAtk) SUMMIT_PARAM (hatSus) SUMMIT_PARAM (hatGain) SUMMIT_PARAM (hatSolo)
SUMMIT_PARAM (punchOn) SUMMIT_PARAM (punchThr) SUMMIT_PARAM (punchAtk) SUMMIT_PARAM (punchRel) SUMMIT_PARAM (punchMix)
SUMMIT_PARAM (clipOn) SUMMIT_PARAM (clipDrive) SUMMIT_PARAM (clipSoft)
SUMMIT_PARAM (b808On) SUMMIT_PARAM (b808Freq) SUMMIT_PARAM (b808Mono) SUMMIT_PARAM (b808Glue)
SUMMIT_PARAM (b808Harm) SUMMIT_PARAM (b808Char) SUMMIT_PARAM (b808Gain)
// contours page
SUMMIT_PARAM (elcMode) SUMMIT_PARAM (elcListen) SUMMIT_PARAM (elcRef) SUMMIT_PARAM (elcCal)
#undef SUMMIT_PARAM

inline juce::NormalisableRange<float> skewed (float lo, float hi, float centre, float step = 0.0f)
{
    juce::NormalisableRange<float> r (lo, hi, step);
    r.setSkewForCentre (centre);
    return r;
}

inline juce::String fmt (float v, int decimals, const juce::String& unit)
{
    // juce::String (v, 0) means "as many decimals as needed", not none: round explicitly
    const auto number = decimals <= 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals);
    return number + (unit.isEmpty() ? "" : " " + unit);
}

inline juce::String fmtHz (float v)
{
    return v >= 999.5f ? juce::String (v / 1000.0f, v >= 9995.0f ? 1 : 2) + " kHz"   // 999.7 reads "1.00 kHz", not "1000 Hz"
                        : juce::String (juce::roundToInt (v)) + " Hz";
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&] (const char* id, const String& name, NormalisableRange<float> range, float def,
                         std::function<String (float, int)> toText, const String& label = {},
                         std::function<float (const String&)> customFromText = {})
    {
        // Typed values: accept what the knob shows ("4.11 kHz", "Off", "-1.00 dBTP", "+40 %")
        auto fromText = [lowest = range.start] (const String& text)
        {
            const auto t = text.trim().toLowerCase();
            if (t.startsWith ("off"))
                return lowest;
            float v = t.retainCharacters ("0123456789.-+").getFloatValue();
            if (t.containsChar ('k'))   // kHz
                v *= 1000.0f;
            return v;
        };
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                        AudioParameterFloatAttributes().withLabel (label).withStringFromValueFunction (std::move (toText))
                                                       .withValueFromStringFunction (customFromText ? customFromText : fromText)));
    };
    auto addBool = [&] (const char* id, const String& name, bool def)
    {
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };
    auto dB  = [] (float v, int) { return fmt (v, 1, "dB"); };
    auto ms  = [] (float v, int) { return v < 10.0f ? fmt (v, 1, "ms") : fmt (v, 0, "ms"); };
    auto pct = [] (float v, int) { return fmt (v, 0, "%"); };
    auto hz  = [] (float v, int) { return fmtHz (v); };
    auto hzOff = [] (float v, int) { return v <= 20.0f ? String ("Off") : fmtHz (v); };

    addFloat (inGain, "Input Gain", { -24.0f, 24.0f, 0.01f }, 0.0f, dB, "dB");

    addBool  (eqOn, "EQ On", true);
    addFloat (lowCut,  "Low Cut",         skewed (20.0f, 300.0f, 60.0f), 20.0f, hzOff, "Hz");
    addFloat (lsFreq,  "Low Shelf Freq",  skewed (20.0f, 500.0f, 100.0f), 100.0f, hz, "Hz");
    addFloat (lsGain,  "Low Shelf Gain",  { -12.0f, 12.0f, 0.01f }, 0.0f, dB, "dB");
    addFloat (midFreq, "Mid Freq",        skewed (100.0f, 10000.0f, 1000.0f), 1000.0f, hz, "Hz");
    addFloat (midGain, "Mid Gain",        { -12.0f, 12.0f, 0.01f }, 0.0f, dB, "dB");
    addFloat (midQ,    "Mid Q",           skewed (0.1f, 10.0f, 1.0f), 0.7f, [] (float v, int) { return String (v, 2); });
    addFloat (hsFreq,  "High Shelf Freq", skewed (1000.0f, 20000.0f, 6000.0f), 10000.0f, hz, "Hz");
    addFloat (hsGain,  "High Shelf Gain", { -12.0f, 12.0f, 0.01f }, 0.0f, dB, "dB");

    addBool  (compOn, "Comp On", true);
    addFloat (compThr,    "Comp Threshold", { -60.0f, 0.0f, 0.01f }, -18.0f, dB, "dB");
    addFloat (compRatio,  "Comp Ratio",     skewed (1.0f, 20.0f, 4.0f), 2.0f, [] (float v, int) { return String (v, 1) + ":1"; });
    addFloat (compAtt,    "Comp Attack",    skewed (0.1f, 100.0f, 10.0f), 30.0f, ms, "ms");
    addFloat (compRel,    "Comp Release",   skewed (10.0f, 2000.0f, 200.0f), 200.0f, ms, "ms");
    addFloat (compKnee,   "Comp Knee",      { 0.0f, 12.0f, 0.01f }, 6.0f, dB, "dB");
    addFloat (compMakeup, "Comp Makeup",    { 0.0f, 24.0f, 0.01f }, 0.0f, dB, "dB");
    addFloat (compMix,    "Comp Mix",       { 0.0f, 100.0f, 0.1f }, 100.0f, pct, "%");
    addFloat (compScHpf,  "Comp SC HPF",    skewed (20.0f, 300.0f, 80.0f), 90.0f, hzOff, "Hz");

    addBool  (satOn, "Saturation On", false);
    addFloat (satDrive, "Sat Drive", { 0.0f, 18.0f, 0.01f }, 3.0f, dB, "dB");
    addFloat (satMix,   "Sat Mix",   { 0.0f, 100.0f, 0.1f }, 100.0f, pct, "%");

    addBool  (widthOn, "Stereo On", true);
    addFloat (width,    "Width",     { 0.0f, 200.0f, 0.1f }, 100.0f, pct, "%");
    addFloat (monoBass, "Mono Bass", skewed (20.0f, 500.0f, 120.0f), 20.0f, hzOff, "Hz");

    addBool  (limOn, "Limiter On", true);
    addFloat (limGain,    "Limiter Gain",    { 0.0f, 24.0f, 0.01f }, 0.0f, dB, "dB");
    addFloat (limCeiling, "Limiter Ceiling", { -12.0f, 0.0f, 0.01f }, -1.0f, [] (float v, int) { return fmt (v, 2, "dBTP"); }, "dBTP");
    addFloat (limRelease, "Limiter Release", skewed (1.0f, 1000.0f, 100.0f), 100.0f, ms, "ms");

    addFloat (outGain, "Output Trim", { -12.0f, 0.0f, 0.01f }, 0.0f, dB, "dB");
    addBool  (bypass, "Bypass", false);

    // ---- drums page
    auto signedPct = [] (float v, int) { return (v > 0.05f ? "+" : "") + fmt (v, 0, "%"); };
    addBool  (drumOn, "Drum Bands On", false);
    addFloat (xoverLow,  "Kick/Snare Split", skewed (40.0f, 400.0f, 120.0f), 150.0f, hz, "Hz");
    addFloat (xoverHigh, "Snare/Hats Split", skewed (1000.0f, 12000.0f, 4000.0f), 5000.0f, hz, "Hz");
    struct BandIds { const char *atk, *sus, *gain, *solo; const char* name; };
    for (const auto& b : { BandIds { kickAtk, kickSus, kickGain, kickSolo, "Kick" },
                           BandIds { snrAtk, snrSus, snrGain, snrSolo, "Snare" },
                           BandIds { hatAtk, hatSus, hatGain, hatSolo, "Hats" } })
    {
        addFloat (b.atk,  String (b.name) + " Attack",  { -100.0f, 100.0f, 0.1f }, 0.0f, signedPct, "%");
        addFloat (b.sus,  String (b.name) + " Sustain", { -100.0f, 100.0f, 0.1f }, 0.0f, signedPct, "%");
        addFloat (b.gain, String (b.name) + " Gain",    { -12.0f, 12.0f, 0.01f }, 0.0f, dB, "dB");
        addBool  (b.solo, String (b.name) + " Solo", false);
    }
    addBool  (punchOn, "Punch On", false);
    addFloat (punchThr, "Punch Threshold", { -40.0f, 0.0f, 0.01f }, -20.0f, dB, "dB");
    addFloat (punchAtk, "Punch Attack",    skewed (0.1f, 50.0f, 5.0f), 10.0f, ms, "ms");
    addFloat (punchRel, "Punch Release",   skewed (20.0f, 500.0f, 100.0f), 100.0f, ms, "ms");
    addFloat (punchMix, "Punch Mix",       { 0.0f, 100.0f, 0.1f }, 30.0f, pct, "%");
    addBool  (clipOn, "Clip On", false);
    addFloat (clipDrive, "Clip Drive",    { 0.0f, 12.0f, 0.01f }, 3.0f, dB, "dB");
    addFloat (clipSoft,  "Clip Softness", { 0.0f, 100.0f, 0.1f }, 50.0f, pct, "%");
    // 808: the sub band of the mix (see dsp/Bass808.h)
    addBool  (b808On,   "808 On", false);
    addFloat (b808Freq, "808 Freq",      skewed (40.0f, 200.0f, 100.0f), 100.0f, hz, "Hz");
    addFloat (b808Mono, "808 Mono",      { 0.0f, 100.0f, 0.1f }, 100.0f, pct, "%");
    addFloat (b808Glue, "808 Glue",      { 0.0f, 100.0f, 0.1f }, 0.0f, pct, "%");
    addFloat (b808Harm, "808 Harmonics", { 0.0f, 100.0f, 0.1f }, 0.0f, pct, "%");
    addFloat (b808Char, "808 Character", { 0.0f, 100.0f, 0.1f }, 30.0f,
              [] (float v, int) { return v < 1.0f ? String ("2nd") : v > 99.0f ? String ("3rd") : fmt (v, 0, "%"); }, "%",
              [] (const String& t)   // the ends read "2nd" and "3rd": typing those means 0 % and 100 %
              {
                  const auto l = t.trim().toLowerCase();
                  return l.startsWith ("2nd") ? 0.0f : l.startsWith ("3rd") ? 100.0f : l.retainCharacters ("0123456789.").getFloatValue();
              });
    addFloat (b808Gain, "808 Gain",      { -12.0f, 12.0f, 0.01f }, 0.0f, dB, "dB");

    // ---- contours page (monitor-only EQ: never active while the host renders)
    auto phonTxt = [] (float v, int) { return fmt (v, 0, "phon"); };
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { elcMode, 1 }, "Monitor EQ Mode",
                                                        StringArray { "Off", "Compensate", "Simulate" }, 0));
    addFloat (elcListen, "Listening Level",   { 20.0f, 100.0f, 0.1f }, 60.0f, phonTxt, "phon");
    addFloat (elcRef,    "Reference Level",   { 40.0f, 100.0f, 0.1f }, 83.0f, phonTxt, "phon");
    addFloat (elcCal,    "SPL at 0 dBFS",     { 80.0f, 130.0f, 0.1f }, 103.0f, [] (float v, int) { return fmt (v, 1, "dB SPL"); }, "dB SPL");
    return layout;
}

// Reads the current parameter values into engine settings (audio thread safe: atomic loads only).
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState& s) : apvts (s)
    {
        pIn = get (inGain);
        pEqOn = get (eqOn); pLowCut = get (lowCut); pLsF = get (lsFreq); pLsG = get (lsGain);
        pMidF = get (midFreq); pMidG = get (midGain); pMidQ = get (midQ); pHsF = get (hsFreq); pHsG = get (hsGain);
        pCompOn = get (compOn); pThr = get (compThr); pRatio = get (compRatio); pAtt = get (compAtt); pRel = get (compRel);
        pKnee = get (compKnee); pMakeup = get (compMakeup); pCMix = get (compMix); pSc = get (compScHpf);
        pSatOn = get (satOn); pDrive = get (satDrive); pSMix = get (satMix);
        pWOn = get (widthOn); pWidth = get (width); pMono = get (monoBass);
        pLimOn = get (limOn); pLimG = get (limGain); pCeil = get (limCeiling); pLimRel = get (limRelease);
        pOut = get (outGain); pBypass = get (bypass);
        pDrumOn = get (drumOn); pXLow = get (xoverLow); pXHigh = get (xoverHigh);
        const char* bandIds[3][4] = { { kickAtk, kickSus, kickGain, kickSolo }, { snrAtk, snrSus, snrGain, snrSolo }, { hatAtk, hatSus, hatGain, hatSolo } };
        for (int b = 0; b < 3; ++b)
            for (int k = 0; k < 4; ++k)
                pBand[b][k] = get (bandIds[b][k]);
        pPunchOn = get (punchOn); pPThr = get (punchThr); pPAtk = get (punchAtk); pPRel = get (punchRel); pPMix = get (punchMix);
        pClipOn = get (clipOn); pClipDrive = get (clipDrive); pClipSoft = get (clipSoft);
        p808On = get (b808On); p808Freq = get (b808Freq); p808Mono = get (b808Mono); p808Glue = get (b808Glue);
        p808Harm = get (b808Harm); p808Char = get (b808Char); p808Gain = get (b808Gain);
        pElcMode = get (elcMode); pElcListen = get (elcListen); pElcRef = get (elcRef);
    }

    EngineSettings read() const noexcept
    {
        auto v = [] (const std::atomic<float>* a) { return a->load (std::memory_order_relaxed); };
        auto b = [&] (const std::atomic<float>* a) { return v (a) >= 0.5f; };
        EngineSettings s;
        s.inputGainDb = v (pIn);
        s.eqOn = b (pEqOn);
        s.eq.lowCutHz = v (pLowCut); s.eq.lowShelfHz = v (pLsF); s.eq.lowShelfDb = v (pLsG);
        s.eq.midHz = v (pMidF); s.eq.midDb = v (pMidG); s.eq.midQ = v (pMidQ);
        s.eq.highShelfHz = v (pHsF); s.eq.highShelfDb = v (pHsG);
        s.compOn = b (pCompOn);
        s.comp.thresholdDb = v (pThr); s.comp.ratio = v (pRatio); s.comp.attackMs = v (pAtt); s.comp.releaseMs = v (pRel);
        s.comp.kneeDb = v (pKnee); s.comp.makeupDb = v (pMakeup); s.comp.mix = v (pCMix) * 0.01f; s.comp.scHpfHz = v (pSc);
        s.sat.enabled = b (pSatOn); s.sat.driveDb = v (pDrive); s.sat.mix = v (pSMix) * 0.01f;
        s.widthOn = b (pWOn); s.width.width = v (pWidth) * 0.01f; s.width.monoBassHz = v (pMono);
        s.limiterOn = b (pLimOn);
        s.limiter.inputGainDb = v (pLimG); s.limiter.ceilingDb = v (pCeil); s.limiter.releaseMs = v (pLimRel);
        s.outputGainDb = v (pOut);
        s.bypass = b (pBypass);
        s.drumsOn = b (pDrumOn);
        s.drums.xLowHz = v (pXLow); s.drums.xHighHz = v (pXHigh);
        for (int i = 0; i < 3; ++i)
        {
            s.drums.band[i].attack  = v (pBand[i][0]) * 0.01f;
            s.drums.band[i].sustain = v (pBand[i][1]) * 0.01f;
            s.drums.band[i].gainDb  = v (pBand[i][2]);
            s.drums.band[i].solo    = b (pBand[i][3]);
        }
        s.punchOn = b (pPunchOn);
        s.punch.thresholdDb = v (pPThr); s.punch.attackMs = v (pPAtk); s.punch.releaseMs = v (pPRel); s.punch.mix = v (pPMix) * 0.01f;
        s.clip.enabled = b (pClipOn); s.clip.driveDb = v (pClipDrive); s.clip.softness = v (pClipSoft) * 0.01f;
        s.bass808On = b (p808On);
        s.bass808.freqHz = v (p808Freq); s.bass808.mono = v (p808Mono) * 0.01f; s.bass808.glue = v (p808Glue) * 0.01f;
        s.bass808.harmonics = v (p808Harm) * 0.01f; s.bass808.character = v (p808Char) * 0.01f; s.bass808.gainDb = v (p808Gain);
        s.monitorEq.mode = juce::jlimit (0, 2, juce::roundToInt (v (pElcMode)));
        s.monitorEq.listenPhon = v (pElcListen);
        s.monitorEq.refPhon = v (pElcRef);
        return s;
    }

private:
    std::atomic<float>* get (const char* id)
    {
        auto* p = apvts.getRawParameterValue (id);
        jassert (p != nullptr); // unknown parameter id
        return p;
    }

    juce::AudioProcessorValueTreeState& apvts;
    std::atomic<float> *pIn, *pEqOn, *pLowCut, *pLsF, *pLsG, *pMidF, *pMidG, *pMidQ, *pHsF, *pHsG,
                       *pCompOn, *pThr, *pRatio, *pAtt, *pRel, *pKnee, *pMakeup, *pCMix, *pSc,
                       *pSatOn, *pDrive, *pSMix, *pWOn, *pWidth, *pMono,
                       *pLimOn, *pLimG, *pCeil, *pLimRel, *pOut, *pBypass,
                       *pDrumOn, *pXLow, *pXHigh, *pPunchOn, *pPThr, *pPAtk, *pPRel, *pPMix, *pClipOn, *pClipDrive, *pClipSoft,
                       *p808On, *p808Freq, *p808Mono, *p808Glue, *p808Harm, *p808Char, *p808Gain,
                       *pElcMode, *pElcListen, *pElcRef;
    std::atomic<float>* pBand[3][4] {};
};

//==============================================================================
struct Preset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values; // anything not listed = default
};

inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> presets {
        { "Init (transparent)", {} },
        { "Gentle Glue",        { { compThr, -20.0f }, { compRatio, 1.5f }, { compAtt, 30.0f }, { compRel, 300.0f },
                                  { compMakeup, 1.0f }, { limGain, 2.0f }, { limCeiling, -1.0f } } },
        { "Streaming (-14 LUFS)", { { compThr, -18.0f }, { compRatio, 2.0f }, { compMakeup, 1.5f }, { lowCut, 25.0f },
                                    { limGain, 3.0f }, { limCeiling, -1.0f }, { limRelease, 120.0f } } },
        { "Loud Modern",        { { lowCut, 30.0f }, { lsGain, 1.0f }, { hsGain, 1.5f }, { hsFreq, 12000.0f },
                                  { compThr, -22.0f }, { compRatio, 3.0f }, { compAtt, 10.0f }, { compRel, 120.0f }, { compMakeup, 3.0f },
                                  { satOn, 1.0f }, { satDrive, 4.0f }, { satMix, 60.0f },
                                  { width, 115.0f }, { monoBass, 120.0f },
                                  { limGain, 8.0f }, { limCeiling, -0.8f }, { limRelease, 60.0f } } },
        { "Warm Tape",          { { lsGain, 1.5f }, { lsFreq, 90.0f }, { hsGain, -1.0f }, { hsFreq, 14000.0f },
                                  { compThr, -16.0f }, { compRatio, 2.0f }, { compAtt, 40.0f }, { compRel, 400.0f },
                                  { satOn, 1.0f }, { satDrive, 8.0f }, { satMix, 80.0f },
                                  { limGain, 3.0f }, { limCeiling, -1.0f } } },
        { "Punchy Drums",       { { drumOn, 1.0f }, { kickAtk, 40.0f }, { kickSus, -15.0f }, { snrAtk, 50.0f }, { snrSus, 10.0f },
                                  { hatAtk, 20.0f }, { hatGain, 0.5f },
                                  { punchOn, 1.0f }, { punchThr, -24.0f }, { punchAtk, 8.0f }, { punchRel, 90.0f }, { punchMix, 35.0f },
                                  { clipOn, 1.0f }, { clipDrive, 3.0f }, { clipSoft, 60.0f },
                                  { compThr, -20.0f }, { compRatio, 2.0f }, { limGain, 4.0f }, { limCeiling, -1.0f } } },
        { "Tight Kick & Snare", { { drumOn, 1.0f }, { kickAtk, 25.0f }, { kickSus, -40.0f }, { snrAtk, 30.0f }, { snrSus, -30.0f },
                                  { xoverLow, 130.0f }, { clipOn, 1.0f }, { clipDrive, 2.0f },
                                  { limGain, 3.0f }, { limCeiling, -1.0f } } },
        { "Wide & Clean",       { { compThr, -24.0f }, { compRatio, 1.5f }, { compMix, 50.0f }, { compMakeup, 2.0f },
                                  { width, 130.0f }, { monoBass, 150.0f }, { hsGain, 1.0f },
                                  { limGain, 3.0f }, { limCeiling, -1.0f } } },

        // ---- Genres
        { "Hip-Hop Boom",       { { lowCut, 25.0f }, { lsGain, 2.0f }, { lsFreq, 70.0f }, { midFreq, 350.0f }, { midGain, -1.5f }, { midQ, 0.8f },
                                  { compThr, -20.0f }, { compRatio, 2.5f }, { compAtt, 25.0f }, { compRel, 150.0f }, { compMakeup, 2.0f },
                                  { drumOn, 1.0f }, { kickAtk, 30.0f }, { snrAtk, 35.0f }, { punchOn, 1.0f }, { punchThr, -22.0f }, { punchMix, 25.0f },
                                  { b808On, 1.0f }, { b808Freq, 90.0f }, { b808Glue, 30.0f }, { b808Harm, 20.0f }, { b808Char, 20.0f },
                                  { monoBass, 120.0f }, { limGain, 6.0f }, { limCeiling, -1.0f }, { limRelease, 80.0f } } },
        { "Trap 808",           { { lowCut, 22.0f }, { lsGain, 2.5f }, { lsFreq, 55.0f }, { hsGain, 2.0f }, { hsFreq, 11000.0f },
                                  { compThr, -18.0f }, { compRatio, 2.0f }, { compAtt, 30.0f }, { compRel, 100.0f }, { compScHpf, 120.0f },
                                  { drumOn, 1.0f }, { hatAtk, 25.0f }, { snrAtk, 30.0f }, { clipOn, 1.0f }, { clipDrive, 3.0f }, { clipSoft, 40.0f },
                                  { b808On, 1.0f }, { b808Freq, 110.0f }, { b808Glue, 50.0f }, { b808Harm, 40.0f }, { b808Char, 35.0f },
                                  { monoBass, 140.0f }, { limGain, 8.0f }, { limCeiling, -0.8f }, { limRelease, 50.0f } } },
        { "EDM Festival",       { { lowCut, 28.0f }, { lsGain, 1.5f }, { lsFreq, 80.0f }, { hsGain, 2.0f }, { hsFreq, 10000.0f },
                                  { compThr, -16.0f }, { compRatio, 3.0f }, { compAtt, 10.0f }, { compRel, 80.0f }, { compMakeup, 2.0f },
                                  { satOn, 1.0f }, { satDrive, 4.0f }, { satMix, 50.0f }, { clipOn, 1.0f }, { clipDrive, 2.5f },
                                  { width, 120.0f }, { monoBass, 130.0f }, { limGain, 10.0f }, { limCeiling, -0.5f }, { limRelease, 40.0f } } },
        { "Techno Warehouse",   { { lowCut, 30.0f }, { lsGain, 1.0f }, { lsFreq, 60.0f }, { midFreq, 2500.0f }, { midGain, -1.0f }, { midQ, 0.7f },
                                  { compThr, -18.0f }, { compRatio, 2.0f }, { compAtt, 30.0f }, { compRel, 250.0f }, { compScHpf, 150.0f },
                                  { drumOn, 1.0f }, { kickAtk, 20.0f }, { kickSus, -10.0f }, { punchOn, 1.0f }, { punchMix, 20.0f },
                                  { monoBass, 150.0f }, { limGain, 7.0f }, { limCeiling, -1.0f }, { limRelease, 60.0f } } },
        { "House Groove",       { { lowCut, 25.0f }, { lsGain, 1.0f }, { hsGain, 1.5f }, { hsFreq, 9000.0f },
                                  { compThr, -20.0f }, { compRatio, 2.0f }, { compAtt, 30.0f }, { compRel, 200.0f }, { compMix, 70.0f },
                                  { satOn, 1.0f }, { satDrive, 3.0f }, { satMix, 40.0f }, { width, 115.0f }, { monoBass, 120.0f },
                                  { limGain, 6.0f }, { limCeiling, -1.0f }, { limRelease, 80.0f } } },
        { "Drum & Bass",        { { lowCut, 25.0f }, { lsGain, 1.5f }, { lsFreq, 70.0f }, { hsGain, 1.0f },
                                  { compThr, -16.0f }, { compRatio, 2.5f }, { compAtt, 15.0f }, { compRel, 90.0f },
                                  { drumOn, 1.0f }, { snrAtk, 45.0f }, { snrSus, -15.0f }, { hatAtk, 20.0f }, { xoverHigh, 6000.0f },
                                  { clipOn, 1.0f }, { clipDrive, 3.5f }, { clipSoft, 50.0f },
                                  { monoBass, 140.0f }, { limGain, 9.0f }, { limCeiling, -0.8f }, { limRelease, 40.0f } } },
        { "Dubstep Weight",     { { lowCut, 22.0f }, { lsGain, 3.0f }, { lsFreq, 60.0f }, { midFreq, 500.0f }, { midGain, -2.0f }, { midQ, 1.0f },
                                  { compThr, -18.0f }, { compRatio, 3.0f }, { compAtt, 20.0f }, { compRel, 120.0f }, { compScHpf, 100.0f },
                                  { satOn, 1.0f }, { satDrive, 6.0f }, { satMix, 50.0f }, { clipOn, 1.0f }, { clipDrive, 3.0f },
                                  { monoBass, 160.0f }, { limGain, 9.0f }, { limCeiling, -0.8f }, { limRelease, 50.0f } } },
        { "Pop Radio",          { { lowCut, 30.0f }, { midFreq, 3000.0f }, { midGain, 1.0f }, { midQ, 0.6f }, { hsGain, 2.0f }, { hsFreq, 12000.0f },
                                  { compThr, -20.0f }, { compRatio, 2.5f }, { compAtt, 20.0f }, { compRel, 150.0f }, { compMakeup, 2.0f },
                                  { satOn, 1.0f }, { satDrive, 2.0f }, { satMix, 40.0f }, { width, 110.0f }, { monoBass, 100.0f },
                                  { limGain, 7.0f }, { limCeiling, -1.0f }, { limRelease, 80.0f } } },
        { "Rock Anthem",        { { lowCut, 30.0f }, { lsGain, 1.0f }, { lsFreq, 100.0f }, { midFreq, 2500.0f }, { midGain, 1.5f }, { midQ, 0.8f },
                                  { compThr, -18.0f }, { compRatio, 3.0f }, { compAtt, 10.0f }, { compRel, 150.0f }, { compMakeup, 2.0f },
                                  { satOn, 1.0f }, { satDrive, 5.0f }, { satMix, 60.0f },
                                  { drumOn, 1.0f }, { snrAtk, 30.0f }, { punchOn, 1.0f }, { punchMix, 30.0f },
                                  { limGain, 7.0f }, { limCeiling, -1.0f }, { limRelease, 70.0f } } },
        { "Metal Wall",         { { lowCut, 35.0f }, { lsGain, -1.0f }, { lsFreq, 200.0f }, { midFreq, 400.0f }, { midGain, -2.0f }, { midQ, 1.2f },
                                  { hsGain, 1.0f }, { hsFreq, 8000.0f }, { compThr, -16.0f }, { compRatio, 4.0f }, { compAtt, 5.0f }, { compRel, 100.0f },
                                  { drumOn, 1.0f }, { kickAtk, 40.0f }, { snrAtk, 30.0f }, { clipOn, 1.0f }, { clipDrive, 2.0f },
                                  { limGain, 8.0f }, { limCeiling, -1.0f }, { limRelease, 50.0f } } },
        { "Lo-Fi Chill",        { { lowCut, 40.0f }, { lsGain, 1.0f }, { hsGain, -4.0f }, { hsFreq, 6000.0f },
                                  { compThr, -24.0f }, { compRatio, 3.0f }, { compAtt, 40.0f }, { compRel, 400.0f }, { compMakeup, 3.0f },
                                  { satOn, 1.0f }, { satDrive, 9.0f }, { satMix, 70.0f }, { width, 85.0f },
                                  { limGain, 4.0f }, { limCeiling, -1.0f }, { limRelease, 150.0f } } },
        { "R&B Smooth",         { { lowCut, 25.0f }, { lsGain, 1.5f }, { lsFreq, 90.0f }, { midFreq, 300.0f }, { midGain, -1.0f },
                                  { hsGain, 1.0f }, { hsFreq, 14000.0f }, { compThr, -22.0f }, { compRatio, 2.0f }, { compAtt, 35.0f }, { compRel, 300.0f },
                                  { satOn, 1.0f }, { satDrive, 3.0f }, { satMix, 50.0f }, { width, 115.0f }, { monoBass, 110.0f },
                                  { limGain, 5.0f }, { limCeiling, -1.0f }, { limRelease, 120.0f } } },
        { "Afrobeats Bounce",   { { lowCut, 28.0f }, { lsGain, 1.5f }, { lsFreq, 80.0f }, { hsGain, 1.5f }, { hsFreq, 10000.0f },
                                  { compThr, -20.0f }, { compRatio, 2.0f }, { compAtt, 25.0f }, { compRel, 120.0f },
                                  { drumOn, 1.0f }, { kickAtk, 25.0f }, { snrAtk, 25.0f }, { hatAtk, 30.0f }, { hatSus, -10.0f },
                                  { width, 115.0f }, { monoBass, 120.0f }, { limGain, 6.0f }, { limCeiling, -1.0f }, { limRelease, 80.0f } } },
        { "Jazz Natural",       { { lowCut, 25.0f }, { compThr, -26.0f }, { compRatio, 1.5f }, { compAtt, 50.0f }, { compRel, 500.0f }, { compMix, 60.0f },
                                  { width, 105.0f }, { limGain, 2.0f }, { limCeiling, -1.0f }, { limRelease, 200.0f } } },
        { "Orchestral Wide",    { { lowCut, 20.0f }, { hsGain, 0.5f }, { hsFreq, 14000.0f },
                                  { compThr, -30.0f }, { compRatio, 1.3f }, { compAtt, 60.0f }, { compRel, 800.0f }, { compKnee, 12.0f },
                                  { width, 120.0f }, { limGain, 1.5f }, { limCeiling, -1.0f }, { limRelease, 300.0f } } },
        { "Acoustic Intimate",  { { lowCut, 40.0f }, { midFreq, 250.0f }, { midGain, -1.5f }, { midQ, 0.9f }, { hsGain, 1.5f }, { hsFreq, 12000.0f },
                                  { compThr, -24.0f }, { compRatio, 2.0f }, { compAtt, 30.0f }, { compRel, 250.0f },
                                  { satOn, 1.0f }, { satDrive, 2.0f }, { satMix, 30.0f }, { limGain, 3.0f }, { limCeiling, -1.0f }, { limRelease, 150.0f } } },
        { "Ambient Space",      { { lowCut, 25.0f }, { hsGain, 1.0f }, { hsFreq, 15000.0f },
                                  { compThr, -28.0f }, { compRatio, 1.5f }, { compAtt, 80.0f }, { compRel, 1000.0f }, { compMix, 50.0f },
                                  { width, 140.0f }, { monoBass, 100.0f }, { limGain, 2.0f }, { limCeiling, -1.0f }, { limRelease, 400.0f } } },

        // ---- Delivery targets
        { "Apple Music (-16)",  { { compThr, -20.0f }, { compRatio, 1.8f }, { compMakeup, 1.0f }, { lowCut, 25.0f },
                                  { limGain, 2.0f }, { limCeiling, -1.0f }, { limRelease, 120.0f } } },
        { "Broadcast (-23)",    { { lowCut, 30.0f }, { compThr, -24.0f }, { compRatio, 2.0f }, { compAtt, 20.0f }, { compRel, 300.0f },
                                  { limCeiling, -2.0f }, { limRelease, 150.0f }, { outGain, -2.0f } } },
        { "Club Loud (-8)",     { { lowCut, 30.0f }, { compThr, -16.0f }, { compRatio, 3.0f }, { compAtt, 10.0f }, { compRel, 80.0f }, { compMakeup, 3.0f },
                                  { satOn, 1.0f }, { satDrive, 4.0f }, { satMix, 50.0f }, { clipOn, 1.0f }, { clipDrive, 3.0f },
                                  { monoBass, 150.0f }, { limGain, 8.0f }, { limCeiling, -0.5f }, { limRelease, 40.0f } } },
        { "Vinyl Prep",         { { lowCut, 30.0f }, { hsGain, -1.5f }, { hsFreq, 12000.0f }, { compThr, -20.0f }, { compRatio, 2.0f },
                                  { width, 90.0f }, { monoBass, 300.0f }, { limGain, 2.0f }, { limCeiling, -3.0f }, { limRelease, 150.0f } } },

        // ---- Character
        { "Analog Console",     { { lsGain, 1.0f }, { lsFreq, 80.0f }, { hsGain, 0.8f }, { hsFreq, 16000.0f },
                                  { compThr, -18.0f }, { compRatio, 2.0f }, { compAtt, 30.0f }, { compRel, 300.0f }, { compKnee, 9.0f },
                                  { satOn, 1.0f }, { satDrive, 5.0f }, { satMix, 60.0f }, { limGain, 3.0f }, { limCeiling, -1.0f } } },
        { "Crystal Air",        { { lowCut, 25.0f }, { midFreq, 300.0f }, { midGain, -1.0f }, { hsGain, 3.0f }, { hsFreq, 12000.0f },
                                  { compThr, -22.0f }, { compRatio, 1.8f }, { width, 120.0f }, { monoBass, 120.0f },
                                  { limGain, 4.0f }, { limCeiling, -1.0f }, { limRelease, 100.0f } } },

        // ---- 808
        { "808 Translate",      { { lowCut, 22.0f }, { b808On, 1.0f }, { b808Freq, 120.0f }, { b808Mono, 100.0f }, { b808Glue, 40.0f },
                                  { b808Harm, 70.0f }, { b808Char, 45.0f }, { b808Gain, -1.0f },
                                  { compThr, -20.0f }, { compRatio, 2.0f }, { compScHpf, 120.0f },
                                  { limGain, 6.0f }, { limCeiling, -1.0f }, { limRelease, 60.0f } } },

        // ---- Dark trap: heavy gritty 808, a rolled-off top, saturation, loud but controlled
        { "Dark Trap",          { { lowCut, 22.0f }, { lsGain, 1.5f }, { lsFreq, 60.0f }, { midFreq, 400.0f }, { midGain, -1.5f }, { midQ, 0.8f },
                                  { hsGain, -2.5f }, { hsFreq, 8000.0f },
                                  { compThr, -18.0f }, { compRatio, 2.5f }, { compAtt, 25.0f }, { compRel, 120.0f }, { compScHpf, 120.0f },
                                  { satOn, 1.0f }, { satDrive, 5.0f }, { satMix, 50.0f },
                                  { drumOn, 1.0f }, { snrAtk, 25.0f }, { hatAtk, 10.0f }, { hatGain, -1.5f },
                                  { b808On, 1.0f }, { b808Freq, 110.0f }, { b808Glue, 50.0f }, { b808Harm, 45.0f }, { b808Char, 60.0f },
                                  { width, 110.0f }, { monoBass, 140.0f }, { limGain, 8.0f }, { limCeiling, -0.8f }, { limRelease, 50.0f } } },
        { "Distorted 808 Dark", { { lowCut, 25.0f }, { hsGain, -3.0f }, { hsFreq, 7000.0f },
                                  { compThr, -16.0f }, { compRatio, 3.0f }, { compAtt, 20.0f }, { compRel, 100.0f }, { compScHpf, 140.0f },
                                  { satOn, 1.0f }, { satDrive, 9.0f }, { satMix, 60.0f }, { clipOn, 1.0f }, { clipDrive, 4.0f }, { clipSoft, 30.0f },
                                  { b808On, 1.0f }, { b808Freq, 120.0f }, { b808Glue, 60.0f }, { b808Harm, 85.0f }, { b808Char, 90.0f },
                                  { monoBass, 150.0f }, { limGain, 8.0f }, { limCeiling, -0.8f }, { limRelease, 40.0f } } },
        { "Drill Slide",        { { lowCut, 25.0f }, { midFreq, 350.0f }, { midGain, -2.0f }, { midQ, 1.0f }, { hsGain, -1.0f }, { hsFreq, 10000.0f },
                                  { compThr, -18.0f }, { compRatio, 2.5f }, { compAtt, 15.0f }, { compRel, 90.0f }, { compScHpf, 130.0f },
                                  { drumOn, 1.0f }, { snrAtk, 40.0f }, { snrSus, -20.0f }, { hatAtk, 30.0f }, { hatSus, -20.0f },
                                  { b808On, 1.0f }, { b808Freq, 130.0f }, { b808Glue, 80.0f }, { b808Harm, 40.0f }, { b808Char, 40.0f },
                                  { monoBass, 140.0f }, { limGain, 8.0f }, { limCeiling, -0.8f }, { limRelease, 50.0f } } },
        { "Phonk Night",        { { lowCut, 30.0f }, { lsGain, 1.0f }, { lsFreq, 70.0f }, { hsGain, -4.0f }, { hsFreq, 6000.0f },
                                  { compThr, -20.0f }, { compRatio, 3.0f }, { compAtt, 30.0f }, { compRel, 150.0f }, { compMakeup, 2.0f },
                                  { satOn, 1.0f }, { satDrive, 11.0f }, { satMix, 70.0f },
                                  { b808On, 1.0f }, { b808Freq, 100.0f }, { b808Glue, 40.0f }, { b808Harm, 70.0f }, { b808Char, 100.0f },
                                  { width, 90.0f }, { limGain, 6.0f }, { limCeiling, -1.0f }, { limRelease, 80.0f } } },
        { "Rage Underground",   { { lowCut, 25.0f }, { lsGain, 2.0f }, { lsFreq, 60.0f }, { hsGain, -1.5f }, { hsFreq, 9000.0f },
                                  { compThr, -14.0f }, { compRatio, 4.0f }, { compAtt, 10.0f }, { compRel, 60.0f }, { compMakeup, 2.0f },
                                  { satOn, 1.0f }, { satDrive, 8.0f }, { satMix, 60.0f }, { clipOn, 1.0f }, { clipDrive, 5.0f }, { clipSoft, 20.0f },
                                  { b808On, 1.0f }, { b808Freq, 120.0f }, { b808Glue, 70.0f }, { b808Harm, 60.0f }, { b808Char, 75.0f }, { b808Gain, 1.0f },
                                  { monoBass, 150.0f }, { limGain, 10.0f }, { limCeiling, -0.5f }, { limRelease, 30.0f } } },
        { "Midnight Trap",      { { lowCut, 22.0f }, { midFreq, 300.0f }, { midGain, -1.0f }, { hsGain, -2.0f }, { hsFreq, 9000.0f },
                                  { compThr, -22.0f }, { compRatio, 2.0f }, { compAtt, 30.0f }, { compRel, 200.0f }, { compMix, 70.0f },
                                  { satOn, 1.0f }, { satDrive, 4.0f }, { satMix, 40.0f },
                                  { b808On, 1.0f }, { b808Freq, 100.0f }, { b808Glue, 35.0f }, { b808Harm, 30.0f }, { b808Char, 30.0f },
                                  { width, 125.0f }, { monoBass, 130.0f }, { limGain, 6.0f }, { limCeiling, -1.0f }, { limRelease, 80.0f } } },

        // ---- Fixes
        { "Muddy Mix Rescue",   { { lowCut, 35.0f }, { midFreq, 300.0f }, { midGain, -3.0f }, { midQ, 1.0f }, { hsGain, 1.5f }, { hsFreq, 10000.0f },
                                  { compThr, -20.0f }, { compRatio, 2.0f }, { monoBass, 140.0f }, { limGain, 3.0f }, { limCeiling, -1.0f } } },
        { "Harsh Top Tamer",    { { midFreq, 3500.0f }, { midGain, -2.5f }, { midQ, 1.5f }, { hsGain, -1.5f }, { hsFreq, 9000.0f },
                                  { compThr, -20.0f }, { compRatio, 1.8f }, { compAtt, 15.0f }, { satOn, 1.0f }, { satDrive, 2.0f }, { satMix, 30.0f },
                                  { limGain, 3.0f }, { limCeiling, -1.0f } } },
    };
    return presets;
}

} // namespace summit::params
