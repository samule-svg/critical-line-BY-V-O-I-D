// Critical Line - 808 mastering: works on the sub band of the full mix, where the 808 lives
//
//   split    Linkwitz-Riley 24 dB/oct crossover at Freq. The two halves add back to a flat
//            response (an all-pass), so with every control at neutral nothing changes but phase.
//   mono     the 808 band's side signal is reduced by Mono (100 % = fully mono): sub that differs
//            between the speakers cancels on club systems and makes vinyl cutting heads jump.
//   glue     a slow RMS compressor on the 808 band, 3:1, soft knee, with half its gain reduction
//            given back as make-up: loud notes come down, quiet ones come up, so notes at
//            different pitches sit at a more even level. Glue sets how deep the threshold goes.
//            The detector and gain are slow (40 ms RMS, 25 ms attack, 200 ms release) so they
//            can't follow the waveform of a 40 Hz note and distort it.
//   harmonics exact 2nd and 3rd harmonics of the 808, made with Chebyshev polynomials on the
//            band normalised by its RMS envelope (for a sine of any level, T2 gives exactly the
//            octave and T3 exactly the twelfth, nothing else). Small speakers that can't play the
//            fundamental still play these, and the ear rebuilds the missing bass from them.
//            Character blends from the 2nd (warm octave) to the 3rd (gritty, more present).
//   gain     the 808 band's level, +-12 dB.
#pragma once

#include "DspUtils.h"
#include <array>

namespace summit
{

struct Bass808Settings
{
    float freqHz = 100.0f;    // top of the 808 band
    float mono = 1.0f;        // 0..1
    float glue = 0.0f;        // 0..1: threshold 0 .. -30 dB
    float harmonics = 0.0f;   // 0..1: up to -6 dB of added harmonics
    float character = 0.3f;   // 0 = 2nd harmonic only, 1 = 3rd only
    float gainDb = 0.0f;      // +-12
};

class Bass808
{
public:
    static constexpr float kRatio = 3.0f, kKneeDb = 6.0f, kMaxDepthDb = 30.0f;

    // The level of each added harmonic relative to the 808's fundamental (amplitude), for settings
    static float secondHarmonic (const Bass808Settings& s) noexcept { return 0.5f * clampT (s.harmonics, 0.0f, 1.0f) * (1.0f - clampT (s.character, 0.0f, 1.0f)); }
    static float thirdHarmonic (const Bass808Settings& s) noexcept  { return 0.5f * clampT (s.harmonics, 0.0f, 1.0f) * clampT (s.character, 0.0f, 1.0f); }

    // Static curve of the glue: gain change (dB, make-up included) for a band level (dB)
    static float glueGainDb (float levelDb, float glue) noexcept
    {
        const float depth = kMaxDepthDb * clampT (glue, 0.0f, 1.0f);
        if (depth <= 0.0f)
            return 0.0f;
        const float thr = -depth, over = levelDb - thr;
        float gr = 0.0f;
        if (2.0f * over >= kKneeDb)          gr = over * (1.0f - 1.0f / kRatio);
        else if (2.0f * over > -kKneeDb)     gr = (1.0f - 1.0f / kRatio) * (over + kKneeDb * 0.5f) * (over + kKneeDb * 0.5f) / (2.0f * kKneeDb);
        const float makeup = 0.5f * depth * (1.0f - 1.0f / kRatio);
        return makeup - gr;
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        glide = (float) std::exp (-32.0 / (0.04 * fs));
        curFreq = clampedFreq();
        updateCoeffs();
        msCoeff = (float) (1.0 - std::exp (-1.0 / (0.040 * fs)));
        attCoeff = (float) (1.0 - std::exp (-1.0 / (0.025 * fs)));
        relCoeff = (float) (1.0 - std::exp (-1.0 / (0.200 * fs)));
        // two 25 ms stages: smooth enough that the envelope can't follow a 30 Hz waveform
        envCoeff = (float) (1.0 - std::exp (-1.0 / (0.025 * fs)));
        harmHp.setCoeffs (BiquadCoeffs::highPass (fs, 30.0, 0.7071));
        gain.reset (fs, 0.03, dbToGain (settings.gainDb));
        reset();
    }

    void reset()
    {
        for (auto& ch : xo) for (auto& f : ch) f.reset();
        harmHp.reset();
        ms = 0.0f; grDb = 0.0f; env1 = env2 = 0.0f;
    }

    void setSettings (const Bass808Settings& s) noexcept
    {
        settings = s;
        gain.setTarget (dbToGain (clampT (s.gainDb, -12.0f, 12.0f)));
    }

    // The crossover alone (for the tests): the 808 band and the rest
    void split (float x, int ch, float& low, float& high) noexcept
    {
        auto& f = xo[(size_t) ch];
        low = f[1].process (f[0].process (x));
        high = f[3].process (f[2].process (x));
    }

    void process (float* L, float* R, int n) noexcept
    {
        const float mono = clampT (settings.mono, 0.0f, 1.0f);
        const float a2 = secondHarmonic (settings), a3 = thirdHarmonic (settings);
        float maxGr = 0.0f;
        double harmEnergy = 0.0, bandEnergy = 0.0;
        for (int start = 0; start < n; start += 32)
        {
            const int m = std::min (32, n - start);
            stepCrossover();
            for (int i = start; i < start + m; ++i)
            {
                float lowL, highL, lowR, highR;
                split (L[i], 0, lowL, highL);
                split (R[i], 1, lowR, highR);

                // mono: shrink the 808 band's side signal
                const float mid = 0.5f * (lowL + lowR);
                const float side = 0.5f * (lowL - lowR) * (1.0f - mono);

                // glue: slow RMS level of the band -> gain
                ms += msCoeff * (mid * mid + side * side - ms);
                const float levelDb = 10.0f * std::log10 (2.0f * ms + 1.0e-20f);   // sine peak level
                const float target = glueGainDb (levelDb, settings.glue);
                grDb += (target < grDb ? attCoeff : relCoeff) * (target - grDb);
                maxGr = std::max (maxGr, -grDb + 0.5f * kMaxDepthDb * clampT (settings.glue, 0.0f, 1.0f) * (1.0f - 1.0f / kRatio));
                const float g = dbToGain (grDb) * gain.next();
                const float bandMid = mid * g, bandSide = side * g;

                // harmonics: Chebyshev polynomials of the band, normalised by its amplitude
                // (sqrt (2 x mean square) = the peak of a sine)
                env1 += envCoeff * (bandMid * bandMid - env1);
                env2 += envCoeff * (env1 - env2);
                const float env = std::sqrt (2.0f * env2);
                float harm = 0.0f;
                if (a2 > 0.0f || a3 > 0.0f)
                {
                    const float x = clampT (bandMid / (env + 1.0e-9f), -1.0f, 1.0f);
                    harm = env * (a2 * (2.0f * x * x - 1.0f) + a3 * (4.0f * x * x * x - 3.0f * x));
                    harm = harmHp.process (harm);
                }
                harmEnergy += (double) harm * harm;
                bandEnergy += (double) bandMid * bandMid;

                L[i] = highL + bandMid + bandSide + harm;
                R[i] = highR + bandMid - bandSide + harm;
            }
        }
        lastGrDb = maxGr;
        lastHarmDb = bandEnergy > 1.0e-12 ? (float) (10.0 * std::log10 (harmEnergy / bandEnergy + 1.0e-12)) : -100.0f;
    }

    float getLastGainReductionDb() const noexcept { return lastGrDb; }   // how hard the glue is working
    float getLastHarmonicsDb() const noexcept { return lastHarmDb; }     // added harmonics vs the 808 band

private:
    float clampedFreq() const noexcept { return clampT (settings.freqHz, 30.0f, 300.0f); }

    void stepCrossover() noexcept
    {
        const float t = clampedFreq();
        if (sameValue (t, curFreq))
            return;
        const float v = std::exp (std::log (t) + (std::log (curFreq) - std::log (t)) * glide);
        curFreq = std::abs (v - t) < t * 1e-4f ? t : v;
        updateCoeffs();
    }

    void updateCoeffs() noexcept
    {
        const auto lp = BiquadCoeffs::lowPass (fs, curFreq, 0.7071067811865476);
        const auto hp = BiquadCoeffs::highPass (fs, curFreq, 0.7071067811865476);
        for (auto& ch : xo)
        {
            ch[0].setCoeffs (lp); ch[1].setCoeffs (lp);
            ch[2].setCoeffs (hp); ch[3].setCoeffs (hp);
        }
    }

    double fs = 44100.0;
    Bass808Settings settings;
    std::array<std::array<Biquad, 4>, 2> xo;
    Biquad harmHp;
    LinearSmoother gain;
    float curFreq = 100.0f, glide = 0.0f;
    float msCoeff = 0.0f, attCoeff = 0.0f, relCoeff = 0.0f, envCoeff = 0.0f;
    float ms = 0.0f, grDb = 0.0f, env1 = 0.0f, env2 = 0.0f;
    float lastGrDb = 0.0f, lastHarmDb = -100.0f;
};

} // namespace summit
