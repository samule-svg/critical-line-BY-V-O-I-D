// Critical Line - DSP utilities (dependency-free)
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
 #include <xmmintrin.h>
 #define SUMMIT_X86_FTZ 1
#endif

namespace summit
{
// Exact equality for floats, where exact is what's meant (a value unchanged, a switch fully off).
// Spelled out so -Wfloat-equal doesn't flag the deliberate cases.
template <typename T>
inline bool sameValue (T a, T b) noexcept { return std::equal_to<T>() (a, b); }

//==============================================================================
// Enables flush-to-zero / denormals-are-zero for the scope (restores on exit).
// Decaying filter tails otherwise produce denormal numbers that are 10-100x
// slower to process on many CPUs.
class ScopedFlushDenormals
{
public:
    ScopedFlushDenormals() noexcept
    {
       #if SUMMIT_X86_FTZ
        prev = _mm_getcsr();
        _mm_setcsr ((unsigned int) (prev | 0x8040u)); // FTZ (bit 15) | DAZ (bit 6)
       #elif defined(__aarch64__)
        uint64_t v;
        asm volatile ("mrs %0, fpcr" : "=r"(v));
        prev = v;
        v |= (1ull << 24); // FZ
        asm volatile ("msr fpcr, %0" : : "r"(v));
       #endif
    }
    ~ScopedFlushDenormals() noexcept
    {
       #if SUMMIT_X86_FTZ
        _mm_setcsr ((unsigned int) prev);
       #elif defined(__aarch64__)
        asm volatile ("msr fpcr, %0" : : "r"(prev));
       #endif
    }
    ScopedFlushDenormals (const ScopedFlushDenormals&) = delete;
    ScopedFlushDenormals& operator= (const ScopedFlushDenormals&) = delete;

private:
    uint64_t prev = 0;
};

constexpr double kPi = 3.14159265358979323846;

inline float dbToGain (float db) noexcept { return std::exp (db * 0.11512925464970229f); } // ln(10)/20
inline float gainToDb (float g, float floorDb = -150.0f) noexcept
{
    return g > 0.0f ? std::max (floorDb, 20.0f * std::log10 (g)) : floorDb;
}

template <typename T>
inline T clampT (T v, T lo, T hi) noexcept { return v < lo ? lo : (v > hi ? hi : v); }

//==============================================================================
// Linear ramp smoother for gains / mix amounts (avoids zipper noise).
class LinearSmoother
{
public:
    void reset (double sampleRate, double rampSeconds, float initial) noexcept
    {
        rampLen = std::max (1, (int) std::lround (sampleRate * rampSeconds));
        current = target = initial;
        stepsLeft = 0;
        step = 0.0f;
    }

    void setTarget (float t) noexcept
    {
        if (sameValue (t, target))
            return;
        target = t;
        stepsLeft = rampLen;
        step = (target - current) / (float) rampLen;
    }

    void snapToTarget() noexcept { current = target; stepsLeft = 0; }

    float next() noexcept
    {
        if (stepsLeft > 0)
        {
            current += step;
            if (--stepsLeft == 0)
                current = target;
        }
        return current;
    }

    bool isSmoothing() const noexcept { return stepsLeft > 0; }
    float getCurrent() const noexcept { return current; }
    float getTarget() const noexcept { return target; }

private:
    float current = 0.0f, target = 0.0f, step = 0.0f;
    int rampLen = 1, stepsLeft = 0;
};

//==============================================================================
// Fixed integer delay line (used for latency compensation of dry paths).
class FixedDelay
{
public:
    void prepare (int delaySamples)
    {
        d = std::max (0, delaySamples);
        buf.assign ((size_t) d + 1, 0.0f);
        w = 0;
    }

    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); w = 0; }

    float process (float x) noexcept
    {
        if (d == 0)
            return x;
        buf[(size_t) w] = x;
        int r = (w + 1 == d + 1) ? 0 : w + 1;
        float y = buf[(size_t) r];
        w = r;
        return y;
    }

    int getDelay() const noexcept { return d; }

private:
    std::vector<float> buf;
    int d = 0, w = 0;
};

//==============================================================================
// Biquad, transposed direct form II, double precision state (important for
// low-frequency shelves on the master bus where float state adds noise).
struct BiquadCoeffs
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    static double safeFreq (double fs, double f) { return clampT (f, 1.0, fs * 0.49); }

    static BiquadCoeffs normalise (double b0, double b1, double b2, double a0, double a1, double a2)
    {
        BiquadCoeffs c;
        c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0;
        c.a1 = a1 / a0; c.a2 = a2 / a0;
        return c;
    }

    // RBJ Audio EQ Cookbook formulas
    static BiquadCoeffs lowShelf (double fs, double f, double q, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w0 = 2.0 * kPi * safeFreq (fs, f) / fs;
        const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * q), sA = 2.0 * std::sqrt (A) * alpha;
        return normalise (A * ((A + 1) - (A - 1) * cw + sA),
                          2 * A * ((A - 1) - (A + 1) * cw),
                          A * ((A + 1) - (A - 1) * cw - sA),
                          (A + 1) + (A - 1) * cw + sA,
                          -2 * ((A - 1) + (A + 1) * cw),
                          (A + 1) + (A - 1) * cw - sA);
    }

    static BiquadCoeffs highShelf (double fs, double f, double q, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w0 = 2.0 * kPi * safeFreq (fs, f) / fs;
        const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * q), sA = 2.0 * std::sqrt (A) * alpha;
        return normalise (A * ((A + 1) + (A - 1) * cw + sA),
                          -2 * A * ((A - 1) + (A + 1) * cw),
                          A * ((A + 1) + (A - 1) * cw - sA),
                          (A + 1) - (A - 1) * cw + sA,
                          2 * ((A - 1) - (A + 1) * cw),
                          (A + 1) - (A - 1) * cw - sA);
    }

    static BiquadCoeffs peak (double fs, double f, double q, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w0 = 2.0 * kPi * safeFreq (fs, f) / fs;
        const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
        return normalise (1 + alpha * A, -2 * cw, 1 - alpha * A,
                          1 + alpha / A, -2 * cw, 1 - alpha / A);
    }

    static BiquadCoeffs lowPass (double fs, double f, double q)
    {
        const double w0 = 2.0 * kPi * safeFreq (fs, f) / fs;
        const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
        return normalise ((1 - cw) / 2, 1 - cw, (1 - cw) / 2,
                          1 + alpha, -2 * cw, 1 - alpha);
    }

    static BiquadCoeffs highPass (double fs, double f, double q)
    {
        const double w0 = 2.0 * kPi * safeFreq (fs, f) / fs;
        const double cw = std::cos (w0), alpha = std::sin (w0) / (2.0 * q);
        return normalise ((1 + cw) / 2, -(1 + cw), (1 + cw) / 2,
                          1 + alpha, -2 * cw, 1 - alpha);
    }

    // Magnitude response, used by tests and the GUI EQ curve.
    double magnitudeAt (double fs, double f) const
    {
        const double w = 2.0 * kPi * f / fs;
        const double cr1 = std::cos (w), ci1 = -std::sin (w);
        const double cr2 = std::cos (2 * w), ci2 = -std::sin (2 * w);
        const double nr = b0 + b1 * cr1 + b2 * cr2, ni = b1 * ci1 + b2 * ci2;
        const double dr = 1 + a1 * cr1 + a2 * cr2, di = a1 * ci1 + a2 * ci2;
        return std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
    }
};

class Biquad
{
public:
    void setCoeffs (const BiquadCoeffs& coeffs) noexcept { c = coeffs; }
    void reset() noexcept { z1 = z2 = 0.0; }

    float process (float xf) noexcept
    {
        const double x = xf;
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return (float) y;
    }

private:
    BiquadCoeffs c;
    double z1 = 0.0, z2 = 0.0;
};

} // namespace summit
