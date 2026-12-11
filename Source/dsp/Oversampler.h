// Critical Line - 4x polyphase FIR oversampler (linear phase, Kaiser-windowed sinc)
#pragma once

#include "DspUtils.h"

namespace summit
{

inline double besselI0 (double x)
{
    double sum = 1.0, term = 1.0;
    const double q = x * x / 4.0;
    for (int k = 1; k < 64; ++k)
    {
        term *= q / ((double) k * (double) k);
        sum += term;
        if (term < sum * 1e-17)
            break;
    }
    return sum;
}

// Designs an N-tap lowpass at the oversampled rate with cutoff at the base-rate
// Nyquist. Gain is normalised so each polyphase branch has unity DC gain
// (i.e. the zero-stuffing loss is compensated).
inline std::vector<double> designInterpolationFilter (int numTaps, double kaiserBeta, int factor = 4)
{
    std::vector<double> h ((size_t) numTaps);
    const double M = (numTaps - 1) / 2.0;
    const double fc = 0.5 / factor; // cycles/sample at the high rate == base Nyquist
    const double i0b = besselI0 (kaiserBeta);
    for (int j = 0; j < numTaps; ++j)
    {
        const double t = j - M;
        const double x = 2.0 * fc * t;
        const double sinc = (std::abs (x) < 1e-12) ? 1.0 : std::sin (kPi * x) / (kPi * x);
        const double r = (j - M) / M;
        const double win = besselI0 (kaiserBeta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
        h[(size_t) j] = factor * 2.0 * fc * sinc * win; // x factor = zero-stuffing gain
    }
    return h;
}

//==============================================================================
// Polyphase upsampler: 1 input sample -> F output samples (F <= 16).
// Group delay (numTaps-1)/2 samples at the high rate. numTaps should be odd.
class Upsampler
{
public:
    static constexpr int kMaxFactor = 16;

    void prepare (int factorIn, int numTaps, double beta)
    {
        F = clampT (factorIn, 1, kMaxFactor);
        h = designInterpolationFilter (numTaps, beta, F);
        N = numTaps;
        histLen = (N + F - 1) / F + 1;
        hist.assign ((size_t) histLen * 2, 0.0f); // doubled buffer -> contiguous reads
        pos = 0;
        // Split into polyphase branches: phase p uses taps h[p + F*i]
        for (int p = 0; p < kMaxFactor; ++p)
        {
            phase[p].clear();
            if (p < F)
                for (int j = p; j < N; j += F)
                    phase[p].push_back ((float) h[(size_t) j]);
        }
    }

    void reset() { std::fill (hist.begin(), hist.end(), 0.0f); pos = 0; }

    int getFactor() const noexcept { return F; }
    // Latency in high-rate samples
    int latencyHighRate() const noexcept { return (N - 1) / 2; }

    void process (float x, float* out) noexcept
    {
        // newest sample at index pos (and mirrored at pos + histLen)
        pos = (pos == 0) ? histLen - 1 : pos - 1;
        hist[(size_t) pos] = x;
        hist[(size_t) (pos + histLen)] = x;
        const float* xs = hist.data() + pos; // xs[i] = x[n - i]
        for (int p = 0; p < F; ++p)
        {
            const auto& c = phase[p];
            float acc = 0.0f;
            for (size_t i = 0; i < c.size(); ++i)
                acc += c[i] * xs[i];
            out[p] = acc;
        }
    }

private:
    std::vector<double> h;
    std::vector<float> phase[kMaxFactor];
    std::vector<float> hist;
    int F = 4, N = 0, histLen = 0, pos = 0;
};

// 4x convenience wrapper used by the saturator
class Upsampler4x : public Upsampler
{
public:
    void prepare (int numTaps, double beta) { Upsampler::prepare (4, numTaps, beta); }
    int latency4x() const noexcept { return latencyHighRate(); }
};

//==============================================================================
// Downsampler: 4 input samples (4x rate) -> 1 output sample.
// The output is taken at phase 0 so that the total up+down delay is an
// integer number of base-rate samples: (numTaps - 1) / 4 when numTaps = 4m + 1.
class Downsampler4x
{
public:
    void prepare (int numTaps, double beta)
    {
        auto hd = designInterpolationFilter (numTaps, beta);
        N = numTaps;
        h.resize ((size_t) N);
        for (int j = 0; j < N; ++j)
            h[(size_t) j] = (float) (hd[(size_t) j] * 0.25); // undo interpolation gain
        hist.assign ((size_t) N * 2, 0.0f);
        pos = 0;
    }

    void reset() { std::fill (hist.begin(), hist.end(), 0.0f); pos = 0; }

    int latency4x() const noexcept { return (N - 1) / 2; }

    float process (const float* in4) noexcept
    {
        push (in4[0]);
        const float* xs = hist.data() + pos; // xs[j] = v[k - j]
        float acc = 0.0f;
        for (int j = 0; j < N; ++j)
            acc += h[(size_t) j] * xs[j];
        push (in4[1]);
        push (in4[2]);
        push (in4[3]);
        return acc;
    }

private:
    void push (float v) noexcept
    {
        pos = (pos == 0) ? N - 1 : pos - 1;
        hist[(size_t) pos] = v;
        hist[(size_t) (pos + N)] = v;
    }

    std::vector<float> h, hist;
    int N = 0, pos = 0;
};

} // namespace summit
