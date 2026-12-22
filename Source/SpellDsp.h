#pragma once
// Spell Builder: small offline DSP toolkit. Everything here makes whole sounds into buffers (not real time).
#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>
#include <functional>

#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace sb
{
// turns very small numbers into zero while it lives (tiny decaying values are extremely slow on the CPU otherwise)
struct NoDenormals
{
#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
    unsigned int old;
    NoDenormals() : old(_mm_getcsr()) { _mm_setcsr(old | 0x8040); }
    ~NoDenormals() { _mm_setcsr(old); }
#elif defined(__aarch64__)
    uint64_t old;
    NoDenormals() { asm volatile("mrs %0, fpcr" : "=r"(old)); const uint64_t v = old | (1ull << 24); asm volatile("msr fpcr, %0" : : "r"(v)); }
    ~NoDenormals() { asm volatile("msr fpcr, %0" : : "r"(old)); }
#else
    NoDenormals() {}
#endif
};

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

using Buf = std::vector<double>;

inline double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline double dbToGain(double db) { return std::pow(10.0, db / 20.0); }
inline double smooth01(double t) { t = clampd(t, 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }

// ------------------------------------------------------------------ random numbers (one stream per sound: same seed = same sound)
struct Rng
{
    uint64_t s = 88172645463325252ull;
    explicit Rng(uint64_t seed = 1) { seedWith(seed); }
    void seedWith(uint64_t seed) { s = seed * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull; if (s == 0) s = 1; for (int i = 0; i < 4; ++i) next64(); }
    uint64_t next64() { s ^= s >> 12; s ^= s << 25; s ^= s >> 27; return s * 2685821657736338717ull; }
    double uni() { return (double) (next64() >> 11) * (1.0 / 9007199254740992.0); }          // 0..1
    double bi() { return uni() * 2.0 - 1.0; }                                               // -1..1
    double range(double a, double b) { return a + (b - a) * uni(); }
    int irange(int a, int b) { return a + (int) std::floor(uni() * (double) (b - a + 1) - 1e-9); } // a..b
    double gauss() { double u = std::max(1e-12, uni()), v = uni(); return std::sqrt(-2.0 * std::log(u)) * std::cos(kTwoPi * v); }
    bool chance(double p) { return uni() < p; }
    uint64_t fork() { return next64() ^ 0xA5A5A5A5DEADBEEFull; }
};

// ------------------------------------------------------------------ noise
struct Pink
{
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    double tick(double w)
    {
        b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856; b4 = 0.55000 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.0168980;
        const double o = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362; b6 = w * 0.115926; return o * 0.11;
    }
};
struct Brown { double y = 0; double tick(double w) { y = (y + 0.02 * w) * 0.997; return y * 3.5; } };

// smooth random curve: values -1..1 that wander at roughly `rate` changes per second (cubic interpolation of random points)
struct Wander
{
    double rate = 2.0, ph = 0.0, a = 0, b = 0, c = 0, d = 0; Rng* r = nullptr; double sr = 48000;
    void init(Rng& g, double samplerate, double changesPerSec) { r = &g; sr = samplerate; rate = changesPerSec; a = g.bi(); b = g.bi(); c = g.bi(); d = g.bi(); ph = g.uni(); }
    double tick()
    {
        ph += rate / sr;
        while (ph >= 1.0) { ph -= 1.0; a = b; b = c; c = d; d = r->bi(); }
        const double t = ph, t2 = t * t, t3 = t2 * t;
        return 0.5 * ((2 * b) + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3);
    }
};

// ------------------------------------------------------------------ filters
// state variable filter (TPT): set cutoff/Q per sample if needed
struct Svf
{
    double ic1 = 0, ic2 = 0, g = 0.1, k = 1.0, a1 = 0, a2 = 0, a3 = 0; double sr = 48000;
    double lp = 0, bp = 0, hp = 0;
    void set(double fc, double q)
    {
        fc = clampd(fc, 5.0, sr * 0.49);
        g = std::tan(kPi * fc / sr); k = 1.0 / std::max(0.05, q);
        a1 = 1.0 / (1.0 + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void init(double samplerate, double fc, double q) { sr = samplerate; set(fc, q); }
    void tick(double v0)
    {
        const double v3 = v0 - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; lp = v2; bp = v1; hp = v0 - k * v1 - v2;
    }
    double lpf(double x) { tick(x); return lp; }
    double bpf(double x) { tick(x); return bp; }
    double hpf(double x) { tick(x); return hp; }
};
struct OnePole
{
    double a = 0, y = 0;
    void setLP(double fc, double sr) { a = std::exp(-kTwoPi * clampd(fc, 1.0, sr * 0.45) / sr); }
    double lp(double x) { y = x + a * (y - x); return y; }
    double hp(double x) { return x - lp(x); }
};
// resonator: rings at f for about tau seconds (bandpass, peak gain ~1 for an impulse scaled by (1-r))
struct Reso
{
    double b1 = 0, b2 = 0, y1 = 0, y2 = 0, g = 0;
    void set(double f, double tau, double sr)
    {
        f = clampd(f, 10.0, sr * 0.45);
        const double r = std::exp(-1.0 / (std::max(1e-4, tau) * sr));
        b1 = 2.0 * r * std::cos(kTwoPi * f / sr); b2 = -r * r; g = (1.0 - r * r) * 0.5;
    }
    double tick(double x) { const double y = g * x + b1 * y1 + b2 * y2; y2 = y1; y1 = y; return y; }
};
// first-order allpass (for dispersion / decorrelation)
struct Ap1 { double a = 0.5, x1 = 0, y1 = 0; double tick(double x) { const double y = -a * x + x1 + a * y1; x1 = x; y1 = y; return y; } };
// Schroeder allpass with a delay line (diffusion)
struct ApDelay
{
    std::vector<double> d; int i = 0; double g = 0.6;
    void init(int len, double gain) { d.assign((size_t) std::max(1, len), 0.0); i = 0; g = gain; }
    double tick(double x) { const double z = d[(size_t) i]; const double v = x + g * z; d[(size_t) i] = v; i = (i + 1) % (int) d.size(); return z - g * v; }
};
struct DcBlock { double x1 = 0, y1 = 0, R = 0.9995; double tick(double x) { const double y = x - x1 + R * y1; x1 = x; y1 = y; return y; } };

// ------------------------------------------------------------------ oscillators
struct Osc
{
    double ph = 0; double sr = 48000;
    static double blep(double t, double dt)
    {
        if (t < dt) { t /= dt; return t + t - t * t - 1.0; }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
        return 0.0;
    }
    double sine(double f) { const double v = std::sin(kTwoPi * ph); ph += f / sr; ph -= std::floor(ph); return v; }
    double saw(double f)
    {
        const double dt = clampd(f / sr, 1e-6, 0.45);
        double v = 2.0 * ph - 1.0; v -= blep(ph, dt);
        ph += dt; ph -= std::floor(ph); return v;
    }
    double pulse(double f, double pw)
    {
        const double dt = clampd(f / sr, 1e-6, 0.45);
        double v = ph < pw ? 1.0 : -1.0;
        v += blep(ph, dt); double t2 = ph - pw; t2 -= std::floor(t2); v -= blep(t2, dt);
        ph += dt; ph -= std::floor(ph); return v;
    }
    double tri(double f) { const double v = 1.0 - 4.0 * std::fabs(ph - 0.5); ph += f / sr; ph -= std::floor(ph); return v; }
};

inline double softclip(double x) { return std::tanh(x); }
inline double fold(double x) { // gentle wavefolder
    x *= 0.5; x = x - 4.0 * std::floor((x + 1.0) / 4.0); return (x > 1.0 ? 2.0 - x : x) * 1.0; }

// ------------------------------------------------------------------ envelopes (t in seconds from the start of the piece)
inline double envAD(double t, double att, double dec, double curve = 1.0)
{
    if (t < 0) return 0.0;
    if (t < att) return std::pow(t / std::max(1e-6, att), curve);
    return std::exp(-(t - att) / std::max(1e-6, dec));
}
// rises over `att`, holds, fades over `rel` at the end of len
inline double envASR(double t, double len, double att, double rel, double curveA = 1.0, double curveR = 1.0)
{
    if (t < 0 || t > len) return 0.0;
    double a = att > 0 ? std::pow(clampd(t / att, 0.0, 1.0), curveA) : 1.0;
    double r = rel > 0 ? std::pow(clampd((len - t) / rel, 0.0, 1.0), curveR) : 1.0;
    return a * r;
}
// swell that grows (exponential-ish) to 1 at `len` (a riser)
inline double envRise(double t, double len, double curve = 2.0) { if (t < 0) return 0; if (t > len) return 1.0; return std::pow(t / std::max(1e-6, len), curve); }
} // namespace sb
