// Critical Line - full mastering chain
// Input -> EQ -> Drum Bands -> 808 -> Punch -> Glue Comp -> Saturation (4x OS) -> Drum Clip (4x OS)
//       -> Stereo Width -> TP Limiter -> Output -> [meters] -> Monitor EQ (equal-loudness, never rendered)
#pragma once

#include "MasterEQ.h"
#include "GlueCompressor.h"
#include "Saturator.h"
#include "StereoWidth.h"
#include "TruePeakLimiter.h"
#include "LoudnessMeter.h"
#include "DrumBands.h"
#include "Clipper.h"
#include "Bass808.h"
#include "EqualLoudness.h"
#include <atomic>

namespace summit
{

struct PunchSettings
{
    float thresholdDb = -20.0f;
    float attackMs = 10.0f;
    float releaseMs = 100.0f;
    float mix = 0.3f; // parallel blend 0..1
};

struct EngineSettings
{
    float inputGainDb = 0.0f;
    bool eqOn = true;     EqSettings eq;
    // drums page
    bool drumsOn = false; DrumSettings drums;
    bool bass808On = false; Bass808Settings bass808;
    bool punchOn = false; PunchSettings punch;
    ClipSettings clip;    // has its own enabled flag
    bool compOn = true;   CompSettings comp;
    SatSettings sat;      // has its own enabled flag
    bool widthOn = true;  WidthSettings width;
    bool limiterOn = true; LimiterSettings limiter;
    float outputGainDb = 0.0f; // post-limiter trim, range -12..0 so the ceiling is respected
    bool bypass = false;
    // contours page: monitor-only EQ, forced off whenever the host renders offline
    LoudnessCompensation::Settings monitorEq;
    bool offlineRender = false;
};

// Values the GUI reads. Written on the audio thread, read on the message thread.
struct EngineMeters
{
    std::atomic<float> inPeakDb { -150.0f }, outPeakDb { -150.0f }, outTruePeakDb { -150.0f };
    std::atomic<float> compGrDb { 0.0f }, limGrDb { 0.0f };
    std::atomic<float> lufsM { -150.0f }, lufsS { -150.0f }, lufsI { -150.0f };
    std::atomic<float> correlation { 1.0f };
    std::atomic<float> drumBandDb[3] { { 0.0f }, { 0.0f }, { 0.0f } }; // signed transient gain change
    std::atomic<float> punchGrDb { 0.0f }, clipDb { 0.0f };
    std::atomic<float> bass808GrDb { 0.0f }, bass808HarmDb { -100.0f };
    std::atomic<bool> resetIntegratedRequest { false };
    std::atomic<bool> monitorEqActive { false };

    // Analyzer feed: mono (L+R)/2 of the metered output, ring buffer read by the GUI.
    static constexpr int kScopeSize = ThirdOctaveAnalyzer::kMaxSize;
    std::atomic<float> scope[kScopeSize] {};
    std::atomic<int> scopeWrite { 0 };
    // Copies the newest n (<= kScopeSize) samples, oldest first.
    void readScope (float* dest, int n) const noexcept
    {
        const int w = scopeWrite.load (std::memory_order_acquire);
        const int start = w - n + kScopeSize;
        for (int i = 0; i < n; ++i)
            dest[i] = scope[(start + i) % kScopeSize].load (std::memory_order_relaxed);
    }

    // Peak values accumulate as a max until the GUI consumes them.
    static void storeMax (std::atomic<float>& a, float v) noexcept
    {
        float cur = a.load (std::memory_order_relaxed);
        while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }
    // keeps whichever value has the larger magnitude (sign preserved)
    static void storeAbsMax (std::atomic<float>& a, float v) noexcept
    {
        float cur = a.load (std::memory_order_relaxed);
        while (std::abs (v) > std::abs (cur) && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
    }
    static float consume (std::atomic<float>& a, float resetTo = -150.0f) noexcept
    {
        return a.exchange (resetTo, std::memory_order_relaxed);
    }
};

class MasteringEngine
{
public:
    static constexpr int kChunk = 32;

    void prepare (double sampleRate, int /*maxBlockSize*/)
    {
        fs = sampleRate;
        eq.prepare (fs);
        drums.prepare (fs);
        bass808.prepare (fs);
        punch.prepare (fs);
        clip.prepare (fs);
        comp.prepare (fs);
        sat.prepare (fs);
        width.prepare (fs);
        limiter.prepare (fs);
        loudness.prepare (fs);
        tpMeter.prepare();
        corr.prepare (fs);
        monitorEq.prepare (fs);

        // Constant latency regardless of which modules are enabled.
        for (int ch = 0; ch < 2; ++ch)
        {
            limDry[ch].prepare (limiter.getLatency());
            bypassDry[ch].prepare (getLatency());
        }

        inGain.reset (fs, 0.03, dbToGain (settings.inputGainDb));
        outGain.reset (fs, 0.03, dbToGain (settings.outputGainDb));
        eqMix.reset (fs, 0.02, settings.eqOn ? 1.0f : 0.0f);
        compMix.reset (fs, 0.02, settings.compOn ? 1.0f : 0.0f);
        drumsMix.reset (fs, 0.02, settings.drumsOn ? 1.0f : 0.0f);
        bass808Mix.reset (fs, 0.02, settings.bass808On ? 1.0f : 0.0f);
        punchMix.reset (fs, 0.02, settings.punchOn ? 1.0f : 0.0f);
        widthMix.reset (fs, 0.02, settings.widthOn ? 1.0f : 0.0f);
        limMix.reset (fs, 0.02, settings.limiterOn ? 1.0f : 0.0f);
        bypassMix.reset (fs, 0.02, settings.bypass ? 1.0f : 0.0f);
        applySettings();
    }

    void reset()
    {
        eq.reset(); drums.reset(); bass808.reset(); punch.reset(); clip.reset(); comp.reset(); sat.reset(); width.reset(); limiter.reset();
        loudness.resetAll(); tpMeter.reset(); corr.reset();
        for (int ch = 0; ch < 2; ++ch) { limDry[ch].clear(); bypassDry[ch].clear(); }
    }

    int getLatency() const noexcept { return Saturator::getLatency() + Clipper::getLatency() + limiter.getLatency(); }

    void setSettings (const EngineSettings& s) noexcept
    {
        settings = s;
        applySettings();
    }

    EngineMeters& getMeters() noexcept { return meters; }

    // Stereo in-place processing; any block size.
    void process (float* L, float* R, int numSamples) noexcept
    {
        ScopedFlushDenormals noDenormals;
        if (meters.resetIntegratedRequest.exchange (false))
            loudness.resetIntegrated();

        float inPk = 0.0f, outPk = 0.0f, tpk = 0.0f, cGr = 0.0f, lGr = 0.0f, pGr = 0.0f, clipMax = 0.0f;
        float b808Gr = 0.0f, b808Harm = -100.0f;
        float bandAct[3] = { 0.0f, 0.0f, 0.0f };

        for (int start = 0; start < numSamples; start += kChunk)
        {
            const int n = std::min (kChunk, numSamples - start);
            float* l = L + start;
            float* r = R + start;

            // keep the untouched input for the bypass path
            std::copy (l, l + n, byL);
            std::copy (r, r + n, byR);

            for (int i = 0; i < n; ++i)
            {
                inPk = std::max (inPk, std::max (std::abs (l[i]), std::abs (r[i])));
                const float g = inGain.next();
                l[i] *= g; r[i] *= g;
            }

            processSection (eq, eqMix, eqOff, l, r, n);
            processSection (drums, drumsMix, drumsOff, l, r, n);
            if (drumsMix.getCurrent() > 0.0f)
                for (int b = 0; b < 3; ++b)
                    if (std::abs (drums.getActivityDb (b)) > std::abs (bandAct[b])) bandAct[b] = drums.getActivityDb (b);
            processSection (bass808, bass808Mix, bass808Off, l, r, n);
            if (bass808Mix.getCurrent() > 0.0f)
            {
                b808Gr = std::max (b808Gr, bass808.getLastGainReductionDb());
                b808Harm = std::max (b808Harm, bass808.getLastHarmonicsDb());
            }
            processSection (punch, punchMix, punchOff, l, r, n);
            if (punchMix.getCurrent() > 0.0f) pGr = std::max (pGr, punch.getLastGainReductionDb());
            processSection (comp, compMix, compOff, l, r, n);
            if (compMix.getCurrent() > 0.0f) cGr = std::max (cGr, comp.getLastGainReductionDb());
            sat.process (l, r, n);
            clip.process (l, r, n); // always runs (constant latency); crossfaded internally
            clipMax = std::max (clipMax, clip.getLastClipDb());
            processSection (width, widthMix, widthOff, l, r, n);

            // limiter has latency -> its dry path must be delayed equally
            std::copy (l, l + n, dryL);
            std::copy (r, r + n, dryR);
            limiter.process (l, r, n);
            if (limMix.getCurrent() > 0.0f) lGr = std::max (lGr, limiter.getLastGainReductionDb());

            for (int i = 0; i < n; ++i)
            {
                const float m = limMix.next();
                const float dl = limDry[0].process (dryL[i]);
                const float dr = limDry[1].process (dryR[i]);
                const float og = outGain.next();
                float yl = (dl + m * (l[i] - dl)) * og;
                float yr = (dr + m * (r[i] - dr)) * og;

                // global bypass crossfade against the latency-aligned input
                const float b = bypassMix.next();
                const float bl = bypassDry[0].process (byL[i]);
                const float br = bypassDry[1].process (byR[i]);
                yl += b * (bl - yl);
                yr += b * (br - yr);

                l[i] = yl; r[i] = yr;
                outPk = std::max (outPk, std::max (std::abs (yl), std::abs (yr)));
            }

            tpk = std::max (tpk, tpMeter.process (l, r, n));
            loudness.process (l, r, n);
            corr.process (l, r, n);

            int w = meters.scopeWrite.load (std::memory_order_relaxed);
            for (int i = 0; i < n; ++i)
            {
                meters.scope[w].store (0.5f * (l[i] + r[i]), std::memory_order_relaxed);
                if (++w == EngineMeters::kScopeSize) w = 0;
            }
            meters.scopeWrite.store (w, std::memory_order_release);

            // Monitor EQ comes after all metering: it only changes what you hear.
            monitorEq.process (l, r, n);
        }

        EngineMeters::storeMax (meters.inPeakDb, gainToDb (inPk));
        EngineMeters::storeMax (meters.outPeakDb, gainToDb (outPk));
        EngineMeters::storeMax (meters.outTruePeakDb, gainToDb (tpk));
        EngineMeters::storeMax (meters.compGrDb, cGr);
        EngineMeters::storeMax (meters.limGrDb, lGr);
        EngineMeters::storeMax (meters.punchGrDb, pGr);
        EngineMeters::storeMax (meters.clipDb, clipMax);
        EngineMeters::storeMax (meters.bass808GrDb, b808Gr);
        EngineMeters::storeMax (meters.bass808HarmDb, b808Harm);
        for (int b = 0; b < 3; ++b)
            EngineMeters::storeAbsMax (meters.drumBandDb[b], bandAct[b]);
        meters.lufsM.store (loudness.getMomentary(), std::memory_order_relaxed);
        meters.lufsS.store (loudness.getShortTerm(), std::memory_order_relaxed);
        meters.lufsI.store (loudness.getIntegrated(), std::memory_order_relaxed);
        meters.correlation.store (corr.get(), std::memory_order_relaxed);
        meters.monitorEqActive.store (monitorEq.isActive(), std::memory_order_relaxed);
    }

    // Access for GUI curve drawing / tests
    const MasterEQ& getEQ() const noexcept { return eq; }
    const LoudnessCompensation& getMonitorEq() const noexcept { return monitorEq; }

private:
    template <typename Proc>
    void processSection (Proc& p, LinearSmoother& mix, bool& wasOff, float* l, float* r, int n) noexcept
    {
        if (! mix.isSmoothing() && sameValue (mix.getCurrent(), 0.0f))
        {
            wasOff = true;
            return; // fully off: zero-latency module can be skipped entirely
        }
        if (wasOff)
        {
            p.reset(); // don't fade in stale filter / envelope state from long ago
            wasOff = false;
        }

        if (! mix.isSmoothing() && sameValue (mix.getCurrent(), 1.0f))
        {
            p.process (l, r, n);
            return;
        }
        float dl[kChunk], dr[kChunk];
        std::copy (l, l + n, dl);
        std::copy (r, r + n, dr);
        p.process (l, r, n);
        for (int i = 0; i < n; ++i)
        {
            const float m = mix.next();
            l[i] = dl[i] + m * (l[i] - dl[i]);
            r[i] = dr[i] + m * (r[i] - dr[i]);
        }
    }

    void applySettings() noexcept
    {
        inGain.setTarget (dbToGain (clampT (settings.inputGainDb, -24.0f, 24.0f)));
        outGain.setTarget (dbToGain (clampT (settings.outputGainDb, -12.0f, 0.0f)));
        eqMix.setTarget (settings.eqOn ? 1.0f : 0.0f);
        compMix.setTarget (settings.compOn ? 1.0f : 0.0f);
        drumsMix.setTarget (settings.drumsOn ? 1.0f : 0.0f);
        bass808Mix.setTarget (settings.bass808On ? 1.0f : 0.0f);
        punchMix.setTarget (settings.punchOn ? 1.0f : 0.0f);
        widthMix.setTarget (settings.widthOn ? 1.0f : 0.0f);
        limMix.setTarget (settings.limiterOn ? 1.0f : 0.0f);
        bypassMix.setTarget (settings.bypass ? 1.0f : 0.0f);
        eq.setSettings (settings.eq);
        drums.setSettings (settings.drums);
        bass808.setSettings (settings.bass808);
        clip.setSettings (settings.clip);
        {
            // Punch = parallel drum compressor: fast, high ratio, auto make-up so the
            // squashed copy sits at a similar level to the dry signal.
            CompSettings pc;
            pc.thresholdDb = clampT (settings.punch.thresholdDb, -60.0f, 0.0f);
            pc.ratio = 6.0f;
            pc.kneeDb = 6.0f;
            pc.attackMs = settings.punch.attackMs;
            pc.releaseMs = settings.punch.releaseMs;
            pc.makeupDb = -pc.thresholdDb * (1.0f - 1.0f / pc.ratio) * 0.5f;
            pc.mix = clampT (settings.punch.mix, 0.0f, 1.0f);
            pc.scHpfHz = 20.0f; // full-band detection: the kick should drive it
            punch.setSettings (pc);
        }
        comp.setSettings (settings.comp);
        sat.setSettings (settings.sat);
        width.setSettings (settings.width);
        limiter.setSettings (settings.limiter);
        monitorEq.setSettings (settings.monitorEq, settings.offlineRender);
    }

    double fs = 44100.0;
    EngineSettings settings;
    EngineMeters meters;

    MasterEQ eq;
    DrumBands drums;
    Bass808 bass808;
    GlueCompressor punch;
    Clipper clip;
    GlueCompressor comp;
    Saturator sat;
    StereoWidth width;
    TruePeakLimiter limiter;
    LoudnessMeter loudness;
    TruePeakMeter tpMeter;
    CorrelationMeter corr;
    LoudnessCompensation monitorEq;

    FixedDelay limDry[2], bypassDry[2];
    LinearSmoother drumsMix, bass808Mix, punchMix;
    LinearSmoother inGain, outGain, eqMix, compMix, widthMix, limMix, bypassMix;
    bool eqOff = false, compOff = false, widthOff = false, drumsOff = false, bass808Off = false, punchOff = false;
    float byL[kChunk] {}, byR[kChunk] {}, dryL[kChunk] {}, dryR[kChunk] {};
};

} // namespace summit
