// Critical Line - 4x oversampled tape-style saturation with latency-aligned dry/wet
#pragma once

#include "Oversampler.h"

namespace summit
{

struct SatSettings
{
    float driveDb = 0.0f; // 0..18
    float mix = 1.0f;     // 0..1
    bool enabled = false;
};

class Saturator
{
public:
    // 229 taps = 4*57 + 1 -> up+down latency of exactly 57 base-rate samples and a
    // transition band centred on Nyquist that is flat to ~0.45*fs (19.8 kHz @ 44.1k).
    static constexpr int kTaps = 229;
    static constexpr double kBeta = 9.0;

    void prepare (double sampleRate)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            up[ch].prepare (kTaps, kBeta);
            down[ch].prepare (kTaps, kBeta);
            dry[ch].prepare (getLatency());
        }
        drive.reset (sampleRate, 0.05, dbToGain (settings.driveDb));
        wet.reset (sampleRate, 0.02, settings.enabled ? settings.mix : 0.0f);
    }

    void reset()
    {
        for (int ch = 0; ch < 2; ++ch) { up[ch].reset(); down[ch].reset(); dry[ch].clear(); }
    }

    static constexpr int getLatency() noexcept { return (kTaps - 1) / 4; }

    void setSettings (const SatSettings& s) noexcept
    {
        settings = s;
        drive.setTarget (dbToGain (clampT (s.driveDb, 0.0f, 24.0f)));
        wet.setTarget (s.enabled ? clampT (s.mix, 0.0f, 1.0f) : 0.0f);
    }

    // Small-signal gain is unity: tanh(d*x)/d ~= x for small x, so the drive
    // control changes harmonic content and peak density, not overall level.
    static float shape (float x, float d) noexcept { return std::tanh (x * d) / d; }

    void process (float* L, float* R, int n) noexcept
    {
        float* io[2] = { L, R };
        // Always run the oversampled path so latency and filter state stay
        // continuous when the section is toggled (it is crossfaded via 'wet').
        for (int i = 0; i < n; ++i)
        {
            const float d = drive.next();
            const float w = wet.next();
            for (int ch = 0; ch < 2; ++ch)
            {
                const float x = io[ch][i];
                const float dl = dry[ch].process (x);
                float os[4];
                up[ch].process (x, os);
                for (float& v : os)
                    v = shape (v, d);
                const float y = down[ch].process (os);
                io[ch][i] = dl + w * (y - dl);
            }
        }
    }

private:
    SatSettings settings;
    Upsampler4x up[2];
    Downsampler4x down[2];
    FixedDelay dry[2];
    LinearSmoother drive, wet;
};

} // namespace summit
