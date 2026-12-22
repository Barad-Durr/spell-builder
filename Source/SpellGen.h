#pragma once
// Spell Builder: sound generators. Each makes one mono layer (envelope included) as a buffer of doubles.
#include "SpellDsp.h"

namespace sb
{
struct Gen
{
    double sr = 48000;
    explicit Gen(double samplerate) : sr(samplerate) {}
    int N(double sec) const { return std::max(1, (int) std::lround(sec * sr)); }

    // ---------------------------------------------------------------- whoosh: band of pink noise sweeping f0 -> f1, loudest at `peak` (0..1)
    Buf whoosh(double len, double f0, double f1, double q, double peak, double air, Rng& g, double steep = 2.0)
    {
        const int n = N(len); Buf o((size_t) n);
        Pink pk; Svf bp, hp; bp.init(sr, f0, q); hp.init(sr, 4000, 0.7);
        Wander w; w.init(g, sr, 9.0);
        const double pkT = clampd(peak, 0.05, 0.95);
        for (int i = 0; i < n; ++i)
        {
            const double u = (double) i / n;
            const double f = f0 * std::pow(f1 / f0, u);
            bp.set(f * (1.0 + 0.06 * w.tick()), q);
            const double x = pk.tick(g.bi());
            double e = u < pkT ? std::pow(u / pkT, steep) : std::pow(1.0 - (u - pkT) / (1.0 - pkT), 1.4);
            o[(size_t) i] = (bp.bpf(x) * 2.2 + hp.hpf(x) * air * u) * e;
        }
        return o;
    }

    // ---------------------------------------------------------------- sub: sine falling f0 -> f1 (glide time constant), decaying
    Buf subDrop(double len, double f0, double f1, double glide, double decay, double drive, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n); double ph = g.uni() * 0.1;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / sr;
            const double f = f1 + (f0 - f1) * std::exp(-t / std::max(1e-3, glide));
            ph += f / sr;
            const double e = std::min(1.0, t / 0.003) * std::exp(-t / std::max(1e-3, decay));
            o[(size_t) i] = std::tanh(std::sin(kTwoPi * ph) * (1.0 + drive)) / std::tanh(1.0 + drive) * e;
        }
        return o;
    }

    // ---------------------------------------------------------------- burst: noise blast with a low-pass falling lp0 -> lp1, fast attack
    Buf burst(double len, double lp0, double lp1, double decay, double att, bool pink, Rng& g, double q = 0.8)
    {
        const int n = N(len); Buf o((size_t) n);
        Pink pk; Svf lp; lp.init(sr, lp0, q);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / sr;
            const double f = lp1 + (lp0 - lp1) * std::exp(-t / std::max(1e-3, decay * 0.6));
            lp.set(f, q);
            const double x = pink ? pk.tick(g.bi()) * 2.5 : g.bi();
            const double e = (att > 0 ? std::min(1.0, t / att) : 1.0) * std::exp(-t / std::max(1e-3, decay));
            o[(size_t) i] = lp.lpf(x) * e;
        }
        return o;
    }

    // ---------------------------------------------------------------- click: very short broadband transient (the "crack" at the front of hits)
    Buf click(double ms, double bright, Rng& g)
    {
        const int n = N(ms / 1000.0 * 6.0); Buf o((size_t) n);
        Svf hp; hp.init(sr, 400 + 2600 * bright, 0.7);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / sr;
            o[(size_t) i] = hp.hpf(g.bi()) * std::exp(-t / (ms / 1000.0)) * 1.6;
        }
        return o;
    }

    // ---------------------------------------------------------------- grains: little events, each a ringing band at a random pitch (crackle, debris, rustle...)
    // rate(t) events per second; fLo..fHi log-uniform; tau = ring time; amp spread: big ones are rarer (pareto)
    Buf grains(double len, const std::function<double(double)>& rate, double fLo, double fHi, double tauLo, double tauHi,
               double q, double pareto, Rng& g, double noiseLenMs = 0.0)
    {
        const int n = N(len); Buf o((size_t) n, 0.0);
        double t = 0.0;
        int guard = 0;
        while (t < len && guard++ < 200000)
        {
            const double r = std::max(0.05, rate(t));
            t += -std::log(std::max(1e-9, g.uni())) / r;
            if (t >= len) break;
            const double f = fLo * std::pow(fHi / fLo, g.uni());
            const double tau = tauLo * std::pow(tauHi / tauLo, g.uni());
            double a = std::pow(std::max(1e-3, g.uni()), -1.0 / pareto); a = std::min(a, 12.0) / 12.0;
            const int start = (int) (t * sr), m = std::min(n - start, N(tau * 7.0 + noiseLenMs / 1000.0));
            if (m <= 2) continue;
            Svf bp; bp.init(sr, f, q);
            const double nl = noiseLenMs / 1000.0;
            for (int k = 0; k < m; ++k)
            {
                const double tt = (double) k / sr;
                double ex = nl > 0 ? (tt < nl ? g.bi() * (1.0 - tt / nl) : 0.0) : (k < 2 ? g.bi() * 4.0 : 0.0);
                const double y = bp.bpf(ex) * std::exp(-tt / tau);
                o[(size_t) (start + k)] += y * a * 3.0;
            }
        }
        return o;
    }

    // ---------------------------------------------------------------- modal: decaying sine partials (bells, glass, stone, wood)
    struct Mode { double f, tau, amp; };
    Buf modal(double len, const std::vector<Mode>& modes, double attackMs, Rng& g, double driftCents = 0.0)
    {
        const int n = N(len); Buf o((size_t) n, 0.0);
        for (const auto& m : modes)
        {
            if (m.f <= 0 || m.f > sr * 0.45 || m.amp <= 0) continue;
            double ph = g.uni();
            const double drift = std::pow(2.0, driftCents * g.bi() / 1200.0);
            const int mN = std::min(n, N(m.tau * 8.0 + attackMs / 1000.0));
            for (int i = 0; i < mN; ++i)
            {
                const double t = (double) i / sr;
                const double f = m.f * (1.0 + (drift - 1.0) * std::min(1.0, t / 0.5));
                ph += f / sr;
                const double a = attackMs > 0 ? std::min(1.0, t / (attackMs / 1000.0)) : 1.0;
                o[(size_t) i] += std::sin(kTwoPi * ph) * m.amp * a * std::exp(-t / m.tau);
            }
        }
        return o;
    }

    // ---------------------------------------------------------------- formant voice: sung vowel on pitch f0(t) (choir, wail, moan)
    struct Vowel { double f[4]; double a[4]; };
    static Vowel vowel(int v) // 0 a, 1 o, 2 u, 3 e, 4 i
    {
        static const Vowel V[5] = {
            { { 800, 1150, 2900, 3900 }, { 1.0, 0.5, 0.025, 0.012 } },
            { { 450, 800, 2830, 3800 }, { 1.0, 0.28, 0.02, 0.01 } },
            { { 325, 700, 2700, 3800 }, { 1.0, 0.16, 0.012, 0.006 } },
            { { 400, 1600, 2700, 3300 }, { 1.0, 0.2, 0.08, 0.05 } },
            { { 290, 1870, 2800, 3250 }, { 1.0, 0.1, 0.1, 0.06 } } };
        return V[std::max(0, std::min(4, v))];
    }
    Buf voice(double len, const std::function<double(double)>& f0, int v0, int v1, double formantShift, double breath,
              double vibHz, double vibCents, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n);
        Osc src; src.sr = sr; src.ph = g.uni();
        Svf fm[4]; for (auto& s : fm) s.init(sr, 500, 8);
        Wander jit; jit.init(g, sr, 6.0);
        const Vowel A = vowel(v0), B = vowel(v1);
        const double vp = g.uni();
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / sr, u = (double) i / n;
            const double vib = std::pow(2.0, (vibCents * std::sin(kTwoPi * (vibHz * t + vp)) * std::min(1.0, t / 0.35) + 8.0 * jit.tick()) / 1200.0);
            const double f = f0(t) * vib;
            const double x = src.saw(f) * 0.6 + g.bi() * breath;
            double y = 0;
            for (int k = 0; k < 4; ++k)
            {
                const double ff = lerp(A.f[k], B.f[k], u) * formantShift, aa = lerp(A.a[k], B.a[k], u);
                fm[k].set(ff, 6.0 + k * 2.0);
                y += fm[k].bpf(x) * aa;
            }
            o[(size_t) i] = y * 1.4;
        }
        return o;
    }

    // ---------------------------------------------------------------- whisper: breathy noise through moving vowels, in syllables
    Buf whisper(double len, double sylRate, double formantShift, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0);
        Svf fm[3], hs; for (auto& s : fm) s.init(sr, 600, 5); hs.init(sr, 5500, 1.2);
        double t = g.range(0.0, 0.1);
        std::vector<std::pair<double, double>> syl; // start, length
        while (t < len) { const double L = g.range(0.6, 1.4) / sylRate; syl.push_back({ t, L }); t += L * g.range(0.75, 1.25); }
        size_t si = 0; Vowel cur = vowel(g.irange(0, 4)), nxt = vowel(g.irange(0, 4)); double sss = 0;
        for (int i = 0; i < n; ++i)
        {
            const double tt = (double) i / sr;
            while (si + 1 < syl.size() && tt >= syl[si + 1].first) { ++si; cur = nxt; nxt = vowel(g.irange(0, 4)); sss = g.chance(0.35) ? g.range(0.4, 1.0) : 0.0; }
            const double s0 = syl[si].first, sl = syl[si].second, u = clampd((tt - s0) / sl, 0.0, 1.0);
            const double e = std::sin(kPi * u) * (tt >= s0 ? 1.0 : 0.0);
            const double x = g.bi();
            double y = 0;
            for (int k = 0; k < 3; ++k) { fm[k].set(lerp(cur.f[k], nxt.f[k], u) * formantShift, 7.0); y += fm[k].bpf(x) * cur.a[k]; }
            const double s = hs.bpf(x) * sss * (u < 0.35 ? 1.0 - u / 0.35 : 0.0);
            o[(size_t) i] = (y * 1.6 + s * 0.8) * e;
        }
        return o;
    }

    // ---------------------------------------------------------------- buzz: jittery electrical hum (arcs, tesla, static)
    Buf buzz(double len, const std::function<double(double)>& f0, double jitter, double bright, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n);
        double ph = 0, per = 1.0; Svf hp, peak; hp.init(sr, 90, 0.7); peak.init(sr, 1800 + 2500 * bright, 1.5);
        double amp = 1.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / sr;
            ph += f0(t) / sr * per;
            double v = 0;
            if (ph >= 1.0) { ph -= std::floor(ph); per = 1.0 + jitter * g.bi(); amp = 0.4 + 0.6 * g.uni(); v = 1.0; }
            const double saw = (2.0 * ph - 1.0) * amp + v * 0.0;
            const double x = saw + g.bi() * 0.15 * bright;
            const double y = hp.hpf(x);
            o[(size_t) i] = y * 0.7 + peak.bpf(y) * (1.2 * bright);
        }
        return o;
    }

    // ---------------------------------------------------------------- zap: a fast falling chirp (laser / electric spit)
    Buf zap(double len, double f0, double f1, double decay, double noise, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n); double ph = 0; Svf hp; hp.init(sr, 200, 0.7);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / sr, u = (double) i / n;
            const double f = f0 * std::pow(f1 / f0, std::pow(u, 0.6));
            ph += f / sr * (1.0 + noise * 0.3 * g.bi());
            const double x = std::sin(kTwoPi * ph) * 0.7 + (ph - std::floor(ph) < 0.5 ? 0.3 : -0.3);
            o[(size_t) i] = hp.hpf(x) * std::exp(-t / decay) * std::min(1.0, t / 0.001);
        }
        return o;
    }

    // ---------------------------------------------------------------- rumble: brown noise, low-passed, slowly breathing
    Buf rumble(double len, double lp, double amRate, double amDepth, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n); Brown br; Svf f; f.init(sr, lp, 0.7); Wander w; w.init(g, sr, amRate);
        for (int i = 0; i < n; ++i)
        {
            const double m = 1.0 - amDepth + amDepth * (0.5 + 0.5 * w.tick());
            o[(size_t) i] = f.lpf(br.tick(g.bi())) * m * m;
        }
        return o;
    }

    // ---------------------------------------------------------------- twinkles: tiny sine sparkles (shimmer, glitter, stars)
    Buf twinkles(double len, const std::function<double(double)>& rate, double fLo, double fHi, double tauLo, double tauHi,
                 const std::vector<double>* scale, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0); double t = 0.0; int guard = 0;
        while (t < len && guard++ < 100000)
        {
            t += -std::log(std::max(1e-9, g.uni())) / std::max(0.05, rate(t));
            if (t >= len) break;
            double f = fLo * std::pow(fHi / fLo, g.uni());
            if (scale && !scale->empty())
            {   // snap to the nearest note of the given pitch set (any octave)
                double best = f, bd = 1e9;
                for (double s : *scale) for (int oc = -3; oc <= 6; ++oc) { const double c = s * std::pow(2.0, oc); const double d = std::fabs(std::log(c / f)); if (d < bd) { bd = d; best = c; } }
                f = best;
            }
            const double tau = tauLo * std::pow(tauHi / tauLo, g.uni());
            const double a = g.range(0.25, 1.0);
            const int start = (int) (t * sr), m = std::min(n - start, N(tau * 6.0));
            double ph = g.uni();
            const double att = g.range(0.001, 0.006);
            for (int k = 0; k < m; ++k)
            {
                const double tt = (double) k / sr; ph += f / sr;
                o[(size_t) (start + k)] += std::sin(kTwoPi * ph) * a * std::min(1.0, tt / att) * std::exp(-tt / tau);
            }
        }
        return o;
    }

    // ---------------------------------------------------------------- pad: detuned saws (several notes), low-passed, slow swell
    Buf pad(double len, const std::vector<double>& freqs, double detuneCents, double cutoff, double att, double rel, Rng& g, double res = 0.8)
    {
        const int n = N(len); Buf o((size_t) n, 0.0);
        Svf lp; lp.init(sr, cutoff, res);
        std::vector<Osc> os; std::vector<double> fr;
        for (double f : freqs) for (int k = 0; k < 3; ++k) { Osc x; x.sr = sr; x.ph = g.uni(); os.push_back(x); fr.push_back(f * std::pow(2.0, (k - 1) * detuneCents / 1200.0 + g.bi() * 3.0 / 1200.0)); }
        Wander w; w.init(g, sr, 0.7);
        const double norm = 1.0 / std::sqrt((double) std::max<size_t>(1, os.size()));
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / sr;
            double x = 0; for (size_t k = 0; k < os.size(); ++k) x += os[k].saw(fr[k]);
            lp.set(cutoff * (1.0 + 0.25 * w.tick()), res);
            o[(size_t) i] = lp.lpf(x * norm) * envASR(t, len, att, rel, 1.5, 1.3);
        }
        return o;
    }

    // ---------------------------------------------------------------- pluck: Karplus-Strong string (harp-like, wood-like)
    Buf pluck(double len, double f, double bright, double decay, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0);
        const int L = std::max(2, (int) std::lround(sr / f));
        std::vector<double> d((size_t) L); for (auto& v : d) v = g.bi();
        double prev = 0; int p = 0;
        const double fb = std::exp(-1.0 / (decay * f)); const double a = 0.5 + 0.45 * bright;
        for (int i = 0; i < n; ++i)
        {
            const double v = d[(size_t) p];
            const double y = a * v + (1.0 - a) * prev; prev = v;
            d[(size_t) p] = y * fb; p = (p + 1) % L;
            o[(size_t) i] = v;
        }
        return o;
    }

    // ---------------------------------------------------------------- disperse: impulse through a long allpass chain = the "pew" of ice / frozen lakes
    Buf disperse(double len, double a, int stages, double hp, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0);
        std::vector<Ap1> ap((size_t) stages); for (auto& s : ap) s.a = clampd(a + 0.02 * g.bi(), -0.95, 0.95);
        Svf f; f.init(sr, hp, 0.7);
        for (int i = 0; i < n; ++i)
        {
            double x = i < 2 ? (i == 0 ? 1.0 : -0.6) : 0.0;
            for (auto& s : ap) x = s.tick(x);
            o[(size_t) i] = f.hpf(x) * 4.0 * std::exp(-(double) i / sr / (len * 0.45));
        }
        return o;
    }

    // ---------------------------------------------------------------- creak: stick-slip pulses through wooden resonances
    Buf creak(double len, const std::function<double(double)>& rate, double jitter, const std::vector<double>& modes, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0);
        std::vector<Reso> rs(modes.size()); for (size_t k = 0; k < modes.size(); ++k) rs[k].set(modes[k], 0.012 + 0.01 * g.uni(), sr);
        double ph = 0; Svf hp; hp.init(sr, 150, 0.7);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / sr;
            ph += rate(t) / sr * (1.0 + jitter * g.bi());
            double x = 0; if (ph >= 1.0) { ph -= 1.0; x = g.range(0.5, 1.5); }
            x += g.bi() * 0.02;
            double y = 0; for (auto& r : rs) y += r.tick(x);
            o[(size_t) i] = hp.hpf(y) * 6.0;
        }
        return o;
    }

    // ---------------------------------------------------------------- swirl: noise through a moving comb (portal, vortex)
    Buf swirl(double len, double dMin, double dMax, double rate, double fb, double lp, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n);
        const int maxD = (int) (dMax * sr) + 4; std::vector<double> d((size_t) maxD, 0.0); int w = 0;
        Pink pk; Svf f; f.init(sr, lp, 0.7); double ph = g.uni();
        for (int i = 0; i < n; ++i)
        {
            ph += rate / sr;
            const double dl = (dMin + (dMax - dMin) * (0.5 + 0.5 * std::sin(kTwoPi * ph))) * sr;
            double rp = (double) w - dl; while (rp < 0) rp += maxD;
            const int i0 = (int) rp; const double fr = rp - i0;
            const double z = d[(size_t) (i0 % maxD)] * (1 - fr) + d[(size_t) ((i0 + 1) % maxD)] * fr;
            const double x = pk.tick(g.bi()) * 2.0 + z * fb;
            d[(size_t) w] = x; w = (w + 1) % maxD;
            o[(size_t) i] = f.lpf(x) * 0.5;
        }
        return o;
    }

    // ---------------------------------------------------------------- utilities on buffers
    static void reverse(Buf& b) { std::reverse(b.begin(), b.end()); }
    void fadeEdges(Buf& b, double inMs, double outMs) const
    {
        const int a = std::min((int) b.size() / 2, N(inMs / 1000.0)), c = std::min((int) b.size() / 2, N(outMs / 1000.0));
        for (int i = 0; i < a; ++i) b[(size_t) i] *= (double) i / a;
        for (int i = 0; i < c; ++i) b[b.size() - 1 - (size_t) i] *= (double) i / c;
    }
    void shape(Buf& b, const std::function<double(double)>& env) const
    {
        for (size_t i = 0; i < b.size(); ++i) b[i] *= env((double) i / sr);
    }
    void lowpass(Buf& b, double fc, double q = 0.707) const { Svf f; f.init(sr, fc, q); for (auto& v : b) v = f.lpf(v); }
    void highpass(Buf& b, double fc, double q = 0.707) const { Svf f; f.init(sr, fc, q); for (auto& v : b) v = f.hpf(v); }
    void bandpass(Buf& b, double fc, double q) const { Svf f; f.init(sr, fc, q); for (auto& v : b) v = f.bpf(v); }
    void drive(Buf& b, double amt) const { if (amt <= 0) return; const double k = 1.0 + amt * 6.0, nrm = 1.0 / std::tanh(k); for (auto& v : b) v = std::tanh(v * k) * nrm; }
    static double peak(const Buf& b) { double p = 0; for (double v : b) p = std::max(p, std::fabs(v)); return p; }
    static double rms(const Buf& b) { double s = 0; for (double v : b) s += v * v; return b.empty() ? 0.0 : std::sqrt(s / (double) b.size()); }
    static void normPeak(Buf& b, double target = 1.0) { const double p = peak(b); if (p > 1e-9) for (auto& v : b) v *= target / p; }
    // tremolo with smooth random rate wobble
    void tremolo(Buf& b, double hz, double depth, Rng& g) const
    {
        double ph = g.uni(); Wander w; w.init(g, sr, 1.5);
        for (auto& v : b) { ph += hz * (1.0 + 0.2 * w.tick()) / sr; v *= 1.0 - depth * (0.5 + 0.5 * std::sin(kTwoPi * ph)); }
    }
    // time-varying low-pass (cutoff function of time)
    void sweepLP(Buf& b, const std::function<double(double)>& fc, double q = 0.707) const
    {
        Svf f; f.init(sr, fc(0), q);
        for (size_t i = 0; i < b.size(); ++i) { if ((i & 15) == 0) f.set(fc((double) i / sr), q); b[i] = f.lpf(b[i]); }
    }
};
} // namespace sb
