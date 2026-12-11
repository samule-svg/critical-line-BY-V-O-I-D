// Summit Master - equal-loudness contours (Fletcher-Munson / ISO 226), monitor EQ and analyzer
//
// Contour model: ISO 226:2003 parameter set (alpha_f, L_U, T_f at the 29 preferred
// one-third-octave frequencies 20 Hz .. 12.5 kHz) with the standard's formulas for
// phon -> dB SPL and dB SPL -> phon. Between table frequencies values are
// interpolated linearly over log-frequency.
#pragma once

#include "DspUtils.h"
#include <array>
#include <complex>

namespace summit
{
namespace iso226
{
    inline constexpr int kNum = 29;
    inline constexpr double f[kNum]  = { 20, 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630,
                                         800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500 };
    inline constexpr double af[kNum] = { 0.532, 0.506, 0.480, 0.455, 0.432, 0.409, 0.387, 0.367, 0.349, 0.330, 0.315,
                                         0.301, 0.288, 0.276, 0.267, 0.259, 0.253, 0.250, 0.246, 0.244, 0.243, 0.243,
                                         0.243, 0.242, 0.242, 0.245, 0.254, 0.271, 0.301 };
    inline constexpr double Lu[kNum] = { -31.6, -27.2, -23.0, -19.1, -15.9, -13.0, -10.3, -8.1, -6.2, -4.5, -3.1,
                                         -2.0, -1.1, -0.4, 0.0, 0.3, 0.5, 0.0, -2.7, -4.1, -1.0, 1.7,
                                         2.5, 1.2, -2.1, -7.1, -11.2, -10.7, -3.1 };
    inline constexpr double Tf[kNum] = { 78.5, 68.7, 59.5, 51.1, 44.0, 37.5, 31.5, 26.5, 22.1, 17.9, 14.4,
                                         11.4, 8.6, 6.2, 4.4, 3.0, 2.2, 2.4, 3.5, 1.7, -1.3, -4.2,
                                         -6.0, -5.4, -1.5, 6.0, 12.6, 13.9, 12.3 };

    // Sound pressure level (dB SPL) of a tone at table index i perceived at 'phon'.
    inline double splAtIndex (int i, double phon)
    {
        const double Af = 4.47e-3 * (std::pow (10.0, 0.025 * phon) - 1.15)
                        + std::pow (0.4 * std::pow (10.0, (Tf[i] + Lu[i]) / 10.0 - 9.0), af[i]);
        return 10.0 / af[i] * std::log10 (std::max (Af, 1e-30)) - Lu[i] + 94.0;
    }

    // Loudness level (phon) of a tone at table index i with level 'spl' dB SPL.
    // This is the exact algebraic inverse of splAtIndex(). (The inverse formula printed
    // in the standard uses rounded constants, 0.005135 and 94, and disagrees with the
    // forward formula by up to ~0.06 phon.) Below threshold it returns < 0 (inaudible).
    inline double phonAtIndex (int i, double spl)
    {
        const double Af = std::pow (10.0, af[i] * (spl + Lu[i] - 94.0) / 10.0);
        const double X = Af - std::pow (0.4 * std::pow (10.0, (Tf[i] + Lu[i]) / 10.0 - 9.0), af[i]) + 4.47e-3 * 1.15;
        return X > 0.0 ? 40.0 * std::log10 (X / 4.47e-3) : -20.0;
    }

    // Position of frequency hz in the table (fractional index), clamped to 20 Hz .. 12.5 kHz.
    inline double indexFor (double hz)
    {
        hz = clampT (hz, f[0], f[kNum - 1]);
        int i = 0;
        while (i < kNum - 2 && hz > f[i + 1]) ++i;
        return i + std::log (hz / f[i]) / std::log (f[i + 1] / f[i]);
    }

    inline double spl (double hz, double phon)
    {
        const double x = indexFor (hz);
        const int i = std::min ((int) x, kNum - 2);
        const double t = x - i;
        return splAtIndex (i, phon) * (1.0 - t) + splAtIndex (i + 1, phon) * t;
    }

    inline double phon (double hz, double splDb)
    {
        const double x = indexFor (hz);
        const int i = std::min ((int) x, kNum - 2);
        const double t = x - i;
        return phonAtIndex (i, splDb) * (1.0 - t) + phonAtIndex (i + 1, splDb) * t;
    }

    // Change in hearing sensitivity between two listening levels, normalised at 1 kHz.
    // Positive = at 'listenPhon' the ear needs this many dB MORE at hz than at 'refPhon'
    // to keep the same balance (i.e. how much quieter listening loses at that frequency).
    inline double sensitivityLossDb (double hz, double listenPhon, double refPhon)
    {
        return (spl (hz, listenPhon) - listenPhon) - (spl (hz, refPhon) - refPhon);
    }
} // namespace iso226

//==============================================================================
// Monitor EQ that follows the difference between two equal-loudness contours.
//   Compensate: boosts what the ear loses at a quiet listening level, so quiet
//               monitoring sounds balanced like the reference level.
//   Simulate:   applies that loss, so you hear how quiet playback will sound.
// Realised as 7 minimum-phase sections (zero latency) whose gains are fitted to the
// target curve by Gauss-Newton least squares. Always pads its output so that the
// largest boost is at 0 dB (never clips the monitor path).
// NEVER active while the host renders (see EngineSettings::offlineRender).
class LoudnessCompensation
{
public:
    enum Mode { off = 0, compensate = 1, simulate = 2 };
    static constexpr int kSections = 7;

    struct Settings { int mode = off; float listenPhon = 60.0f, refPhon = 83.0f; };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        glide = (float) std::exp (-32.0 / (0.05 * fs));
        fitted = false;
        cur = {};
        fitG = {};
        refit();
        fitToCompletion();
        cur = tgt;
        wet.reset (fs, 0.03, settings.mode != off ? 1.0f : 0.0f);
        reset();
        updateCoeffs();
    }

    void reset() { for (auto& ch : filt) for (auto& b : ch) b.reset(); }

    void setSettings (const Settings& s, bool rendering) noexcept
    {
        const bool changed = s.mode != settings.mode || std::abs (s.listenPhon - settings.listenPhon) > 0.05f
                          || std::abs (s.refPhon - settings.refPhon) > 0.05f;
        settings = s;
        // When rendering it switches off immediately (no fade): nothing of it may be printed.
        active = s.mode != off && ! rendering;
        wet.setTarget (active ? 1.0f : 0.0f);
        if (rendering)
            wet.snapToTarget();
        if (changed || ! fitted)
            refit();
    }

    bool isActive() const noexcept { return active || wet.isSmoothing() || wet.getCurrent() > 0.0f; }

    // Runs the remaining solver iterations at once (prepare / tests / GUI preview).
    void fitToCompletion() noexcept { while (itersLeft > 0) iterate(); }

    void process (float* L, float* R, int n) noexcept
    {
        // Incremental fit: one Gauss-Newton step per audio block (~0.05 ms) instead of
        // the whole fit (~1 ms) in one go, which could cause dropouts at small buffer
        // sizes while the Listen knob is being moved.
        if (itersLeft > 0)
            iterate();
        if (! isActive())
            return;
        for (int start = 0; start < n; start += 32)
        {
            const int m = std::min (32, n - start);
            stepGains();
            for (int i = start; i < start + m; ++i)
            {
                const float w = wet.next();
                float l = L[i], r = R[i];
                for (int b = 0; b < kSections; ++b) { l = filt[0][b].process (l); r = filt[1][b].process (r); }
                l *= padGain; r *= padGain;
                L[i] += w * (l - L[i]);
                R[i] += w * (r - R[i]);
            }
        }
    }

    // Target and fitted response (dB) for the GUI / tests.
    double targetDb (double hz) const
    {
        if (settings.mode == off) return 0.0;
        const double loss = iso226::sensitivityLossDb (hz, settings.listenPhon, settings.refPhon);
        return settings.mode == compensate ? loss : -loss;
    }
    double fittedDb (double hz) const { return responseDb (tgt, hz); }
    float getPadDb() const noexcept { return tgt.pad; }

private:
    struct Gains { double g[kSections] = {}; float pad = 0.0f; };

    // three low shelves follow the long, gradual bass rise; two bells and a high
    // shelf follow the presence dip and the treble rise
    // (the 6.3 kHz bell is needed at high sample rates, where the high shelf has no
    // Nyquist "cramping" to help follow the steep 4-10 kHz rise)
    static constexpr double kFreq[kSections] = { 40.0, 150.0, 600.0, 1600.0, 3500.0, 6300.0, 9000.0 };
    static constexpr double kQ[kSections] = { 0.7071, 0.7071, 0.7071, 1.0, 1.2, 1.4, 0.7071 };

    BiquadCoeffs section (int b, double gainDb) const
    {
        if (b <= 2) return BiquadCoeffs::lowShelf (fs, kFreq[b], kQ[b], gainDb);
        if (b <= 5) return BiquadCoeffs::peak (fs, kFreq[b], kQ[b], gainDb);
        return BiquadCoeffs::highShelf (fs, kFreq[b], kQ[b], gainDb);
    }

    double responseDb (const Gains& gs, double hz) const
    {
        double db = 0.0;
        for (int b = 0; b < kSections; ++b)
            db += 20.0 * std::log10 (section (b, gs.g[b]).magnitudeAt (fs, std::min (hz, fs * 0.49)));
        return db;
    }

    static constexpr int P = 40; // fit points, 20 Hz .. 12.5 kHz

    void refit() noexcept
    {
        fitted = true;
        if (settings.mode == off)
        {
            fitG = {};
            itersLeft = 0;
            tgt = fitG;
            return;
        }
        for (int k = 0; k < P; ++k)
        {
            hzP[k] = 20.0 * std::pow (12500.0 / 20.0, k / (double) (P - 1));
            tP[k] = targetDb (hzP[k]);
        }
        itersLeft = 20; // warm start from the previous solution: usually converges in a few
    }

    double sectionDb (int b, double gainDb, double hz) const
    {
        return 20.0 * std::log10 (section (b, gainDb).magnitudeAt (fs, std::min (hz, fs * 0.49)));
    }

    void iterate() noexcept
    {
        // Each section's response is computed once per point; perturbing section b's
        // gain only changes section b, so the Jacobian needs one extra evaluation per
        // section and point (not a whole-cascade evaluation).
        double r[P], J[P][kSections];
        for (int k = 0; k < P; ++k)
        {
            double sum = 0.0;
            for (int b = 0; b < kSections; ++b)
            {
                const double base = sectionDb (b, fitG.g[b], hzP[k]);
                sum += base;
                J[k][b] = (sectionDb (b, fitG.g[b] + 0.01, hzP[k]) - base) / 0.01;
            }
            r[k] = sum - tP[k];
        }
        double A[kSections][kSections] = {}, v[kSections] = {};
        for (int a = 0; a < kSections; ++a)
        {
            for (int b = 0; b < kSections; ++b)
                for (int k = 0; k < P; ++k) A[a][b] += J[k][a] * J[k][b];
            for (int k = 0; k < P; ++k) v[a] -= J[k][a] * r[k];
            A[a][a] *= 1.0 + 1e-3; // a little Levenberg damping
            A[a][a] += 1e-6;
        }
        double step[kSections];
        double maxStep = 0.0;
        if (solve (A, v, step))
            for (int b = 0; b < kSections; ++b)
            {
                fitG.g[b] = clampT (fitG.g[b] + step[b], -30.0, 30.0);
                maxStep = std::max (maxStep, std::abs (step[b]));
            }
        itersLeft = (maxStep < 1e-4) ? 0 : itersLeft - 1;

        // pad so the largest boost (20 Hz .. Nyquist) sits at 0 dB - recomputed every
        // step so the monitor path can't clip even while the fit is converging
        double peak = 0.0;
        for (int k = 0; k < 48; ++k)
            peak = std::max (peak, responseDb (fitG, 20.0 * std::pow (1000.0, k / 47.0)));
        fitG.pad = (float) -peak;
        tgt = fitG;
    }

    static bool solve (double A[kSections][kSections], double v[kSections], double x[kSections]) noexcept
    {
        constexpr int N = kSections;
        double M[N][N + 1];
        for (int i = 0; i < N; ++i) { for (int j = 0; j < N; ++j) M[i][j] = A[i][j]; M[i][N] = v[i]; }
        for (int c = 0; c < N; ++c)
        {
            int p = c;
            for (int i = c + 1; i < N; ++i) if (std::abs (M[i][c]) > std::abs (M[p][c])) p = i;
            if (std::abs (M[p][c]) < 1e-12) return false;
            for (int j = 0; j <= N; ++j) std::swap (M[c][j], M[p][j]);
            for (int i = 0; i < N; ++i)
            {
                if (i == c) continue;
                const double f = M[i][c] / M[c][c];
                for (int j = c; j <= N; ++j) M[i][j] -= f * M[c][j];
            }
        }
        for (int i = 0; i < N; ++i) x[i] = M[i][N] / M[i][i];
        return true;
    }

    void stepGains() noexcept
    {
        bool changed = false;
        for (int b = 0; b < kSections; ++b)
        {
            const double nv = tgt.g[b] + (cur.g[b] - tgt.g[b]) * glide;
            const double v = std::abs (nv - tgt.g[b]) < 1e-4 ? tgt.g[b] : nv;
            if (! sameValue (v, cur.g[b])) { cur.g[b] = v; changed = true; }
        }
        const float np = tgt.pad + (cur.pad - tgt.pad) * glide;
        cur.pad = std::abs (np - tgt.pad) < 1e-4f ? tgt.pad : np;
        padGain = dbToGain (cur.pad);
        if (changed) updateCoeffs();
    }

    void updateCoeffs() noexcept
    {
        for (int b = 0; b < kSections; ++b)
        {
            const auto c = section (b, cur.g[b]);
            filt[0][b].setCoeffs (c);
            filt[1][b].setCoeffs (c);
        }
        padGain = dbToGain (cur.pad);
    }

    double fs = 48000.0;
    float glide = 0.9f, padGain = 1.0f;
    bool fitted = false, active = false;
    Settings settings;
    Gains tgt, cur, fitG;
    double hzP[P] {}, tP[P] {};
    int itersLeft = 0;
    Biquad filt[2][kSections];
    LinearSmoother wet;
};

//==============================================================================
// One-third-octave band analyzer (used by the GUI; lives here so it can be tested).
class ThirdOctaveAnalyzer
{
public:
    static constexpr int kMaxSize = 1 << 16; // up to 65536 points (192 kHz)
    static constexpr int kBands = 31;        // 20 Hz .. 20 kHz

    // ~0.34 s window at any rate: 16384 @ 44.1/48 kHz, 32768 @ 88.2/96, 65536 @ 176.4/192.
    // The 20 Hz band is only 4.6 Hz wide, so it needs <= ~3 Hz bins to be measured.
    static int sizeFor (double fs)
    {
        int n = 1 << 14;
        while (n < kMaxSize && fs / n > 3.0) n <<= 1;
        return n;
    }

    static double bandCentre (int b) { return 1000.0 * std::pow (2.0, (b - 17) / 3.0); }

    // x: sizeFor(fs) samples (oldest first). Result: band levels in dB relative to a
    // full-scale sine (a 0 dBFS sine reads 0 dB in its band).
    void analyse (const float* x, double fs, std::array<float, kBands>& out)
    {
        const int kSize = sizeFor (fs);
        if ((int) window.size() != kSize)
        {
            window.resize ((size_t) kSize);
            winPow = 0.0;
            for (int i = 0; i < kSize; ++i)
            {
                window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * kPi * i / (kSize - 1));
                winPow += window[(size_t) i] * window[(size_t) i];
            }
            buf.resize ((size_t) kSize);
        }
        for (int i = 0; i < kSize; ++i) buf[(size_t) i] = { x[i] * window[(size_t) i], 0.0 };
        fft (buf);
        const double binHz = fs / kSize;
        const double norm = 2.0 / ((double) kSize * winPow);
        for (int b = 0; b < kBands; ++b)
        {
            const double fc = bandCentre (b), lo = fc / std::pow (2.0, 1.0 / 6.0), hi = fc * std::pow (2.0, 1.0 / 6.0);
            double p = 0.0;
            const int k0 = (int) std::ceil (lo / binHz), k1 = std::min ((int) std::floor (hi / binHz), kSize / 2 - 1);
            if (k1 >= k0 && k0 >= 1)
                for (int k = k0; k <= k1; ++k) p += std::norm (buf[(size_t) k]);
            else
            {
                // band narrower than one bin: use the density of the nearest bin
                const int k = clampT ((int) std::lround (fc / binHz), 1, kSize / 2 - 1);
                p = std::norm (buf[(size_t) k]) * (hi - lo) / binHz;
            }
            if (hi > fs * 0.5) p = 0.0; // band above Nyquist
            out[(size_t) b] = (float) (10.0 * std::log10 (std::max (p * norm / 0.5, 1e-15)));
        }
    }

    // In-place iterative radix-2 FFT.
    static void fft (std::vector<std::complex<double>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = -2.0 * kPi / (double) len;
            const std::complex<double> wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<double> w (1.0, 0.0);
                for (size_t k = 0; k < len / 2; ++k)
                {
                    const auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v;
                    a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }

private:
    std::vector<double> window;
    std::vector<std::complex<double>> buf;
    double winPow = 1.0;
};

} // namespace summit
