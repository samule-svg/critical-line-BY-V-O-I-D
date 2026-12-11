// Critical Line - stereo-linked feed-forward "glue" compressor
#pragma once

#include "DspUtils.h"

namespace summit
{

struct CompSettings
{
    float thresholdDb = -12.0f;
    float ratio = 2.0f;
    float attackMs = 30.0f;
    float releaseMs = 200.0f;
    float kneeDb = 6.0f;
    float makeupDb = 0.0f;
    float mix = 1.0f;          // 0..1 parallel blend
    float scHpfHz = 90.0f;     // detector high-pass; <= 20 Hz = off
};

class GlueCompressor
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        envDb = 0.0f;
        makeup.reset (fs, 0.03, dbToGain (settings.makeupDb));
        mix.reset (fs, 0.03, settings.mix);
        for (auto& f : scFilter) f.reset();
        applySettings();
    }

    void reset()
    {
        envDb = 0.0f;
        for (auto& f : scFilter) f.reset();
    }

    void setSettings (const CompSettings& s) noexcept
    {
        settings = s;
        applySettings();
    }

    // Static gain curve (dB in -> dB out). Public for tests / GUI.
    static float gainComputer (float x, float T, float R, float W) noexcept
    {
        const float over = x - T;
        if (W > 0.0f && 2.0f * std::abs (over) <= W)
        {
            const float t = over + W * 0.5f;
            return x + (1.0f / R - 1.0f) * t * t / (2.0f * W);
        }
        return over <= 0.0f ? x : T + over / R;
    }

    void process (float* L, float* R, int n) noexcept
    {
        float maxGr = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float dl = L[i], dr = R[i];

            float sl = dl, sr = dr;
            if (scOn)
            {
                sl = scFilter[0].process (sl);
                sr = scFilter[1].process (sr);
            }
            const float link = std::max (std::abs (sl), std::abs (sr));
            const float xG = gainToDb (link, -150.0f);
            const float yG = gainComputer (xG, settings.thresholdDb, ratio, knee);
            const float xL = xG - yG; // desired gain reduction (>= 0)

            // Smooth in the log domain (decoupled attack / release)
            const float c = xL > envDb ? attCoef : relCoef;
            envDb = xL + c * (envDb - xL);
            if (envDb < 1e-9f) envDb = 0.0f; // avoid denormal tails

            maxGr = std::max (maxGr, envDb);
            const float g = dbToGain (-envDb) * makeup.next();
            const float m = mix.next();
            L[i] = dl + m * (dl * g - dl);
            R[i] = dr + m * (dr * g - dr);
        }
        lastGrDb = maxGr;
    }

    float getLastGainReductionDb() const noexcept { return lastGrDb; }

private:
    void applySettings() noexcept
    {
        ratio = std::max (1.0f, settings.ratio);
        knee = std::max (0.0f, settings.kneeDb);
        attCoef = (float) std::exp (-1.0 / (std::max (0.05f, settings.attackMs) * 0.001 * fs));
        relCoef = (float) std::exp (-1.0 / (std::max (1.0f, settings.releaseMs) * 0.001 * fs));
        makeup.setTarget (dbToGain (settings.makeupDb));
        mix.setTarget (clampT (settings.mix, 0.0f, 1.0f));
        const bool newScOn = settings.scHpfHz > 20.0f;
        if (newScOn && ! scOn)
            for (auto& f : scFilter) f.reset();
        scOn = newScOn;
        if (scOn)
        {
            const auto c = BiquadCoeffs::highPass (fs, settings.scHpfHz, 0.7071);
            for (auto& f : scFilter) f.setCoeffs (c);
        }
    }

    double fs = 44100.0;
    CompSettings settings;
    float ratio = 2.0f, knee = 6.0f, attCoef = 0.0f, relCoef = 0.0f;
    float envDb = 0.0f, lastGrDb = 0.0f;
    bool scOn = false;
    Biquad scFilter[2];
    LinearSmoother makeup, mix;
};

} // namespace summit
