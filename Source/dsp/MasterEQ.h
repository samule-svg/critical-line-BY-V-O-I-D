// Critical Line - 4-band mastering EQ (low cut, low shelf, mid bell, high shelf)
#pragma once

#include "DspUtils.h"
#include <cstring>

namespace summit
{

struct EqSettings
{
    float lowCutHz = 20.0f;      // <= 20 Hz means off
    float lowShelfHz = 100.0f, lowShelfDb = 0.0f;
    float midHz = 1000.0f, midDb = 0.0f, midQ = 0.7f;
    float highShelfHz = 10000.0f, highShelfDb = 0.0f;
};

class MasterEQ
{
public:
    static constexpr float kLowCutOffHz = 20.0f;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        // ~40 ms parameter glide evaluated once per 32-sample chunk
        glide = (float) std::exp (-32.0 / (0.04 * fs));
        cur = target;
        first = true;
        lowCutMix.reset (fs, 0.03, target.lowCutHz > kLowCutOffHz ? 1.0f : 0.0f);
        reset();
        updateCoeffs();
    }

    void reset()
    {
        for (auto& ch : filters)
            for (auto& f : ch)
                f.reset();
    }

    bool lowCutEngaged() const noexcept { return lowCutMix.getCurrent() > 0.0f || lowCutMix.isSmoothing(); }

    void setSettings (const EqSettings& s) noexcept { target = s; }

    // Process a chunk (<= 32 samples recommended so the glide is smooth).
    void process (float* L, float* R, int n) noexcept
    {
        stepParams();
        lowCutMix.setTarget (target.lowCutHz > kLowCutOffHz ? 1.0f : 0.0f);
        const bool runLowCut = lowCutEngaged();
        if (runLowCut && ! lowCutWasRunning)
            for (auto& ch : filters) { ch[0].reset(); ch[1].reset(); } // no stale state
        lowCutWasRunning = runLowCut;
        for (int i = 0; i < n; ++i)
        {
            float l = L[i], r = R[i];
            if (runLowCut)
            {
                // Crossfade in/out instead of hard switching: a 24 dB/oct HPF has a
                // large phase shift, so a hard switch would produce a click.
                const float m = lowCutMix.next();
                const float fl = filters[0][1].process (filters[0][0].process (l));
                const float fr = filters[1][1].process (filters[1][0].process (r));
                l += m * (fl - l);
                r += m * (fr - r);
            }
            for (int b = 2; b < kNumBands; ++b)
            {
                if (! active[b])
                    continue;
                l = filters[0][b].process (l);
                r = filters[1][b].process (r);
            }
            L[i] = l;
            R[i] = r;
        }
    }

    // Combined magnitude in dB at frequency f (for GUI curve / tests).
    double responseDb (double f) const
    {
        double mag = 1.0;
        for (int b = 0; b < kNumBands; ++b)
            if (active[b])
                mag *= coeffs[b].magnitudeAt (fs, f);
        return 20.0 * std::log10 (std::max (mag, 1e-12));
    }

private:
    static constexpr int kNumBands = 5; // low cut is two cascaded 2nd-order sections (24 dB/oct)

    static float glideLog (float c, float t, float g) { return std::exp (std::log (t) + (std::log (c) - std::log (t)) * g); }
    static float glideLin (float c, float t, float g) { return t + (c - t) * g; }

    void stepParams() noexcept
    {
        const EqSettings prev = cur;
        if (first)
        {
            cur = target;
            cur.lowCutHz = std::max (cur.lowCutHz, kLowCutOffHz + 10.0f);
            first = false;
        }
        else
        {
            // While switched off the cut frequency is held so the fade-out is clean
            if (target.lowCutHz > kLowCutOffHz)
                cur.lowCutHz = glideLog (cur.lowCutHz, target.lowCutHz, glide);
            cur.lowShelfHz  = glideLog (cur.lowShelfHz, target.lowShelfHz, glide);
            cur.midHz       = glideLog (cur.midHz, target.midHz, glide);
            cur.highShelfHz = glideLog (cur.highShelfHz, target.highShelfHz, glide);
            cur.midQ        = glideLog (cur.midQ, target.midQ, glide);
            cur.lowShelfDb  = glideLin (cur.lowShelfDb, target.lowShelfDb, glide);
            cur.midDb       = glideLin (cur.midDb, target.midDb, glide);
            cur.highShelfDb = glideLin (cur.highShelfDb, target.highShelfDb, glide);
            if (target.lowCutHz > kLowCutOffHz)
                snapIfClose (cur.lowCutHz, target.lowCutHz, 1e-3f);
            snapIfClose (cur.lowShelfHz, target.lowShelfHz, 1e-3f);
            snapIfClose (cur.midHz, target.midHz, 1e-3f);
            snapIfClose (cur.highShelfHz, target.highShelfHz, 1e-2f);
            snapIfClose (cur.midQ, target.midQ, 1e-4f);
            snapIfClose (cur.lowShelfDb, target.lowShelfDb, 1e-4f);
            snapIfClose (cur.midDb, target.midDb, 1e-4f);
            snapIfClose (cur.highShelfDb, target.highShelfDb, 1e-4f);
        }
        if (std::memcmp (&prev, &cur, sizeof (EqSettings)) != 0 || ! coeffsValid)
            updateCoeffs();
    }

    static void snapIfClose (float& c, float t, float eps) { if (std::abs (c - t) < eps) c = t; }

    void updateCoeffs()
    {
        // Low cut: 4th-order Butterworth as two biquads (Q = 0.5412, 1.3066).
        // Its on/off is handled by the lowCutMix crossfade.
        const bool lowCutOn = true;
        coeffs[0] = BiquadCoeffs::highPass (fs, cur.lowCutHz, 0.54119610);
        coeffs[1] = BiquadCoeffs::highPass (fs, cur.lowCutHz, 1.30656296);
        coeffs[2] = BiquadCoeffs::lowShelf (fs, cur.lowShelfHz, 0.7071, cur.lowShelfDb);
        coeffs[3] = BiquadCoeffs::peak (fs, cur.midHz, std::max (0.1f, cur.midQ), cur.midDb);
        coeffs[4] = BiquadCoeffs::highShelf (fs, cur.highShelfHz, 0.7071, cur.highShelfDb);

        const bool newActive[kNumBands] = { lowCutOn, lowCutOn,
                                            std::abs (cur.lowShelfDb) > 1e-4f,
                                            std::abs (cur.midDb) > 1e-4f,
                                            std::abs (cur.highShelfDb) > 1e-4f };
        for (int b = 0; b < kNumBands; ++b)
        {
            if (b >= 2 && newActive[b] && ! active[b])
                for (auto& ch : filters) ch[b].reset(); // start clean when switching in
            active[b] = newActive[b];
            for (auto& ch : filters)
                ch[b].setCoeffs (coeffs[b]);
        }
        coeffsValid = true;
    }

    double fs = 44100.0;
    float glide = 0.9f;
    bool first = true, coeffsValid = false;
    EqSettings target, cur;
    BiquadCoeffs coeffs[kNumBands];
    bool active[kNumBands] = {};
    Biquad filters[2][kNumBands];
    LinearSmoother lowCutMix;
    bool lowCutWasRunning = false;
};

} // namespace summit
