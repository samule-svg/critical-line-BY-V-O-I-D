// Summit Master - ITU-R BS.1770-4 / EBU R128 loudness meter
// Momentary (400 ms), short-term (3 s), integrated (gated) and loudness range is not included.
#pragma once

#include "Oversampler.h"
#include <array>

namespace summit
{

class LoudnessMeter
{
public:
    static constexpr float kSilence = -150.0f;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        blockLen = std::max (1, (int) std::lround (fs * 0.1));

        // K-weighting coefficients for any sample rate (same derivation as libebur128)
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (kPi * f0 / fs);
            const double Vh = std::pow (10.0, G / 20.0);
            const double Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            BiquadCoeffs c;
            c.b0 = (Vh + Vb * K / Q + K * K) / a0;
            c.b1 = 2.0 * (K * K - Vh) / a0;
            c.b2 = (Vh - Vb * K / Q + K * K) / a0;
            c.a1 = 2.0 * (K * K - 1.0) / a0;
            c.a2 = (1.0 - K / Q + K * K) / a0;
            for (auto& f : pre) f.setCoeffs (c);
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (kPi * f0 / fs);
            const double a0 = 1.0 + K / Q + K * K;
            BiquadCoeffs c;
            c.b0 = 1.0; c.b1 = -2.0; c.b2 = 1.0;
            c.a1 = 2.0 * (K * K - 1.0) / a0;
            c.a2 = (1.0 - K / Q + K * K) / a0;
            for (auto& f : rlb) f.setCoeffs (c);
        }
        resetAll();
    }

    void resetAll()
    {
        for (auto& f : pre) f.reset();
        for (auto& f : rlb) f.reset();
        blockAcc = 0.0;
        blockFill = 0;
        blocks.fill (0.0);
        blockCount = 0;
        blockWrite = 0;
        resetIntegrated();
        momentary = shortTerm = kSilence;
    }

    void resetIntegrated()
    {
        hist.fill (0.0);
        histCount.fill (0);
        integrated = kSilence;
    }

    void process (const float* L, const float* R, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const double l = rlb[0].process (pre[0].process (L[i]));
            const double r = rlb[1].process (pre[1].process (R[i]));
            blockAcc += l * l + r * r; // channel weights G = 1.0 for L/R
            if (++blockFill == blockLen)
                finishBlock();
        }
    }

    float getMomentary() const noexcept { return momentary; }
    float getShortTerm() const noexcept { return shortTerm; }
    float getIntegrated() const noexcept { return integrated; }

    static double energyToLufs (double e) { return e > 0.0 ? -0.691 + 10.0 * std::log10 (e) : (double) kSilence; }

private:
    static constexpr int kMaxBlocks = 30;  // 3 s of 100 ms blocks
    static constexpr int kHistBins = 1000; // -70 .. +30 LUFS in 0.1 LU bins
    static constexpr double kHistMin = -70.0, kHistStep = 0.1;

    void finishBlock() noexcept
    {
        const double e = blockAcc / (double) blockLen;
        blockAcc = 0.0;
        blockFill = 0;
        blocks[(size_t) blockWrite] = e;
        blockWrite = (blockWrite + 1) % kMaxBlocks;
        blockCount = std::min (blockCount + 1, kMaxBlocks + 1000000);

        momentary = blockCount >= 4 ? (float) energyToLufs (meanOfLast (4)) : kSilence;
        shortTerm = blockCount >= 30 ? (float) energyToLufs (meanOfLast (30)) : kSilence;

        // Integrated: gating blocks are the 400 ms windows with 75 % overlap,
        // i.e. exactly the momentary windows, one every 100 ms.
        if (blockCount >= 4)
        {
            const double eM = meanOfLast (4);
            const double lM = energyToLufs (eM);
            if (lM > kHistMin)
            {
                const int bin = clampT ((int) ((lM - kHistMin) / kHistStep), 0, kHistBins - 1);
                hist[(size_t) bin] += eM;
                histCount[(size_t) bin] += 1;
                updateIntegrated();
            }
        }
    }

    double meanOfLast (int k) const noexcept
    {
        double s = 0.0;
        for (int j = 1; j <= k; ++j)
            s += blocks[(size_t) ((blockWrite - j + kMaxBlocks * 2) % kMaxBlocks)];
        return s / k;
    }

    void updateIntegrated() noexcept
    {
        double eSum = 0.0; int64_t cnt = 0;
        for (int b = 0; b < kHistBins; ++b) { eSum += hist[(size_t) b]; cnt += histCount[(size_t) b]; }
        if (cnt == 0) { integrated = kSilence; return; }
        const double relGate = energyToLufs (eSum / (double) cnt) - 10.0;

        double eg = 0.0; int64_t cg = 0;
        for (int b = 0; b < kHistBins; ++b)
        {
            if (histCount[(size_t) b] == 0) continue;
            // mean loudness of the blocks in this bin decides the gate (accurate to << 0.1 LU)
            const double binL = energyToLufs (hist[(size_t) b] / (double) histCount[(size_t) b]);
            if (binL > relGate) { eg += hist[(size_t) b]; cg += histCount[(size_t) b]; }
        }
        integrated = cg > 0 ? (float) energyToLufs (eg / (double) cg) : kSilence;
    }

    double fs = 44100.0;
    int blockLen = 4410, blockFill = 0, blockCount = 0, blockWrite = 0;
    double blockAcc = 0.0;
    std::array<double, kMaxBlocks> blocks {};
    std::array<double, kHistBins> hist {};
    std::array<int64_t, kHistBins> histCount {};
    Biquad pre[2], rlb[2];
    float momentary = kSilence, shortTerm = kSilence, integrated = kSilence;
};

//==============================================================================
class TruePeakMeter
{
public:
    void prepare()
    {
        for (auto& u : up) u.prepare (8, 257, 10.0); // 8x, same as the limiter's detector
    }
    void reset() { for (auto& u : up) u.reset(); }

    // Returns the max true-peak (linear) of the block.
    float process (const float* L, const float* R, int n) noexcept
    {
        float pk = 0.0f, o[8];
        for (int i = 0; i < n; ++i)
        {
            up[0].process (L[i], o);
            for (float v : o) pk = std::max (pk, std::abs (v));
            up[1].process (R[i], o);
            for (float v : o) pk = std::max (pk, std::abs (v));
        }
        return pk;
    }

private:
    Upsampler up[2];
};

//==============================================================================
class CorrelationMeter
{
public:
    void prepare (double fs) { coef = (float) std::exp (-1.0 / (0.3 * fs)); lr = ll = rr = 0.0f; }
    void reset() { lr = ll = rr = 0.0f; }

    void process (const float* L, const float* R, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const float a = 1.0f - coef;
            lr = coef * lr + a * L[i] * R[i];
            ll = coef * ll + a * L[i] * L[i];
            rr = coef * rr + a * R[i] * R[i];
        }
        if (ll < 1e-20f) ll = 0.0f; // flush tiny values (denormal guard)
        if (rr < 1e-20f) rr = 0.0f;
        if (std::abs (lr) < 1e-20f) lr = 0.0f;
    }

    // +1 = mono, 0 = uncorrelated, -1 = out of phase. Silence reads +1.
    float get() const noexcept
    {
        const float d = std::sqrt (ll * rr);
        return d > 1e-12f ? clampT (lr / d, -1.0f, 1.0f) : 1.0f;
    }

private:
    float coef = 0.999f, lr = 0.0f, ll = 0.0f, rr = 0.0f;
};

} // namespace summit
