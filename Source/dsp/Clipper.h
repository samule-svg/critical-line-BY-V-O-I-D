// Summit Master - 4x oversampled soft clipper for drum transients
//
// Signal is raised by 'drive', soft-clipped at 0 dBFS, then lowered by 'drive'
// again: the overall level is unchanged and only peaks more than 'drive' dB
// above the rest of the signal are shaved. That's how mastering engineers use a
// clipper before the limiter: the clipper takes the sharpest drum peaks so the
// limiter has to work less (less pumping).
#pragma once

#include "Oversampler.h"

namespace summit
{

struct ClipSettings
{
    bool enabled = false;
    float driveDb = 3.0f;   // 0 .. 12
    float softness = 0.5f;  // 0 = hard clip, 1 = very soft knee
};

class Clipper
{
public:
    static constexpr int kTaps = 229;  // same filters as the saturator -> 57 samples latency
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
        knee.reset (sampleRate, 0.05, kneeFor (settings.softness));
        wet.reset (sampleRate, 0.02, settings.enabled ? 1.0f : 0.0f);
    }

    void reset()
    {
        for (int ch = 0; ch < 2; ++ch) { up[ch].reset(); down[ch].reset(); dry[ch].clear(); }
    }

    static constexpr int getLatency() noexcept { return (kTaps - 1) / 4; }

    void setSettings (const ClipSettings& s) noexcept
    {
        settings = s;
        drive.setTarget (dbToGain (clampT (s.driveDb, 0.0f, 18.0f)));
        knee.setTarget (kneeFor (s.softness));
        wet.setTarget (s.enabled ? 1.0f : 0.0f);
    }

    // Knee start k in (0.5 .. 1]: linear below k, tanh-shaped approach to 1 above.
    // Continuous in value and slope at k; output magnitude never exceeds 1.
    static float shape (float x, float k) noexcept
    {
        const float a = std::abs (x);
        if (a <= k)
            return x;
        const float room = 1.0f - k;
        const float y = room < 1e-6f ? 1.0f : k + room * std::tanh ((a - k) / room);
        return x < 0.0f ? -y : y;
    }

    void process (float* L, float* R, int n) noexcept
    {
        float* io[2] = { L, R };
        float maxIn = 0.0f, maxOut = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float d = drive.next();
            const float k = knee.next();
            const float w = wet.next();
            for (int ch = 0; ch < 2; ++ch)
            {
                const float x = io[ch][i];
                const float dl = dry[ch].process (x);
                float os[4];
                up[ch].process (x, os);
                for (float& v : os)
                {
                    const float u = v * d;
                    const float y = shape (u, k);
                    maxIn = std::max (maxIn, std::abs (u));
                    maxOut = std::max (maxOut, std::abs (y));
                    v = y / d;
                }
                const float y = down[ch].process (os);
                io[ch][i] = dl + w * (y - dl);
            }
        }
        lastClipDb = (wet.getCurrent() > 0.0f && maxOut > 0.0f) ? std::max (0.0f, gainToDb (maxIn) - gainToDb (maxOut)) : 0.0f;
    }

    // How many dB the loudest peak was shaved by during the last call.
    float getLastClipDb() const noexcept { return lastClipDb; }

private:
    static float kneeFor (float softness) noexcept { return 1.0f - 0.5f * clampT (softness, 0.0f, 1.0f); }

    ClipSettings settings;
    Upsampler4x up[2];
    Downsampler4x down[2];
    FixedDelay dry[2];
    LinearSmoother drive, knee, wet;
    float lastClipDb = 0.0f;
};

} // namespace summit
