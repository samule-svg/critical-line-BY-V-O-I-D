// Summit Master - look-ahead true-peak brickwall limiter
//
// Gain path per sample m (all at base rate):
//   s[m]  = true-peak estimate around sample m (8x interpolated, both adjacent segments)
//   t[m]  = min(1, ceiling / s[m])                  target gain
//   r[m]  = instant attack / exponential release of t
//   h[m]  = min(r[m-L+1 .. m])                      sliding minimum (hold)
//   g[m]  = mean(h[m-L+1 .. m])                     box smoothing (attack ramp)
//   y[p]  = x[p] * g[p + L - 1]
// Because every h in the averaging window of g[p+L-1] covers sample p, g <= r[p],
// so the output never exceeds the ceiling (at the detection resolution).
#pragma once

#include "Oversampler.h"

namespace summit
{

struct LimiterSettings
{
    float inputGainDb = 0.0f;  // drive into the limiter
    float ceilingDb = -1.0f;
    float releaseMs = 120.0f;
};

class TruePeakLimiter
{
public:
    // 8x detection: worst-case inter-sample under-read ~0.17 dB at Nyquist,
    // vs ~0.69 dB for the 4x used by plain BS.1770 meters.
    static constexpr int kTpFactor = 8;
    // 32 taps/phase: accurate interpolation up to ~0.45 fs. Measured: a 12-tap/phase
    // detector let full-band noise overshoot the ceiling by ~0.1-0.2 dB more.
    static constexpr int kTpTaps = 257;  // (257-1)/2 = 128 high-rate samples -> 16 base samples
    static constexpr double kTpBeta = 10.0;
    // Gain modulation itself creates small new inter-sample peaks; detect slightly
    // below the ceiling so program material stays under it.
    static constexpr float kSafetyMarginDb = 0.05f;
    static constexpr double kLookaheadMs = 1.5;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        L = std::max (1, (int) std::lround (kLookaheadMs * 0.001 * fs));
        tpDelay = (kTpTaps - 1) / 2 / kTpFactor;

        for (int ch = 0; ch < 2; ++ch)
        {
            tp[ch].prepare (kTpFactor, kTpTaps, kTpBeta);
            // Audio has to line up with the detector (tpDelay) plus the look-ahead (L-1)
            audio[ch].prepare (tpDelay + L - 1);
        }
        minBuf.assign ((size_t) L, 1.0f);
        minIdx.assign ((size_t) L, 0);
        boxBuf.assign ((size_t) L, 1.0);
        reset();
        inGain.reset (fs, 0.03, dbToGain (settings.inputGainDb));
        applySettings();
    }

    void reset()
    {
        for (int ch = 0; ch < 2; ++ch) { tp[ch].reset(); audio[ch].clear(); }
        prevSeg = 0.0f;
        rel = 1.0f;
        dqHead = dqTail = 0; dqSize = 0;
        counter = 0;
        std::fill (boxBuf.begin(), boxBuf.end(), 1.0);
        boxSum = (double) L;
        boxPos = 0;
        boxRecalc = 0;
        lastGrDb = 0.0f;
    }

    int getLatency() const noexcept { return tpDelay + L - 1; }

    void setSettings (const LimiterSettings& s) noexcept
    {
        settings = s;
        applySettings();
    }

    void process (float* Lp, float* Rp, int n) noexcept
    {
        float minG = 1.0f;
        for (int i = 0; i < n; ++i)
        {
            const float ig = inGain.next();
            const float xl = Lp[i] * ig, xr = Rp[i] * ig;

            // ---- detector: true peak of the segment [m, m+1], m = now - tpDelay
            float ol[kTpFactor], orr[kTpFactor];
            tp[0].process (xl, ol);
            tp[1].process (xr, orr);
            float seg = 0.0f;
            for (int p = 0; p < kTpFactor; ++p)
                seg = std::max (seg, std::max (std::abs (ol[p]), std::abs (orr[p])));
            // phase 0 of the current call is sample m; phases 1..F-1 lie between m and m+1.
            // Sample m is also bordered by the previous segment [m-1, m].
            const float s = std::max (seg, prevSeg);
            prevSeg = seg;

            const float t = s > detectThresh ? detectThresh / s : 1.0f;

            // ---- release (instant attack)
            rel = t < rel ? t : t + relCoef * (rel - t);

            // ---- sliding minimum over L samples (monotonic deque in ring buffers)
            const float h = pushMin (rel);

            // ---- box average over L samples
            boxSum += (double) h - boxBuf[(size_t) boxPos];
            boxBuf[(size_t) boxPos] = h;
            if (++boxPos == L) boxPos = 0;
            if (++boxRecalc >= 1 << 16) // periodically remove accumulated rounding error
            {
                boxRecalc = 0;
                boxSum = 0.0;
                for (double v : boxBuf) boxSum += v;
            }
            float g = (float) (boxSum / (double) L);
            g = std::min (g, 1.0f);
            minG = std::min (minG, g);

            // ---- apply to delayed audio, with a final sample-peak safety clip
            const float yl = audio[0].process (xl) * g;
            const float yr = audio[1].process (xr) * g;
            Lp[i] = clampT (yl, -ceiling, ceiling);
            Rp[i] = clampT (yr, -ceiling, ceiling);
        }
        lastGrDb = -gainToDb (minG, -150.0f);
    }

    float getLastGainReductionDb() const noexcept { return lastGrDb; }

private:
    void applySettings() noexcept
    {
        ceiling = dbToGain (clampT (settings.ceilingDb, -24.0f, 0.0f));
        detectThresh = ceiling * dbToGain (-kSafetyMarginDb);
        relCoef = (float) std::exp (-1.0 / (std::max (1.0f, settings.releaseMs) * 0.001 * fs));
        inGain.setTarget (dbToGain (clampT (settings.inputGainDb, -12.0f, 36.0f)));
    }

    // Monotonic deque for the sliding-window minimum. Capacity L.
    float pushMin (float v) noexcept
    {
        // 1) drop the front if it falls out of the window [counter-L+1, counter].
        //    This must happen BEFORE pushing, otherwise the ring can hold L+1 items.
        if (dqSize > 0 && counter - minIdx[(size_t) dqHead] >= (int64_t) L)
        {
            dqHead = (dqHead + 1 == L) ? 0 : dqHead + 1;
            --dqSize;
        }
        // 2) pop from back while back >= v
        while (dqSize > 0)
        {
            const int back = (dqTail == 0 ? L : dqTail) - 1;
            if (minBuf[(size_t) back] >= v) { dqTail = back; --dqSize; }
            else break;
        }
        minBuf[(size_t) dqTail] = v;
        minIdx[(size_t) dqTail] = counter;
        dqTail = (dqTail + 1 == L) ? 0 : dqTail + 1;
        ++dqSize;
        ++counter;
        return minBuf[(size_t) dqHead];
    }

    double fs = 44100.0;
    LimiterSettings settings;
    int L = 64, tpDelay = 6;
    float ceiling = 0.89f, detectThresh = 0.88f, relCoef = 0.99f, rel = 1.0f, prevSeg = 0.0f, lastGrDb = 0.0f;

    Upsampler tp[2];
    FixedDelay audio[2];
    LinearSmoother inGain;

    std::vector<float> minBuf;
    std::vector<int64_t> minIdx;
    int dqHead = 0, dqTail = 0, dqSize = 0;
    int64_t counter = 0;

    std::vector<double> boxBuf;
    double boxSum = 0.0;
    int boxPos = 0, boxRecalc = 0;
};

} // namespace summit
