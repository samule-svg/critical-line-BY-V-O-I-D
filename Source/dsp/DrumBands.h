// Critical Line - 3-band drum shaper for full mixes
//
//   KICK  (below xLow)  |  SNARE / BODY (xLow .. xHigh)  |  HATS / AIR (above xHigh)
//
// Linkwitz-Riley 4th-order crossover. The low band is passed through the same
// LR4 split at xHigh and re-summed (an exact all-pass) so all three bands share
// the same phase: with every control at neutral the bands sum back to a flat
// magnitude response.
//
// Each band has a stereo-linked transient designer (attack / sustain), a gain,
// and a solo. Solo and gain changes are smoothed (click-free).
#pragma once

#include "DspUtils.h"

namespace summit
{

struct DrumBandSettings
{
    float attack = 0.0f;  // -1 .. +1 (GUI shows -100 .. +100 %)
    float sustain = 0.0f; // -1 .. +1
    float gainDb = 0.0f;  // -12 .. +12
    bool solo = false;
};

struct DrumSettings
{
    float xLowHz = 150.0f;   // kick / snare split
    float xHighHz = 5000.0f; // snare / hats split
    DrumBandSettings band[3];
};

//==============================================================================
// Transient designer for one band. Envelopes are peak followers fed by a short
// peak-hold so that low-frequency waveforms (a 50 Hz kick) don't produce an
// envelope that ripples every half cycle, which would turn into distortion.
class TransientShaper
{
public:
    static constexpr float kSustainScale = 1.5f;
    static constexpr float kNewHitDb = 3.0f; // fast-vs-slow envelope gap that counts as a new hit

    struct Times { double fastAtkMs, slowAtkMs, relMs, longRelMs, smoothMs; };

    void prepare (double sampleRate, const Times& t)
    {
        fs = sampleRate;
        auto coef = [&] (double ms) { return (float) std::exp (-1.0 / (std::max (0.01, ms) * 0.001 * fs)); };
        aFast = coef (t.fastAtkMs);
        aSlow = coef (t.slowAtkMs);
        rel = coef (t.relMs);
        relLong = coef (t.longRelMs);
        smooth = coef (t.smoothMs);
        holdRel = coef (t.relMs);
        reset();
    }

    // Hold length should cover at least half a period of the band's lowest frequency.
    void setHoldSeconds (double s) noexcept { holdLen = std::max (1, (int) std::lround (s * fs)); }

    void reset() noexcept { envF = envS = envL = held = 0.0f; gainDb = 0.0f; holdCount = 0; }

    // e = detector input (>= 0). Returns the smoothed gain change in dB.
    float process (float e, float attackAmt, float sustainAmt) noexcept
    {
        // peak-hold front end
        if (e >= held) { held = e; holdCount = holdLen; }
        else if (holdCount > 0) --holdCount;
        else held = std::max (e, held * holdRel);

        const float x = held;
        envF = x + (x > envF ? aFast : rel) * (envF - x);     // follows attacks quickly
        envS = x + (x > envS ? aSlow : rel) * (envS - x);     // follows attacks slowly
        envL = x + (x > envL ? aFast : relLong) * (envL - x); // releases slowly

        float g = 0.0f;
        if (envF > 1e-5f) // below -100 dBFS: no processing (avoid shaping noise)
        {
            constexpr float toDb = 8.685889638f; // 20 / ln(10)
            const float lF = std::log (envF);
            const float attackDiff  = std::max (0.0f, (lF - std::log (std::max (envS, 1e-9f))) * toDb);
            // A new hit re-anchors the sustain detector. Otherwise, with hits closer
            // together than the long release (any normal tempo), the previous hit's tail
            // would be measured against the new hit and its attack treated as "sustain".
            if (attackDiff > kNewHitDb)
                envL = envF;
            const float sustainDiff = std::max (0.0f, (std::log (std::max (envL, 1e-9f)) - lF) * toDb);
            g = clampT (attackAmt * attackDiff + sustainAmt * kSustainScale * sustainDiff, -24.0f, 18.0f);
        }
        gainDb = g + smooth * (gainDb - g);
        return gainDb;
    }

private:
    double fs = 44100.0;
    float aFast = 0, aSlow = 0, rel = 0, relLong = 0, smooth = 0, holdRel = 0;
    float envF = 0, envS = 0, envL = 0, held = 0, gainDb = 0;
    int holdLen = 1, holdCount = 0;
};

//==============================================================================
class DrumBands
{
public:
    static constexpr int kNumBands = 3;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        glide = (float) std::exp (-32.0 / (0.04 * fs));
        curLow = clampedLow(); curHigh = clampedHigh();
        updateCoeffs();

        // fast attack, slow attack, release, long release (sustain detector), gain smoothing (ms)
        shaper[0].prepare (fs, { 1.0, 25.0, 60.0, 1200.0, 2.0 });  // kick
        shaper[1].prepare (fs, { 0.5, 15.0, 40.0,  800.0, 1.0 });  // snare / body
        shaper[2].prepare (fs, { 0.2,  8.0, 25.0,  400.0, 0.5 });  // hats / air
        updateHolds();

        for (int b = 0; b < kNumBands; ++b)
        {
            gain[b].reset (fs, 0.03, dbToGain (settings.band[b].gainDb));
            audible[b].reset (fs, 0.02, bandAudible (b) ? 1.0f : 0.0f);
        }
        reset();
    }

    void reset()
    {
        for (auto& ch : xo) for (auto& f : ch) f.reset();
        for (auto& s : shaper) s.reset();
    }

    void setSettings (const DrumSettings& s) noexcept
    {
        settings = s;
        for (int b = 0; b < kNumBands; ++b)
        {
            gain[b].setTarget (dbToGain (clampT (s.band[b].gainDb, -24.0f, 24.0f)));
            audible[b].setTarget (bandAudible (b) ? 1.0f : 0.0f);
        }
    }

    // Band split only (no shaping), used by tests.
    void split (float x, int ch, float out[kNumBands]) noexcept
    {
        auto& f = xo[ch];
        const float lo = f[1].process (f[0].process (x));  // LP @ xLow
        const float rest = f[3].process (f[2].process (x)); // HP @ xLow
        out[1] = f[5].process (f[4].process (rest));      // LP @ xHigh
        out[2] = f[7].process (f[6].process (rest));      // HP @ xHigh
        // phase-match the low band: LP + HP at xHigh == all-pass
        out[0] = f[9].process (f[8].process (lo)) + f[11].process (f[10].process (lo));
    }

    void process (float* L, float* R, int n) noexcept
    {
        float act[kNumBands] = { 0, 0, 0 };
        for (int start = 0; start < n; start += 32)
        {
            const int m = std::min (32, n - start);
            stepCrossover();
            for (int i = start; i < start + m; ++i)
            {
                float bl[kNumBands], br[kNumBands];
                split (L[i], 0, bl);
                split (R[i], 1, br);
                float yl = 0.0f, yr = 0.0f;
                for (int b = 0; b < kNumBands; ++b)
                {
                    const auto& bs = settings.band[b];
                    const float e = std::max (std::abs (bl[b]), std::abs (br[b]));
                    const float gDb = shaper[b].process (e, clampT (bs.attack, -1.0f, 1.0f), clampT (bs.sustain, -1.0f, 1.0f));
                    if (std::abs (gDb) > std::abs (act[b])) act[b] = gDb;
                    const float g = dbToGain (gDb) * gain[b].next() * audible[b].next();
                    yl += bl[b] * g;
                    yr += br[b] * g;
                }
                L[i] = yl;
                R[i] = yr;
            }
        }
        for (int b = 0; b < kNumBands; ++b) lastActivity[b] = act[b];
    }

    // Largest transient gain change (signed dB) per band during the last call.
    float getActivityDb (int band) const noexcept { return lastActivity[band]; }

private:
    bool anySolo() const noexcept { return settings.band[0].solo || settings.band[1].solo || settings.band[2].solo; }
    bool bandAudible (int b) const noexcept { return ! anySolo() || settings.band[b].solo; }

    float clampedLow() const noexcept { return clampT (settings.xLowHz, 30.0f, 500.0f); }
    float clampedHigh() const noexcept
    {
        // keep the bands at least ~1.5 octaves apart so the crossovers don't overlap
        return clampT (std::max (settings.xHighHz, clampedLow() * 3.0f), 600.0f, (float) (fs * 0.45));
    }

    void stepCrossover() noexcept
    {
        const float tL = clampedLow(), tH = clampedHigh();
        if (sameValue (tL, curLow) && sameValue (tH, curHigh))
            return;
        auto gl = [this] (float c, float t)
        {
            const float v = std::exp (std::log (t) + (std::log (c) - std::log (t)) * glide);
            return std::abs (v - t) < t * 1e-4f ? t : v;
        };
        curLow = gl (curLow, tL);
        curHigh = gl (curHigh, tH);
        updateCoeffs();
        updateHolds();
    }

    void updateCoeffs() noexcept
    {
        constexpr double q = 0.70710678; // two Butterworth sections = LR4
        const auto lpL = BiquadCoeffs::lowPass (fs, curLow, q), hpL = BiquadCoeffs::highPass (fs, curLow, q);
        const auto lpH = BiquadCoeffs::lowPass (fs, curHigh, q), hpH = BiquadCoeffs::highPass (fs, curHigh, q);
        for (auto& f : xo)
        {
            f[0].setCoeffs (lpL); f[1].setCoeffs (lpL);
            f[2].setCoeffs (hpL); f[3].setCoeffs (hpL);
            f[4].setCoeffs (lpH); f[5].setCoeffs (lpH);
            f[6].setCoeffs (hpH); f[7].setCoeffs (hpH);
            f[8].setCoeffs (lpH); f[9].setCoeffs (lpH);
            f[10].setCoeffs (hpH); f[11].setCoeffs (hpH);
        }
    }

    void updateHolds() noexcept
    {
        shaper[0].setHoldSeconds (0.6 / 40.0);     // kick band reaches down to ~40 Hz
        shaper[1].setHoldSeconds (0.6 / curLow);   // just over half a period of the band's lowest frequency
        shaper[2].setHoldSeconds (0.6 / curHigh);
    }

    double fs = 44100.0;
    float glide = 0.9f, curLow = 150.0f, curHigh = 5000.0f;
    DrumSettings settings;
    Biquad xo[2][12];
    TransientShaper shaper[kNumBands];
    LinearSmoother gain[kNumBands], audible[kNumBands];
    float lastActivity[kNumBands] = { 0, 0, 0 };
};

} // namespace summit
