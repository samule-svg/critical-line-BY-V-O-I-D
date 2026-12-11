// Summit Master - mid/side width with mono-bass (side high-pass)
#pragma once

#include "DspUtils.h"

namespace summit
{

struct WidthSettings
{
    float width = 1.0f;      // 0 = mono, 1 = unchanged, 2 = 200 % side
    float monoBassHz = 0.0f; // <= 20 Hz = off
};

class StereoWidth
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        width.reset (fs, 0.03, settings.width);
        bassMix.reset (fs, 0.03, settings.monoBassHz > 20.0f ? 1.0f : 0.0f);
        for (auto& f : sideHp) f.reset();
        updateFilter();
    }

    void reset() { for (auto& f : sideHp) f.reset(); }

    void setSettings (const WidthSettings& s) noexcept
    {
        const bool freqChanged = ! sameValue (s.monoBassHz, settings.monoBassHz);
        settings = s;
        width.setTarget (clampT (s.width, 0.0f, 2.0f));
        bassMix.setTarget (s.monoBassHz > 20.0f ? 1.0f : 0.0f);
        if (freqChanged && s.monoBassHz > 20.0f)
            updateFilter();
    }

    void process (float* L, float* R, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (L[i] + R[i]);
            float s = 0.5f * (L[i] - R[i]);
            // Always filter so state stays continuous; crossfade for on/off.
            const float hp = sideHp[1].process (sideHp[0].process (s));
            s += bassMix.next() * (hp - s);
            s *= width.next();
            L[i] = m + s;
            R[i] = m - s;
        }
    }

private:
    void updateFilter()
    {
        // Linkwitz-Riley 4th order high-pass (two Butterworth 2nd-order, Q=0.7071)
        const float f = clampT (settings.monoBassHz, 20.0f, 500.0f);
        const auto c = BiquadCoeffs::highPass (fs, f, 0.70710678);
        for (auto& b : sideHp) b.setCoeffs (c);
    }

    double fs = 44100.0;
    WidthSettings settings;
    LinearSmoother width, bassMix;
    Biquad sideHp[2];
};

} // namespace summit
