// Offline test-suite for the Critical Line DSP engine (no JUCE needed).
// Build: g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror test_engine.cpp
#include "../Source/dsp/MasteringEngine.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <random>
#include <string>

using namespace summit;

// GCC defines __SANITIZE_ADDRESS__; clang only has __has_feature (which GCC's
// preprocessor can't parse inside a combined #if, hence the nesting).
#if defined(__SANITIZE_ADDRESS__)
 #define SUMMIT_UNDER_SANITIZER 1
#elif defined(__has_feature)
 #if __has_feature(address_sanitizer)
  #define SUMMIT_UNDER_SANITIZER 1
 #endif
#endif
#ifndef SUMMIT_UNDER_SANITIZER
 #define SUMMIT_UNDER_SANITIZER 0
#endif

static int failures = 0, passes = 0;
#define CHECK(cond, ...) do { if (cond) { ++passes; } else { ++failures; std::printf ("  FAIL %s:%d: ", __FILE__, __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static double goertzelDb (const std::vector<float>& x, size_t start, size_t len, double f, double fs)
{
    // amplitude of sinusoid at f (dB re 1.0 peak), Hann-free but integer-cycle friendly
    double re = 0, im = 0;
    for (size_t i = 0; i < len; ++i)
    {
        const double ph = 2 * kPi * f * (double) i / fs;
        re += x[start + i] * std::cos (ph);
        im -= x[start + i] * std::sin (ph);
    }
    const double amp = 2.0 * std::sqrt (re * re + im * im) / (double) len;
    return 20 * std::log10 (std::max (amp, 1e-15));
}

static std::vector<float> sine (double f, double fs, size_t n, double ampDb, double phase = 0)
{
    std::vector<float> v (n);
    const double a = std::pow (10.0, ampDb / 20.0);
    for (size_t i = 0; i < n; ++i) v[i] = (float) (a * std::sin (2 * kPi * f * (double) i / fs + phase));
    return v;
}

static EngineSettings neutral()
{
    EngineSettings s;
    s.eqOn = true; s.compOn = false; s.sat.enabled = false; s.widthOn = true; s.limiterOn = true;
    s.limiter.ceilingDb = 0.0f; s.limiter.inputGainDb = 0.0f;
    s.comp.scHpfHz = 20.0f;
    return s;
}

static void runEngine (MasteringEngine& e, std::vector<float>& L, std::vector<float>& R, int block = 512)
{
    for (size_t i = 0; i < L.size(); i += (size_t) block)
    {
        const int n = (int) std::min<size_t> ((size_t) block, L.size() - i);
        e.process (L.data() + i, R.data() + i, n);
    }
}

// Random numbers that are the same on every platform. std::mt19937's output is fixed by the
// standard, but the distributions (uniform_real_distribution, normal_distribution) are not:
// MSVC, libstdc++ and libc++ each produce different values, so the test signals (and their
// measured crest factors) would differ from one compiler to the next.
struct PortableUniform
{
    float lo, hi;
    PortableUniform (float a, float b) : lo (a), hi (b) {}
    float operator() (std::mt19937& r) const { return lo + (hi - lo) * (float) ((double) (r() >> 8) / 16777216.0); }
};
struct PortableNormal   // Box-Muller from the raw generator
{
    float mean, sd;
    bool hasSpare = false;
    double spare = 0.0;
    PortableNormal (float m, float s) : mean (m), sd (s) {}
    float operator() (std::mt19937& r)
    {
        if (hasSpare) { hasSpare = false; return mean + sd * (float) spare; }
        double u1 = 0.0;
        while (u1 <= 1.0e-12) u1 = (double) r() / 4294967296.0;
        const double u2 = (double) r() / 4294967296.0, mag = std::sqrt (-2.0 * std::log (u1));
        spare = mag * std::sin (6.283185307179586 * u2);
        hasSpare = true;
        return mean + sd * (float) (mag * std::cos (6.283185307179586 * u2));
    }
};

static void writeRaw (const std::string& name, const std::vector<float>& v)
{
    // raw float dumps for optional external analysis, in the system's temp folder
    // (no std::filesystem: it needs macOS 10.15, and the plugin supports 10.13)
    const char* dir = std::getenv ("TMPDIR");
    if (dir == nullptr) dir = std::getenv ("TEMP");
    std::ofstream f (std::string (dir != nullptr ? dir : ".") + "/" + name, std::ios::binary);
    f.write ((const char*) v.data(), (std::streamsize) (v.size() * sizeof (float)));
}

//==============================================================================
static void testBiquads()
{
    std::printf ("[biquads]\n");
    for (double fs : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        auto pk = BiquadCoeffs::peak (fs, 1000, 1.0, 6.0);
        CHECK (std::abs (20 * std::log10 (pk.magnitudeAt (fs, 1000)) - 6.0) < 0.01, "peak gain fs=%g", fs);
        auto ls = BiquadCoeffs::lowShelf (fs, 100, 0.7071, -4.0);
        CHECK (std::abs (20 * std::log10 (ls.magnitudeAt (fs, 10)) + 4.0) < 0.1, "lowshelf DC fs=%g", fs);
        CHECK (std::abs (20 * std::log10 (ls.magnitudeAt (fs, 100)) + 2.0) < 0.05, "lowshelf mid fs=%g", fs);
        auto hs = BiquadCoeffs::highShelf (fs, 10000, 0.7071, 3.0);
        CHECK (std::abs (20 * std::log10 (hs.magnitudeAt (fs, 10)) - 0.0) < 0.05, "highshelf low fs=%g", fs);
        auto hp = BiquadCoeffs::highPass (fs, 30, 0.7071);
        CHECK (std::abs (20 * std::log10 (hp.magnitudeAt (fs, 30)) + 3.01) < 0.05, "hp -3dB fs=%g", fs);
        // A 16 kHz high shelf at 22.05 kHz is above Nyquist: must be clamped, stay finite and stable
        auto hs2 = BiquadCoeffs::highShelf (fs, 16000, 0.7071, 6.0);
        CHECK (std::isfinite (hs2.b0) && std::abs (hs2.a2) < 1.0, "highshelf near nyquist stable fs=%g", fs);
    }
}

static void testEQ()
{
    std::printf ("[eq]\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        MasterEQ eq;
        EqSettings s; s.lowCutHz = 30; s.lowShelfDb = 2; s.midHz = 2500; s.midDb = -3; s.midQ = 1.2f; s.highShelfDb = 1.5f;
        eq.setSettings (s);
        eq.prepare (fs);
        for (double f : { 50.0, 200.0, 1000.0, 2500.0, 12000.0 })
        {
            auto L = sine (f, fs, (size_t) fs, -12), R = L;
            for (size_t i = 0; i < L.size(); i += 32) eq.process (L.data() + i, R.data() + i, (int) std::min<size_t> (32, L.size() - i));
            const size_t len = (size_t) (fs / 2);
            const double meas = goertzelDb (L, (size_t) (fs / 2), len, f, fs) + 12.0;
            const double expect = eq.responseDb (f);
            CHECK (std::abs (meas - expect) < 0.05, "EQ fs=%g f=%g measured %.3f expected %.3f", fs, f, meas, expect);
        }
        MasterEQ lc; EqSettings ls; ls.lowCutHz = 30; lc.setSettings (ls); lc.prepare (fs); // low cut alone
        float z[32] = {}, z2[32] = {}; lc.process (z, z2, 32);
        CHECK (std::abs (lc.responseDb (30) + 3.01) < 0.05, "lowcut -3dB@30Hz got %.2f", lc.responseDb (30));
        CHECK (lc.responseDb (15) < -23.0, "lowcut 24dB/oct: 15 Hz %.2f", lc.responseDb (15));
    }
}

static void testEqLowCutToggleClick()
{
    std::printf ("[eq low-cut toggle click]\n");
    const double fs = 48000;
    MasterEQ eq; EqSettings s; s.lowCutHz = 80; eq.setSettings (s); eq.prepare (fs);
    auto L = sine (60, fs, (size_t) fs * 2, -6), R = L;
    float maxJump = 0, prev = 0;
    for (size_t i = 0; i < L.size(); i += 32)
    {
        if (i == (size_t) fs) { s.lowCutHz = 20; eq.setSettings (s); }   // switch off mid-signal
        if (i == (size_t) (fs * 1.5)) { s.lowCutHz = 80; eq.setSettings (s); } // and back on
        eq.process (L.data() + i, R.data() + i, 32);
    }
    prev = L[999];
    for (size_t i = 1000; i < L.size(); ++i) { maxJump = std::max (maxJump, std::abs (L[i] - prev)); prev = L[i]; }
    const float sineMaxStep = (float) (0.5 * 2 * kPi * 60 / fs);
    CHECK (maxJump < sineMaxStep * 1.6f, "low-cut toggle discontinuity %.5f (sine slope %.5f)", maxJump, sineMaxStep);
}

static void testCompressor()
{
    std::printf ("[compressor]\n");
    // static curve
    CHECK (std::abs (GlueCompressor::gainComputer (-30, -20, 4, 0) + 30) < 1e-5, "below threshold");
    CHECK (std::abs (GlueCompressor::gainComputer (-4, -20, 4, 0) + 16) < 1e-5, "above threshold hard knee");
    CHECK (std::isfinite (GlueCompressor::gainComputer (-20, -20, 4, 0)), "knee=0 exactly at threshold is finite");
    // knee continuity
    const float a = GlueCompressor::gainComputer (-23.0001f, -20, 4, 6), b = GlueCompressor::gainComputer (-22.9999f, -20, 4, 6);
    CHECK (std::abs (a - b) < 1e-3, "knee continuity low edge");
    const float c = GlueCompressor::gainComputer (-17.0001f, -20, 4, 6), d = GlueCompressor::gainComputer (-16.9999f, -20, 4, 6);
    CHECK (std::abs (c - d) < 1e-3, "knee continuity high edge");

    // dynamic: steady sine at -6 dBFS, T=-20, R=4 -> ~ -16.5 dB peak
    const double fs = 48000;
    GlueCompressor comp;
    CompSettings cs; cs.thresholdDb = -20; cs.ratio = 4; cs.kneeDb = 0; cs.attackMs = 1; cs.releaseMs = 2000; cs.scHpfHz = 20; cs.mix = 1;
    comp.setSettings (cs);
    comp.prepare (fs);
    auto L = sine (1000, fs, (size_t) fs * 2, -6), R = L;
    comp.process (L.data(), R.data(), (int) L.size());
    const double out = goertzelDb (L, (size_t) fs, (size_t) fs, 1000, fs);
    CHECK (std::abs (out + 16.5) < 0.5, "steady-state comp level %.2f dB (expect -16.5)", out);

    // parallel mix 0 => output == input
    cs.mix = 0; comp.setSettings (cs); comp.prepare (fs);
    auto L2 = sine (1000, fs, 4800, -6), R2 = L2, ref = L2;
    comp.process (L2.data(), R2.data(), (int) L2.size());
    float maxd = 0; for (size_t i = 0; i < L2.size(); ++i) maxd = std::max (maxd, std::abs (L2[i] - ref[i]));
    CHECK (maxd < 1e-6f, "mix=0 is transparent (%.2e)", maxd);
}

static void testSaturator()
{
    std::printf ("[saturator]\n");
    for (double fs : { 44100.0, 48000.0 })
    {
        // 1) Latency alignment: at low level tanh is linear -> 50% mix must null with the delayed dry
        Saturator sat; SatSettings ss; ss.enabled = true; ss.driveDb = 0; ss.mix = 1.0f;
        sat.setSettings (ss); sat.prepare (fs);
        const int lat = Saturator::getLatency();
        auto L = sine (3000, fs, 20000, -60), R = L, in = L;
        sat.process (L.data(), R.data(), (int) L.size());
        double err = 0, ref = 0;
        for (size_t i = 5000; i < L.size(); ++i) { const double e = L[i] - in[i - (size_t) lat]; err += e * e; ref += in[i] * in[i]; }
        const double nullDb = 10 * std::log10 (err / ref + 1e-30);
        CHECK (nullDb < -60, "sat wet path aligned with dry (null %.1f dB, fs=%g)", nullDb, fs);

        // 2) Flat to 19.5 kHz
        for (double f : { 50.0, 1000.0, 10000.0, 18000.0, 19500.0 })
        {
            Saturator s2; s2.setSettings (ss); s2.prepare (fs);
            auto a = sine (f, fs, (size_t) fs, -60), b = a;
            s2.process (a.data(), b.data(), (int) a.size());
            const double g = goertzelDb (a, (size_t) (fs / 2), (size_t) (fs / 2), f, fs) + 60;
            CHECK (std::abs (g) < 0.1, "sat passband flat @%g Hz fs=%g: %.3f dB", f, fs, g);
        }
    }
    // 3) Dump a heavily driven 15 kHz tone for the aliasing analysis in Python
    {
        const double fs = 44100;
        Saturator sat; SatSettings ss; ss.enabled = true; ss.driveDb = 18; ss.mix = 1;
        sat.setSettings (ss); sat.prepare (fs);
        auto L = sine (15000, fs, 44100 * 2, -1), R = L;
        sat.process (L.data(), R.data(), (int) L.size());
        writeRaw ("sat15k.f32", L);
    }
}

static void testWidth()
{
    std::printf ("[width]\n");
    const double fs = 48000;
    StereoWidth w; WidthSettings s; s.width = 0; w.setSettings (s); w.prepare (fs);
    std::mt19937 rng (1); PortableNormal nd (0, 0.1f);
    std::vector<float> L (48000), R (48000);
    for (size_t i = 0; i < L.size(); ++i) { L[i] = nd (rng); R[i] = nd (rng); }
    w.process (L.data(), R.data(), (int) L.size());
    float md = 0; for (size_t i = 0; i < L.size(); ++i) md = std::max (md, std::abs (L[i] - R[i]));
    CHECK (md < 1e-6f, "width 0 => mono (%.2e)", md);

    // mono bass: anti-phase 40 Hz (pure side) attenuated a lot, 1 kHz side passes
    StereoWidth w2; WidthSettings s2; s2.width = 1; s2.monoBassHz = 150; w2.setSettings (s2); w2.prepare (fs);
    auto a = sine (40, fs, 48000, -6); std::vector<float> b (a.size()); for (size_t i = 0; i < a.size(); ++i) b[i] = -a[i];
    w2.process (a.data(), b.data(), (int) a.size());
    const double side40 = goertzelDb (a, 24000, 24000, 40, fs) + 6;
    CHECK (side40 < -20, "mono-bass removes 40 Hz side (%.1f dB)", side40);
    StereoWidth w3; w3.setSettings (s2); w3.prepare (fs);
    auto c = sine (1000, fs, 48000, -6); std::vector<float> d (c.size()); for (size_t i = 0; i < c.size(); ++i) d[i] = -c[i];
    w3.process (c.data(), d.data(), (int) c.size());
    const double side1k = goertzelDb (c, 24000, 24000, 1000, fs) + 6;
    CHECK (std::abs (side1k) < 0.1, "mono-bass keeps 1 kHz side (%.2f dB)", side1k);
}

static void testLimiter()
{
    std::printf ("[limiter]\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        TruePeakLimiter lim; LimiterSettings ls; ls.ceilingDb = -1; ls.inputGainDb = 20; ls.releaseMs = 50;
        lim.setSettings (ls); lim.prepare (fs);
        std::mt19937 rng (42); PortableNormal nd (0, 0.2f);
        const size_t n = (size_t) fs * 5;
        std::vector<float> L (n), R (n);
        for (size_t i = 0; i < n; ++i) { L[i] = nd (rng); R[i] = 0.7f * L[i] + nd (rng) * 0.3f; }
        // add bursts / transients
        for (size_t i = (size_t) fs; i < (size_t) fs + 200; ++i) L[i] = 1.5f;
        for (size_t i = 0; i < n; i += 256) lim.process (L.data() + i, R.data() + i, (int) std::min<size_t> (256, n - i));
        float pk = 0; for (size_t i = 0; i < n; ++i) pk = std::max (pk, std::max (std::abs (L[i]), std::abs (R[i])));
        CHECK (gainToDb (pk) <= -1.0f + 1e-4f, "sample peak %.4f dBFS <= ceiling fs=%g", gainToDb (pk), fs);
        bool finite = true; for (size_t i = 0; i < n; ++i) finite &= std::isfinite (L[i]) && std::isfinite (R[i]);
        CHECK (finite, "limiter output finite");
        if (summit::sameValue (fs, 44100.0)) { writeRaw ("lim_noise_L.f32", L); writeRaw ("lim_noise_R.f32", R); }
    }
    // Classic inter-sample-peak torture test: fs/4 sine at 45 deg phase has samples at 0.707*A
    {
        const double fs = 44100;
        TruePeakLimiter lim; LimiterSettings ls; ls.ceilingDb = -1; ls.inputGainDb = 0; ls.releaseMs = 50;
        lim.setSettings (ls); lim.prepare (fs);
        auto L = sine (fs / 4, fs, 44100, 0.0, kPi / 4), R = L; // samples hit +-0.707, true peak = 1.0 (0 dBTP)
        for (size_t i = 0; i < L.size(); i += 512) lim.process (L.data() + i, R.data() + i, (int) std::min<size_t> (512, L.size() - i));
        writeRaw ("lim_isp.f32", L);
        float pk = 0; for (size_t i = 22050; i < L.size(); ++i) pk = std::max (pk, std::abs (L[i]));
        // true peak of output = sample peak * sqrt(2) for this signal
        const float tpDb = gainToDb (pk * 1.41421356f);
        CHECK (tpDb <= -0.9f, "inter-sample peak caught: output TP %.3f dBTP (ceiling -1)", tpDb);
    }
    // Below the ceiling the limiter must be a pure delay
    {
        const double fs = 48000;
        TruePeakLimiter lim; LimiterSettings ls; ls.ceilingDb = -1; lim.setSettings (ls); lim.prepare (fs);
        auto L = sine (440, fs, 9600, -12), R = L, in = L;
        lim.process (L.data(), R.data(), (int) L.size());
        const int lat = lim.getLatency();
        float md = 0; for (size_t i = (size_t) lat; i < L.size(); ++i) md = std::max (md, std::abs (L[i] - in[i - (size_t) lat]));
        CHECK (md < 1e-6f, "limiter transparent + latency %d correct (err %.2e)", lat, md);
    }
}

static void testTruePeakMeter()
{
    std::printf ("[true-peak meter]\n");
    const double fs = 48000;
    TruePeakMeter m; m.prepare();
    auto L = sine (997, fs, 48000, -6), R = L;
    const float pk = gainToDb (m.process (L.data(), R.data(), (int) L.size()));
    CHECK (std::abs (pk + 6.0f) < 0.02f, "1 kHz -6 dBFS reads %.3f dBTP", pk);
    TruePeakMeter m2; m2.prepare();
    auto a = sine (fs / 4, fs, 48000, -6, kPi / 4), b = a; // samples at -9 dBFS, true peak -6 dBTP
    m2.process (a.data(), b.data(), 4800); // skip the abrupt start (it rings like any band-limited step)
    const float pk2 = gainToDb (m2.process (a.data() + 4800, b.data() + 4800, (int) a.size() - 4800));
    CHECK (std::abs (pk2 + 6.0f) < 0.1f, "fs/4 @45deg reads %.3f dBTP (expect -6, sample peak -9)", pk2);
}

static void testLoudness()
{
    std::printf ("[loudness / EBU Tech 3341 cases]\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        auto measure = [&] (const std::vector<std::pair<double, double>>& segs) // (seconds, dBFS) 1 kHz stereo
        {
            LoudnessMeter m; m.prepare (fs);
            for (auto& [sec, db] : segs)
            {
                auto L = sine (1000, fs, (size_t) (sec * fs), db), R = L;
                m.process (L.data(), R.data(), (int) L.size());
            }
            return std::array<float, 3> { m.getMomentary(), m.getShortTerm(), m.getIntegrated() };
        };
        auto r1 = measure ({ { 20, -23 } });
        CHECK (std::abs (r1[0] + 23) < 0.1 && std::abs (r1[1] + 23) < 0.1 && std::abs (r1[2] + 23) < 0.1,
               "case1 fs=%g M %.2f S %.2f I %.2f (expect -23)", fs, r1[0], r1[1], r1[2]);
        auto r2 = measure ({ { 20, -33 } });
        CHECK (std::abs (r2[2] + 33) < 0.1, "case2 fs=%g I %.2f (expect -33)", fs, r2[2]);
        auto r3 = measure ({ { 10, -36 }, { 60, -23 }, { 10, -36 } });
        CHECK (std::abs (r3[2] + 23) < 0.1, "case3 rel-gate fs=%g I %.2f (expect -23)", fs, r3[2]);
        auto r4 = measure ({ { 10, -72 }, { 10, -36 }, { 60, -23 }, { 10, -36 }, { 10, -72 } });
        CHECK (std::abs (r4[2] + 23) < 0.1, "case4 abs-gate fs=%g I %.2f (expect -23)", fs, r4[2]);
        auto r5 = measure ({ { 20, -26 }, { 20.1, -20 }, { 20, -26 } });
        CHECK (std::abs (r5[2] + 23) < 0.1, "case5 fs=%g I %.2f (expect -23)", fs, r5[2]);
    }
}


//==============================================================================
// Drum-page tests
static std::vector<float> drumLoop (double fs, size_t n, unsigned seed = 3)
{
    // kick (55 Hz, pitch drop, 250 ms decay) on beats, snare (200 Hz tone + noise) on backbeats,
    // closed hats (high-passed noise) on 8ths, plus a quiet sustained pad.
    std::vector<float> x (n, 0.0f);
    std::mt19937 rng (seed); PortableNormal nd (0, 1);
    const size_t beat = (size_t) (fs * 0.5);
    for (size_t t0 = 0; t0 < n; t0 += beat)
    {
        const bool snare = (t0 / beat) % 2 == 1;
        for (size_t i = 0; i < (size_t) (fs * 0.4) && t0 + i < n; ++i)
        {
            const double t = (double) i / fs;
            x[t0 + i] += (float) (0.6 * std::exp (-t / 0.25) * std::sin (2 * kPi * (55 + 60 * std::exp (-t / 0.03)) * t));
            if (snare)
                x[t0 + i] += (float) (std::exp (-t / 0.08) * (0.3 * std::sin (2 * kPi * 200 * t) + 0.15 * nd (rng)));
        }
        for (int h = 0; h < 2; ++h)
        {
            float prev = 0;
            const size_t th = t0 + (size_t) h * beat / 2;
            for (size_t i = 0; i < (size_t) (fs * 0.05) && th + i < n; ++i)
            {
                const float w = nd (rng); const float hp = w - prev; prev = w;
                x[th + i] += (float) (0.08 * std::exp (-(double) i / fs / 0.015)) * hp;
            }
        }
    }
    for (size_t i = 0; i < n; ++i) x[i] += (float) (0.02 * std::sin (2 * kPi * 330 * (double) i / fs));
    return x;
}

static double crestDb (const std::vector<float>& x, size_t from)
{
    double pk = 0, ss = 0;
    for (size_t i = from; i < x.size(); ++i) { pk = std::max (pk, (double) std::abs (x[i])); ss += (double) x[i] * x[i]; }
    return 20 * std::log10 (pk / std::sqrt (ss / (double) (x.size() - from)));
}

static void testDrumCrossover()
{
    std::printf ("[drums: crossover sums flat]\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        DrumBands d; DrumSettings ds; d.setSettings (ds); d.prepare (fs);
        for (double f : { 30.0, 100.0, 150.0, 400.0, 1000.0, 5000.0, 9000.0, 16000.0 })
        {
            DrumBands dd; dd.setSettings (ds); dd.prepare (fs);
            auto L = sine (f, fs, (size_t) fs, -12), R = L;
            dd.process (L.data(), R.data(), (int) L.size());
            const double g = goertzelDb (L, (size_t) (fs / 2), (size_t) (fs / 2), f, fs) + 12;
            CHECK (std::abs (g) < 0.02, "neutral drum bands flat @%g Hz fs=%g: %.4f dB", f, fs, g);
        }
        // each band is where it should be: 60 Hz lives in the kick band, 8 kHz in the hats band
        DrumBands sp; sp.setSettings (ds); sp.prepare (fs);
        auto a = sine (60, fs, (size_t) fs, 0);
        std::vector<float> k (a.size()), h (a.size());
        float out[3];
        for (size_t i = 0; i < a.size(); ++i) { sp.split (a[i], 0, out); k[i] = out[0]; h[i] = out[2]; }
        CHECK (goertzelDb (k, (size_t) fs / 2, (size_t) fs / 2, 60, fs) > -0.5, "60 Hz in kick band");
        CHECK (goertzelDb (h, (size_t) fs / 2, (size_t) fs / 2, 60, fs) < -60, "60 Hz not in hats band");
    }
}

static void testDrumTransients()
{
    std::printf ("[drums: transient attack / sustain]\n");
    const double fs = 48000;
    const auto src = drumLoop (fs, (size_t) fs * 4);
    auto run = [&] (float atk, float sus, int band)
    {
        DrumBands d; DrumSettings ds;
        for (int b = 0; b < 3; ++b) if (band < 0 || b == band) { ds.band[b].attack = atk; ds.band[b].sustain = sus; }
        d.setSettings (ds); d.prepare (fs);
        auto L = src, R = src;
        for (size_t i = 0; i < L.size(); i += 32) d.process (L.data() + i, R.data() + i, (int) std::min<size_t> (32, L.size() - i));
        return L;
    };
    const auto neutral = run (0, 0, -1);
    const double c0 = crestDb (neutral, (size_t) fs);
    const double cUp = crestDb (run (1, 0, -1), (size_t) fs);
    const double cDn = crestDb (run (-1, 0, -1), (size_t) fs);
    std::printf ("  crest factor: neutral %.2f dB, attack +100%% %.2f dB, attack -100%% %.2f dB\n", c0, cUp, cDn);
    CHECK (cUp > c0 + 2.0, "attack +100%% makes drums punchier (crest %.2f -> %.2f)", c0, cUp);
    CHECK (cDn < c0 - 2.0, "attack -100%% softens drums (crest %.2f -> %.2f)", c0, cDn);

    // sustain: energy in the tail of each kick (150-450 ms after the hit) vs the hit itself
    auto tailRatio = [&] (const std::vector<float>& x)
    {
        double head = 0, tail = 0;
        for (size_t t0 = (size_t) fs; t0 + (size_t) (fs * 0.5) <= x.size(); t0 += (size_t) (fs * 0.5))
        {
            for (size_t i = 0; i < (size_t) (fs * 0.03); ++i) head += (double) x[t0 + i] * x[t0 + i];
            for (size_t i = (size_t) (fs * 0.15); i < (size_t) (fs * 0.45); ++i) tail += (double) x[t0 + i] * x[t0 + i];
        }
        return 10 * std::log10 (tail / head);
    };
    const double t0 = tailRatio (neutral), tUp = tailRatio (run (0, 1, -1)), tDn = tailRatio (run (0, -1, -1));
    std::printf ("  tail/hit energy: neutral %.2f dB, sustain +100%% %.2f dB, sustain -100%% %.2f dB\n", t0, tUp, tDn);
    CHECK (tUp > t0 + 3.0, "sustain +100%% lengthens tails");
    CHECK (tDn < t0 - 3.0, "sustain -100%% tightens tails");

    // neutral transient settings must be exactly the crossover (no gain riding)
    DrumBands d; DrumSettings ds; d.setSettings (ds); d.prepare (fs);
    float maxAct = 0;
    auto L = src, R = src;
    for (size_t i = 0; i < L.size(); i += 512) { d.process (L.data() + i, R.data() + i, 512); for (int b = 0; b < 3; ++b) maxAct = std::max (maxAct, std::abs (d.getActivityDb (b))); }
    CHECK (summit::sameValue (maxAct, 0.0f), "neutral settings = no gain change (%.3g dB)", maxAct);
}

static void testDrumSteadyToneDistortion()
{
    std::printf ("[drums: no envelope-ripple distortion on steady low tones]\n");
    const double fs = 48000;
    for (double f : { 45.0, 60.0, 90.0, 180.0, 300.0 })
        for (float atk : { 1.0f, -1.0f })
            for (float sus : { 1.0f, -1.0f })
            {
                DrumBands d; DrumSettings ds;
                for (auto& b : ds.band) { b.attack = atk; b.sustain = sus; }
                d.setSettings (ds); d.prepare (fs);
                auto L = sine (f, fs, (size_t) fs * 2, -6), R = L;
                for (size_t i = 0; i < L.size(); i += 32) d.process (L.data() + i, R.data() + i, 32);
                // energy at harmonics 2..5 relative to the fundamental, measured after settling
                const double fund = goertzelDb (L, (size_t) fs, (size_t) fs, f, fs);
                double worst = -200;
                for (int h = 2; h <= 5; ++h) worst = std::max (worst, goertzelDb (L, (size_t) fs, (size_t) fs, f * h, fs) - fund);
                CHECK (worst < -40.0, "%g Hz atk %+.0f sus %+.0f: harmonics %.1f dB (want < -40)", f, atk * 100, sus * 100, worst);
                CHECK (std::abs (fund + 6.0) < 1.5, "%g Hz steady level kept (%.2f dB)", f, fund);
            }
}

static void testDrumSolo()
{
    std::printf ("[drums: solo]\n");
    // Solo must output exactly that band (the crossover's own slopes decide the isolation).
    const double fs = 48000;
    const auto src = drumLoop (fs, (size_t) fs * 2);
    for (int solo = 0; solo < 3; ++solo)
    {
        DrumBands d; DrumSettings ds; ds.band[solo].solo = true; d.setSettings (ds); d.prepare (fs);
        DrumBands ref; DrumSettings rs; ref.setSettings (rs); ref.prepare (fs);
        auto L = src, R = src;
        d.process (L.data(), R.data(), (int) L.size());
        double err = 0, e = 0; float out[3];
        for (size_t i = 0; i < src.size(); ++i)
        {
            ref.split (src[i], 0, out);
            if (i > 2000) { err += (L[i] - out[solo]) * (double) (L[i] - out[solo]); e += (double) out[solo] * out[solo]; }
        }
        const double db = 10 * std::log10 (err / e + 1e-30);
        CHECK (db < -80, "solo %d outputs exactly band %d (error %.1f dB)", solo, solo, db);
    }
    // isolation of tones placed well inside each band
    DrumBands d; DrumSettings ds; ds.band[0].solo = true; d.setSettings (ds); d.prepare (fs);
    auto L = sine (40, fs, (size_t) fs, -12), M = sine (1500, fs, (size_t) fs, -12);
    for (size_t i = 0; i < L.size(); ++i) L[i] += M[i];
    auto R = L;
    d.process (L.data(), R.data(), (int) L.size());
    CHECK (goertzelDb (L, 24000, 24000, 1500, fs) + 12 < -60, "kick solo removes 1.5 kHz");
    CHECK (std::abs (goertzelDb (L, 24000, 24000, 40, fs) + 12) < 0.3, "kick solo keeps 40 Hz");
}

static void testClipper()
{
    std::printf ("[drums: clipper]\n");
    CHECK (summit::sameValue (Clipper::shape (2.0f, 1.0f), 1.0f) && summit::sameValue (Clipper::shape (-3.0f, 1.0f), -1.0f), "hard clip (softness 0)");
    CHECK (std::abs (Clipper::shape (0.49f, 0.5f) - 0.49f) < 1e-7f, "linear below knee");
    CHECK (std::abs (Clipper::shape (0.5001f, 0.5f) - 0.5001f) < 1e-4f, "continuous at knee");
    float mx = 0; for (float u = 0; u < 50; u += 0.01f) mx = std::max (mx, std::abs (Clipper::shape (u, 0.5f)));
    CHECK (mx <= 1.0f, "never above 0 dBFS (%.6f)", mx);

    const double fs = 48000;
    // below the knee the clipper must be a pure delay of exactly getLatency() samples
    {
        Clipper c; ClipSettings cs; cs.enabled = true; cs.driveDb = 6; cs.softness = 0.5f; c.setSettings (cs); c.prepare (fs);
        auto L = sine (2000, fs, 20000, -24), R = L, in = L;
        c.process (L.data(), R.data(), (int) L.size());
        double err = 0, ref = 0;
        for (size_t i = 5000; i < L.size(); ++i) { const double e = L[i] - in[i - (size_t) Clipper::getLatency()]; err += e * e; ref += (double) in[i] * in[i]; }
        CHECK (10 * std::log10 (err / ref + 1e-30) < -60, "clipper aligned + transparent below knee");
    }
    // Peaks get shaved. An oversampled clipper overshoots its threshold a little after
    // downsampling (removing the clipped harmonics rebuilds part of the peak), so we
    // require most of the drive to be removed, and less overshoot with a softer knee.
    {
        auto src = drumLoop (fs, (size_t) fs * 3);
        float pk = 0; for (float v : src) pk = std::max (pk, std::abs (v));
        for (float& v : src) v /= pk; // 0 dBFS peak
        float over[2] = {};
        for (int k = 0; k < 2; ++k)
        {
            Clipper c; ClipSettings cs; cs.enabled = true; cs.driveDb = 6; cs.softness = k == 0 ? 0.0f : 1.0f; c.setSettings (cs); c.prepare (fs);
            auto L = src, R = src;
            c.process (L.data(), R.data(), (int) L.size());
            float outPk = 0; for (size_t i = 1000; i < L.size(); ++i) outPk = std::max (outPk, std::abs (L[i]));
            over[k] = gainToDb (outPk) + 6.0f;
            CHECK (gainToDb (outPk) < -4.5f, "6 dB drive removes > 4.5 dB of peak (softness %d: %.2f dBFS)", k, gainToDb (outPk));
        }
        CHECK (over[1] < over[0], "softer knee overshoots less (%.2f vs %.2f dB)", over[1], over[0]);
    }
}


//==============================================================================
// Contours page
static void testIso226()
{
    std::printf ("[contours: ISO 226 model]\n");
    for (double ph : { 20.0, 40.0, 60.0, 80.0, 90.0 })
        CHECK (std::abs (iso226::spl (1000.0, ph) - ph) < 0.05, "%g phon = %g dB SPL at 1 kHz (got %.3f)", ph, ph, iso226::spl (1000.0, ph));
    // round trip SPL -> phon -> SPL at every table frequency
    double worst = 0;
    for (int i = 0; i < iso226::kNum; ++i)
        for (double ph = 20; ph <= 90; ph += 10)
            worst = std::max (worst, std::abs (iso226::phonAtIndex (i, iso226::splAtIndex (i, ph)) - ph));
    CHECK (worst < 0.01, "phon <-> SPL round trip (worst %.4f phon)", worst);
    // Fletcher-Munson shape: much less sensitive in the bass, most sensitive around 3-4 kHz,
    // and the bass gap shrinks as level rises.
    CHECK (iso226::spl (50, 40) > 60, "40 phon @ 50 Hz needs > 60 dB SPL (%.1f)", iso226::spl (50, 40));
    CHECK (iso226::spl (3150, 40) < 40 && iso226::spl (4000, 40) < 40, "ear most sensitive at 3-4 kHz");
    const double gap40 = iso226::spl (50, 40) - 40, gap80 = iso226::spl (50, 80) - 80;
    CHECK (gap80 < gap40 - 5, "bass gap shrinks with level (40 phon %.1f dB, 80 phon %.1f dB)", gap40, gap80);
    std::printf ("  40 phon: 20 Hz %.1f, 100 Hz %.1f, 1 kHz %.1f, 4 kHz %.1f, 12.5 kHz %.1f dB SPL\n",
                 iso226::spl (20, 40), iso226::spl (100, 40), iso226::spl (1000, 40), iso226::spl (4000, 40), iso226::spl (12500, 40));
}

static void testMonitorEqFit()
{
    std::printf ("[contours: monitor EQ fit]\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (float listen : { 40.0f, 60.0f, 70.0f })
            for (int mode : { 1, 2 })
            {
                LoudnessCompensation m; m.prepare (fs);
                LoudnessCompensation::Settings st; st.mode = mode; st.listenPhon = listen; st.refPhon = 83;
                m.setSettings (st, false);
                // cost of one incremental step (what the audio thread pays per block): the median of
                // 51 blocks, so one stall on a busy shared machine (as on CI) can't fail it, while a
                // genuinely slow fit still does
                float zl[64] = {}, zr[64] = {};
                std::vector<double> steps;
                for (int k = 0; k < 51; ++k)
                {
                    auto t0 = std::chrono::steady_clock::now();
                    m.process (zl, zr, 64);
                    steps.push_back (std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count());
                }
                std::nth_element (steps.begin(), steps.begin() + 25, steps.end());
                const double ms = steps[25];
               #if ! SUMMIT_UNDER_SANITIZER
                CHECK (ms < 0.25, "one fit step per block is cheap (median %.3f ms)", ms); // timing is meaningless under sanitizers
               #endif
                m.fitToCompletion();
                double worst = 0;
                for (double f = 25; f <= 12500; f *= 1.05)
                {
                    const double tgt = m.targetDb (f) - m.targetDb (1000), got = m.fittedDb (f) - m.fittedDb (1000);
                    worst = std::max (worst, std::abs (tgt - got));
                }
                CHECK (worst < 1.5, "fs=%g %s %g->83 phon: fit error %.2f dB (step %.3f ms)", fs, mode == 1 ? "comp" : "sim", (double) listen, worst, ms);
                if (summit::sameValue (fs, 48000.0) && summit::sameValue (listen, 40.0f) && mode == 1)
                    std::printf ("  compensate 40->83 phon: target @50 Hz %+.1f dB, fit %+.1f dB; per-block step %.3f ms\n",
                                 m.targetDb (50) - m.targetDb (1000), m.fittedDb (50) - m.fittedDb (1000), ms);
                // never boosts above 0 dB overall (padding)
                double peak = -100;
                for (double f = 20; f < fs / 2; f *= 1.05) peak = std::max (peak, m.fittedDb (f) + m.getPadDb());
                CHECK (peak < 0.05, "monitor EQ never boosts (max %+.2f dB)", peak);
            }
    // listen == reference -> flat
    LoudnessCompensation m; m.prepare (48000);
    LoudnessCompensation::Settings st; st.mode = 1; st.listenPhon = 83; st.refPhon = 83; m.setSettings (st, false);
    m.fitToCompletion();
    double dev = 0; for (double f = 20; f < 20000; f *= 1.1) dev = std::max (dev, std::abs (m.fittedDb (f)));
    CHECK (dev < 0.05, "listen = reference gives a flat EQ (%.3f dB)", dev);
}

static void testMonitorEqRenderSafety()
{
    std::printf ("[contours: monitor EQ is never rendered, never metered]\n");
    const double fs = 48000;
    auto runWith = [&] (int mode, bool offline, float& lufsOut)
    {
        MasteringEngine e; auto s = neutral(); s.monitorEq.mode = mode; s.monitorEq.listenPhon = 40; s.offlineRender = offline;
        e.setSettings (s); e.prepare (fs, 512);
        auto L = drumLoop (fs, (size_t) fs * 5), R = L;
        runEngine (e, L, R);
        lufsOut = e.getMeters().lufsI.load();
        return L;
    };
    float lOff, lOn, lRender;
    const auto off = runWith (0, false, lOff);
    const auto on = runWith (1, false, lOn);
    const auto rendered = runWith (1, true, lRender);
    float diffRender = 0, diffOn = 0;
    for (size_t i = 0; i < off.size(); ++i) { diffRender = std::max (diffRender, std::abs (rendered[i] - off[i])); diffOn = std::max (diffOn, std::abs (on[i] - off[i])); }
    CHECK (summit::sameValue (diffRender, 0.0f), "offline render output identical to EQ off (max diff %.2e)", diffRender);
    CHECK (diffOn > 1e-3f, "monitor EQ audible in realtime (diff %.3f)", diffOn);
    CHECK (summit::sameValue (lOn, lOff), "meters unaffected by monitor EQ (%.3f vs %.3f LUFS)", lOn, lOff);

    // switching to offline mid-stream must cut it off instantly
    MasteringEngine e; auto s = neutral(); s.monitorEq.mode = 1; s.monitorEq.listenPhon = 40; e.setSettings (s); e.prepare (fs, 512);
    MasteringEngine ref; auto rs = neutral(); ref.setSettings (rs); ref.prepare (fs, 512);
    auto L = drumLoop (fs, (size_t) fs * 2), R = L, L2 = L, R2 = L;
    e.process (L.data(), R.data(), 48000);
    ref.process (L2.data(), R2.data(), 48000);
    s.offlineRender = true; e.setSettings (s);
    e.process (L.data() + 48000, R.data() + 48000, 48000);
    ref.process (L2.data() + 48000, R2.data() + 48000, 48000);
    float d = 0; for (size_t i = 48000; i < L.size(); ++i) d = std::max (d, std::abs (L[i] - L2[i]));
    CHECK (summit::sameValue (d, 0.0f), "going offline disables it from the very next sample (diff %.2e)", d);
}

static void testThirdOctaveAnalyzer()
{
    std::printf ("[contours: 1/3-octave analyzer calibration]\n");
    ThirdOctaveAnalyzer a;
    std::array<float, ThirdOctaveAnalyzer::kBands> out {};
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (int b : { 0, 5, 12, 17, 24, 28 })
        {
            const double f = ThirdOctaveAnalyzer::bandCentre (b);
            if (f > fs * 0.45) continue;
            auto x = sine (f, fs, (size_t) ThirdOctaveAnalyzer::sizeFor (fs), -12);
            a.analyse (x.data(), fs, out);
            CHECK (std::abs (out[(size_t) b] + 12.0f) < 0.6f, "fs=%g %g Hz -12 dBFS sine reads %.2f dB in its band", fs, f, out[(size_t) b]);
            const int nb = b < 20 ? b + 3 : b - 3; // one octave away
            CHECK (out[(size_t) nb] < -45.0f, "fs=%g no leakage an octave away (%.1f dB)", fs, out[(size_t) nb]);
        }
}

static void testEngineLatencyAndTransparency()
{
    std::printf ("[engine latency / transparency]\n");
    for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0 })
    {
        MasteringEngine e; e.setSettings (neutral()); e.prepare (fs, 512);
        const int lat = e.getLatency();
        std::vector<float> L (20000, 0.0f), R (20000, 0.0f);
        L[1000] = 0.5f; R[1000] = -0.25f;
        runEngine (e, L, R, 333);
        size_t argmax = 0; for (size_t i = 0; i < L.size(); ++i) if (std::abs (L[i]) > std::abs (L[argmax])) argmax = i;
        CHECK ((int) argmax == 1000 + lat, "fs=%g impulse at %zu, expected %d (latency %d)", fs, argmax, 1000 + lat, lat);
        CHECK (std::abs (L[argmax] - 0.5f) < 1e-4f && std::abs (R[argmax] + 0.25f) < 1e-4f, "fs=%g neutral engine unity (%.5f, %.5f)", fs, L[argmax], R[argmax]);
    }
    // bypassed engine has same latency
    {
        MasteringEngine e; auto s = neutral(); s.bypass = true; s.eq.lowShelfDb = 6; e.setSettings (s); e.prepare (48000, 512);
        std::vector<float> L (8000, 0.0f), R (8000, 0.0f); L[100] = 1.0f;
        runEngine (e, L, R);
        CHECK (std::abs (L[(size_t) (100 + e.getLatency())] - 1.0f) < 1e-6f, "bypass path latency-aligned and exact");
    }
}


//==============================================================================
// 808 section
static std::vector<float> run808 (const Bass808Settings& st, double fs, std::vector<float> L, std::vector<float> R, std::vector<float>* outR = nullptr)
{
    Bass808 b; b.setSettings (st); b.prepare (fs);
    for (size_t i = 0; i < L.size(); i += 32)
        b.process (L.data() + i, R.data() + i, (int) std::min<size_t> (32, L.size() - i));
    if (outR != nullptr) *outR = R;
    return L;
}

static void test808Crossover()
{
    std::printf ("[808: the band split adds back flat; mono only touches the sub]\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (float fx : { 40.0f, 100.0f, 200.0f })
        {
            Bass808Settings st; st.freqHz = fx; st.mono = 0.0f;
            double worst = 0.0;
            for (double f : { 25.0, 50.0, 80.0, 120.0, 300.0, 1000.0, 5000.0, 15000.0 })
            {
                const auto out = run808 (st, fs, sine (f, fs, (size_t) fs, -12), sine (f, fs, (size_t) fs, -12));
                worst = std::max (worst, std::abs (goertzelDb (out, (size_t) fs / 2, (size_t) fs / 2, f, fs) + 12.0));
            }
            CHECK (worst < 0.02, "fs=%g split %g Hz: flat within %.4f dB", fs, fx, worst);
        }
    const double fs = 48000;
    Bass808Settings st; st.freqHz = 100.0f; st.mono = 1.0f;
    // a sub tone that's only in the side signal (opposite in the two speakers) is removed...
    auto sideL = sine (45, fs, (size_t) fs, -6), sideR = sideL;
    for (auto& v : sideR) v = -v;
    std::vector<float> outR;
    const auto outL = run808 (st, fs, sideL, sideR, &outR);
    CHECK (goertzelDb (outL, (size_t) fs / 2, (size_t) fs / 2, 45, fs) < -30.0, "Mono 100 %%: a 45 Hz side signal is removed (%.1f dB)",
           goertzelDb (outL, (size_t) fs / 2, (size_t) fs / 2, 45, fs));
    // ...while stereo above the band is untouched
    auto hiL = sine (2000, fs, (size_t) fs, -6), hiR = hiL;
    for (auto& v : hiR) v = -v;
    const auto hiOut = run808 (st, fs, hiL, hiR);
    CHECK (std::abs (goertzelDb (hiOut, (size_t) fs / 2, (size_t) fs / 2, 2000, fs) + 6.0) < 0.05, "Mono leaves 2 kHz stereo alone");
}

static void test808Harmonics()
{
    std::printf ("[808: exact 2nd / 3rd harmonics, at any level]\n");
    const double fs = 48000;
    for (double ampDb : { -6.0, -26.0 })
        for (float character : { 0.0f, 0.5f, 1.0f })
        {
            Bass808Settings st; st.freqHz = 120.0f; st.mono = 1.0f; st.harmonics = 1.0f; st.character = character;
            const auto out = run808 (st, fs, sine (50, fs, (size_t) fs * 2, ampDb), sine (50, fs, (size_t) fs * 2, ampDb));
            const double fund = goertzelDb (out, (size_t) fs, (size_t) fs, 50, fs);
            const double h2 = goertzelDb (out, (size_t) fs, (size_t) fs, 100, fs) - fund;
            const double h3 = goertzelDb (out, (size_t) fs, (size_t) fs, 150, fs) - fund;
            const double want2 = 20 * std::log10 (std::max (1e-9, (double) Bass808::secondHarmonic (st)));
            const double want3 = 20 * std::log10 (std::max (1e-9, (double) Bass808::thirdHarmonic (st)));
            if (character < 1.0f)
                CHECK (std::abs (h2 - want2) < 0.6, "%g dBFS, character %.1f: 2nd harmonic %.2f dB (want %.2f)", ampDb, character, h2, want2);
            else
                CHECK (h2 < -50.0, "%g dBFS, character 1: no 2nd harmonic (%.1f dB)", ampDb, h2);
            if (character > 0.0f)
                CHECK (std::abs (h3 - want3) < 0.6, "%g dBFS, character %.1f: 3rd harmonic %.2f dB (want %.2f)", ampDb, character, h3, want3);
            else
                CHECK (h3 < -50.0, "%g dBFS, character 0: no 3rd harmonic (%.1f dB)", ampDb, h3);
            double higher = -200.0;
            for (int h = 4; h <= 7; ++h) higher = std::max (higher, goertzelDb (out, (size_t) fs, (size_t) fs, 50.0 * h, fs) - fund);
            CHECK (higher < -45.0, "%g dBFS, character %.1f: nothing above the 3rd (%.1f dB)", ampDb, character, higher);
        }
    Bass808Settings off; off.mono = 1.0f;
    const auto out = run808 (off, fs, sine (50, fs, (size_t) fs * 2, -6), sine (50, fs, (size_t) fs * 2, -6));
    CHECK (goertzelDb (out, (size_t) fs, (size_t) fs, 100, fs) < -80.0, "Harmonics 0 adds nothing");
}

static void test808Glue()
{
    std::printf ("[808: glue evens out notes, slowly enough not to distort them]\n");
    const double fs = 48000;
    Bass808Settings st; st.freqHz = 120.0f; st.mono = 1.0f; st.glue = 0.6f;
    double prevOut = -200.0;
    for (double inDb : { -36.0, -24.0, -18.0, -12.0, -6.0 })
    {
        const auto out = run808 (st, fs, sine (45, fs, (size_t) fs * 3, inDb), sine (45, fs, (size_t) fs * 3, inDb));
        const double outDb = goertzelDb (out, (size_t) fs * 2, (size_t) fs, 45, fs);
        const double want = inDb + Bass808::glueGainDb ((float) inDb, st.glue);
        CHECK (std::abs (outDb - want) < 0.6, "45 Hz at %g dBFS comes out at %.2f dB (static curve %.2f)", inDb, outDb, want);
        CHECK (outDb > prevOut, "louder in, louder out (%.2f after %.2f)", outDb, prevOut);
        prevOut = outDb;
    }
    // two notes 12 dB apart come out closer together
    const auto loud = run808 (st, fs, sine (45, fs, (size_t) fs * 3, -6), sine (45, fs, (size_t) fs * 3, -6));
    const auto soft = run808 (st, fs, sine (45, fs, (size_t) fs * 3, -18), sine (45, fs, (size_t) fs * 3, -18));
    const double spread = goertzelDb (loud, (size_t) fs * 2, (size_t) fs, 45, fs) - goertzelDb (soft, (size_t) fs * 2, (size_t) fs, 45, fs);
    CHECK (spread < 8.0, "notes 12 dB apart end up %.1f dB apart", spread);
    // heavy glue on steady low notes: no ripple distortion
    for (double f : { 35.0, 45.0, 60.0, 90.0 })
    {
        Bass808Settings g; g.freqHz = 150.0f; g.mono = 1.0f; g.glue = 1.0f;
        const auto out = run808 (g, fs, sine (f, fs, (size_t) fs * 3, -6), sine (f, fs, (size_t) fs * 3, -6));
        const double fund = goertzelDb (out, (size_t) fs * 2, (size_t) fs, f, fs);
        double worst = -200.0;
        for (int h = 2; h <= 5; ++h) worst = std::max (worst, goertzelDb (out, (size_t) fs * 2, (size_t) fs, f * h, fs) - fund);
        CHECK (worst < -40.0, "%g Hz under full glue: harmonics %.1f dB (want < -40)", f, worst);
    }
    // gain moves only the 808 band
    Bass808Settings up; up.freqHz = 100.0f; up.mono = 1.0f; up.gainDb = 6.0f;
    const auto sub = run808 (up, fs, sine (40, fs, (size_t) fs, -12), sine (40, fs, (size_t) fs, -12));
    const auto top = run808 (up, fs, sine (1000, fs, (size_t) fs, -12), sine (1000, fs, (size_t) fs, -12));
    CHECK (std::abs (goertzelDb (sub, (size_t) fs / 2, (size_t) fs / 2, 40, fs) + 6.0) < 0.3, "Gain +6 dB lifts a 40 Hz 808 by 6 dB");
    CHECK (std::abs (goertzelDb (top, (size_t) fs / 2, (size_t) fs / 2, 1000, fs) + 12.0) < 0.05, "and leaves 1 kHz alone");
}

static void testToggleClicks()
{
    std::printf ("[engine toggles - no clicks]\n");
    const double fs = 48000;
    MasteringEngine e; auto s = neutral();
    s.compOn = true; s.comp.thresholdDb = -30; s.comp.ratio = 4;
    s.sat.enabled = true; s.sat.driveDb = 6; s.eq.lowShelfDb = 4; s.width.width = 1.5f; s.limiter.ceilingDb = -1;
    s.drums.band[0].attack = 0.5f; s.drums.band[1].sustain = -0.5f; s.clip.driveDb = 4;
    s.bass808.glue = 0.5f; s.bass808.harmonics = 0.6f; s.bass808.gainDb = 3.0f;
    e.setSettings (s); e.prepare (fs, 256);
    auto L = sine (220, fs, (size_t) fs * 4, -12), R = sine (220, fs, (size_t) fs * 4, -12, 0.3);
    float maxJump = 0;
    float prevL = 0;
    std::vector<std::function<void (EngineSettings&)>> toggles = {
        [] (EngineSettings& x) { x.bypass = ! x.bypass; },
        [] (EngineSettings& x) { x.compOn = ! x.compOn; },
        [] (EngineSettings& x) { x.sat.enabled = ! x.sat.enabled; },
        [] (EngineSettings& x) { x.eqOn = ! x.eqOn; },
        [] (EngineSettings& x) { x.widthOn = ! x.widthOn; },
        [] (EngineSettings& x) { x.limiterOn = ! x.limiterOn; },
        [] (EngineSettings& x) { x.drumsOn = ! x.drumsOn; },
        [] (EngineSettings& x) { x.bass808On = ! x.bass808On; },
        [] (EngineSettings& x) { x.punchOn = ! x.punchOn; },
        [] (EngineSettings& x) { x.clip.enabled = ! x.clip.enabled; },
        [] (EngineSettings& x) { x.drums.band[1].solo = ! x.drums.band[1].solo; },
    };
    size_t k = 0;
    for (size_t i = 0; i < L.size(); i += 256)
    {
        if (i > 20000 && (i / 256) % 30 == 0) { toggles[k++ % toggles.size()] (s); e.setSettings (s); }
        e.process (L.data() + i, R.data() + i, 256);
    }
    prevL = L[19999];
    for (size_t i = 20000; i < L.size(); ++i) { maxJump = std::max (maxJump, std::abs (L[i] - prevL)); prevL = L[i]; }
    // 220 Hz at ~ -12 dBFS (+ up to ~10 dB of makeup / boosts): slope bound ~ 2*pi*220/48000 * 1.0
    const float bound = (float) (2 * kPi * 220 / fs) * 1.0f;
    CHECK (maxJump < bound, "max sample step during toggles %.4f (bound %.4f)", maxJump, bound);
}

static void testFuzzAndCeiling()
{
    std::printf ("[fuzz: random params / block sizes / sample rates]\n");
    std::mt19937 rng (1234);
    PortableUniform u (0, 1);
    for (double fs : { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        MasteringEngine e; e.prepare (fs, 4096);
        EngineSettings s;
        bool allFinite = true; float worstOver = -150.0f;
        const size_t total = (size_t) (fs * 6);
        std::vector<float> L (4097), R (4097);
        PortableNormal nd (0, 0.3f);
        size_t done = 0;
        while (done < total)
        {
            // random settings (within the plugin's parameter ranges)
            s.inputGainDb = -24 + 48 * u (rng);
            s.eqOn = u (rng) > 0.2f; s.eq.lowCutHz = 20 + 280 * u (rng) * (u (rng) > 0.5f);
            s.eq.lowShelfHz = 20 + 480 * u (rng); s.eq.lowShelfDb = -12 + 24 * u (rng);
            s.eq.midHz = 100 + 9900 * u (rng); s.eq.midDb = -12 + 24 * u (rng); s.eq.midQ = 0.1f + 9.9f * u (rng);
            s.eq.highShelfHz = 1000 + 19000 * u (rng); s.eq.highShelfDb = -12 + 24 * u (rng);
            s.compOn = u (rng) > 0.3f; s.comp.thresholdDb = -60 + 60 * u (rng); s.comp.ratio = 1 + 19 * u (rng);
            s.comp.attackMs = 0.1f + 100 * u (rng); s.comp.releaseMs = 10 + 2000 * u (rng); s.comp.kneeDb = 12 * u (rng) * (u (rng) > 0.3f);
            s.comp.makeupDb = 24 * u (rng); s.comp.mix = u (rng); s.comp.scHpfHz = 20 + 280 * u (rng);
            s.sat.enabled = u (rng) > 0.5f; s.sat.driveDb = 24 * u (rng); s.sat.mix = u (rng);
            s.widthOn = u (rng) > 0.3f; s.width.width = 2 * u (rng); s.width.monoBassHz = 20 + 480 * u (rng) * (u (rng) > 0.5f);
            s.limiterOn = true; s.limiter.inputGainDb = 24 * u (rng); s.limiter.ceilingDb = -12 * u (rng); s.limiter.releaseMs = 1 + 1000 * u (rng);
            s.outputGainDb = -12 * u (rng); s.bypass = false;
            s.drumsOn = u (rng) > 0.4f; s.drums.xLowHz = 40 + 360 * u (rng); s.drums.xHighHz = 1000 + 11000 * u (rng);
            for (auto& b : s.drums.band) { b.attack = 2 * u (rng) - 1; b.sustain = 2 * u (rng) - 1; b.gainDb = -12 + 24 * u (rng); b.solo = u (rng) > 0.85f; }
            s.punchOn = u (rng) > 0.5f; s.punch.thresholdDb = -40 * u (rng); s.punch.attackMs = 0.1f + 50 * u (rng);
            s.punch.releaseMs = 20 + 480 * u (rng); s.punch.mix = u (rng);
            s.clip.enabled = u (rng) > 0.5f; s.clip.driveDb = 12 * u (rng); s.clip.softness = u (rng);
            s.bass808On = u (rng) > 0.5f; s.bass808.freqHz = 40 + 160 * u (rng); s.bass808.mono = u (rng); s.bass808.glue = u (rng);
            s.bass808.harmonics = u (rng); s.bass808.character = u (rng); s.bass808.gainDb = -12 + 24 * u (rng);
            // monitor EQ is after the limiter and pads its boosts, so the ceiling still holds
            s.monitorEq.mode = (int) (u (rng) * 3); s.monitorEq.listenPhon = 20 + 80 * u (rng); s.monitorEq.refPhon = 20 + 80 * u (rng);
            e.setSettings (s);

            // a few hundred blocks at these settings, then check the ceiling once smoothers have settled
            const float ceil = s.limiter.ceilingDb;
            for (int rep = 0; rep < 40 && done < total; ++rep)
            {
                int n = (int) (u (rng) * 4097); // includes 0 and odd sizes
                for (int i = 0; i < n; ++i) { L[(size_t) i] = nd (rng) * (u (rng) < 0.001f ? 10.0f : 1.0f); R[(size_t) i] = nd (rng); }
                e.process (L.data(), R.data(), n);
                for (int i = 0; i < n; ++i)
                {
                    allFinite &= std::isfinite (L[(size_t) i]) && std::isfinite (R[(size_t) i]);
                    if (rep > 10) worstOver = std::max (worstOver, gainToDb (std::max (std::abs (L[(size_t) i]), std::abs (R[(size_t) i]))) - ceil);
                }
                done += (size_t) n;
            }
        }
        CHECK (allFinite, "fs=%g all output finite", fs);
        CHECK (worstOver <= 1e-3f, "fs=%g output never above ceiling (worst %+.4f dB)", fs, worstOver);
    }
}

static void testDenormalsAndSpeed()
{
    std::printf ("[performance / denormals]\n");
    const double fs = 48000;
    MasteringEngine e; auto s = neutral(); s.compOn = true; s.sat.enabled = true; s.sat.driveDb = 6;
    s.eq.lowShelfDb = 3; s.eq.lowCutHz = 30; s.width.monoBassHz = 120; s.limiter.inputGainDb = 6;
    e.setSettings (s); e.prepare (fs, 512);
    std::vector<float> L (512), R (512);
    auto run = [&] (bool loud, int blocks)
    {
        auto t0 = std::chrono::steady_clock::now();
        std::mt19937 rng (7); PortableNormal nd (0, 0.3f);
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 512; ++i) { L[(size_t) i] = loud ? nd (rng) : 0.0f; R[(size_t) i] = loud ? nd (rng) : 0.0f; }
            e.process (L.data(), R.data(), 512);
        }
        return std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    };
    const int blocks = (int) (fs * 10 / 512); // 10 s of audio
    const double tLoud = run (true, blocks);
    const double tSilent = run (false, blocks); // decaying tails -> denormal risk
    std::printf ("  10 s audio: loud %.3f s, silence-after-loud %.3f s (realtime factor %.0fx)\n", tLoud, tSilent, 10.0 / tLoud);
    CHECK (tSilent < tLoud * 1.3, "no denormal slowdown on silence (%.3f vs %.3f)", tSilent, tLoud);
    CHECK (std::isfinite (L[511]), "silence finite");
}

int main (int argc, char** argv)
{
    const bool skipSlow = argc > 1 && std::string (argv[1]) == "--fast";
    testBiquads();
    testEQ();
    testEqLowCutToggleClick();
    testCompressor();
    testSaturator();
    testWidth();
    testLimiter();
    testTruePeakMeter();
    testLoudness();
    testDrumCrossover();
    testDrumTransients();
    testDrumSteadyToneDistortion();
    testDrumSolo();
    test808Crossover();
    test808Harmonics();
    test808Glue();
    testClipper();
    testIso226();
    testMonitorEqFit();
    testMonitorEqRenderSafety();
    testThirdOctaveAnalyzer();
    testEngineLatencyAndTransparency();
    testToggleClicks();
    if (! skipSlow) testFuzzAndCeiling();
    testDenormalsAndSpeed();
    std::printf ("\n%d passed, %d failed\n", passes, failures);
    return failures == 0 ? 0 : 1;
}
