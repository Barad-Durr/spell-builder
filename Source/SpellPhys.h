#pragma once
// Spell Builder: physical-style models for things a texture alone cannot do (pops, arcs, voices).
#include "SpellGen.h"
#include "SpellTex.h"

namespace sb
{
using Fn = std::function<double(double)>;

struct Phys
{
    double sr; Gen G; Rng T { 1 }; // T = timbre choices: the same for all close variations of one sound
    explicit Phys(double s) : sr(s), G(s) {}
    int N(double t) const { return std::max(1, (int) std::lround(t * sr)); }

    // burning wood: every pop is a tiny burst of noise in its own colour; big ones are rare, and they come in little families
    Buf pops(double len, const Fn& rate, double fLo, double fHi, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0); double t = 0; int guard = 0;
        auto one = [&](double at, double a, double f)
        {
            const int s0 = (int) (at * sr); if (s0 < 0 || s0 >= n) return;
            const double tau = 0.0006 + 0.0035 * g.uni() * std::sqrt(2500.0 / f); const int m = std::min(n - s0, N(tau * 9));
            Svf b; b.init(sr, f, g.range(0.5, 1.3)); Svf b2; b2.init(sr, f * g.range(0.25, 0.5), 0.7);
            for (int k = 0; k < m; ++k) { const double x = g.bi() * std::exp(-(double) k / sr / tau); o[(size_t) (s0 + k)] += (b.bpf(x) * 1.6 + b2.bpf(x)) * a; }
        };
        while (t < len && guard++ < 60000)
        {
            t += -std::log(std::max(1e-9, g.uni())) / std::max(0.05, rate(t)); if (t >= len) break;
            const double a = std::min(1.0, 0.05 * std::pow(std::max(1e-4, g.uni()), -0.62)), f = fLo * std::pow(fHi / fLo, g.uni());
            one(t, a, f);
            if (g.chance(0.25)) { const int c = g.irange(1, 6); double u = t; for (int k = 0; k < c; ++k) { u += g.range(0.004, 0.045); one(u, a * g.range(0.15, 0.8), f * g.range(0.7, 1.5)); } }
        }
        return o;
    }

    // flame: turbulent gas. A low flapping (the "lapping" of fire) breaks up a noise body; when it flaps harder it gets brighter
    Buf flame(double len, const Fn& force, double flapHz, double bright, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n); Pink pk; Brown br; Svf lp, hp, lap; lp.init(sr, 900, 0.7); hp.init(sr, 150, 0.7); lap.init(sr, 32, 1.4);
        Wander w1, w2, w3; w1.init(g, sr, flapHz); w2.init(g, sr, flapHz * 2.7); w3.init(g, sr, flapHz * 7.1);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr, F = clampd(force(t), 0.0, 1.5);
            const double fl = 0.55 * w1.tick() + 0.38 * w2.tick() + 0.3 * w3.tick(); const double e = std::exp(1.9 * fl - 0.6);
            if ((i & 7) == 0) lp.set(clampd((260 + 2600 * bright * F) * (0.4 + e), 120, 12000), 0.6);
            const double body = lp.lpf(pk.tick(g.bi()) * 2.4) * e;
            const double lapping = std::tanh(lap.bpf(br.tick(g.bi())) * 60.0 * (0.4 + F)) * 0.14;
            o[(size_t) i] = hp.hpf(body + lapping) * F;
        }
        return o;
    }

    // electricity: a chain of tiny discharges. f0 = how often the arc re-strikes (60..220 = angry buzz), chaos = how irregular, gaps = how often it dies
    Buf arc(double len, const Fn& f0, double chaos, double gaps, double bright, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0); double t = g.uni() * 0.004; double wander = 1.0; bool on = true; double sw = g.range(0.03, 0.2);
        Svf r1, r2, r3, hp; const double b0 = T.range(1500, 2600); r1.init(sr, b0, 2.2); r2.init(sr, b0 * T.range(1.9, 2.5), 2.6); r3.init(sr, b0 * T.range(3.6, 4.8), 2.0); hp.init(sr, 350, 0.7);
        Buf ex((size_t) n, 0.0); double pol = 1;
        while (t < len)
        {
            if (t > sw) { on = on ? !g.chance(gaps) : true; sw = t + (on ? g.range(0.03, 0.22) : g.range(0.008, 0.06)); wander = std::pow(2.0, chaos * g.bi() * 0.9); }
            const double per = 1.0 / std::max(20.0, f0(t) * wander) * (1.0 + chaos * 0.35 * g.gauss());
            if (on)
            {
                const double a = std::exp(chaos * 0.8 * g.gauss() - 0.3), tau = g.range(0.00012, 0.0009) * (g.chance(0.1) ? 3.0 : 1.0); const int s0 = (int) (t * sr), m = std::min(n - s0, N(tau * 8)); pol = -pol;
                for (int k = 0; k < m; ++k) { const double e = std::exp(-(double) k / sr / tau); ex[(size_t) (s0 + k)] += (g.bi() * 0.85 + (k < 3 ? pol * 1.2 : 0.0)) * e * a; }
                if (g.chance(0.22 * chaos)) // forked: a few extra strikes right behind
                    for (int q = g.irange(1, 4), k = 0; k < q; ++k) { const int s1 = s0 + N(g.range(0.0007, 0.004)); for (int j = 0; j < 24 && s1 + j < n; ++j) ex[(size_t) (s1 + j)] += g.bi() * a * 0.7 * std::exp(-j / 9.0); }
            }
            t += std::max(0.0004, per);
        }
        for (int i = 0; i < n; ++i)
        {
            const double x = hp.hpf(ex[(size_t) i]); const double y = x * (0.35 + 0.5 * bright) + r1.bpf(x) * 1.0 + r2.bpf(x) * (0.5 + 0.7 * bright) + r3.bpf(x) * 0.9 * bright;
            o[(size_t) i] = std::tanh(y * 2.2) * 0.6;
        }
        return o;
    }
    // one discharge "KRZZT": dense branching strikes that thin out
    Buf snap(double len, double bright, Rng& g)
    {
        const double f = T.range(500, 1400), e = T.range(45, 110), dec = len * T.range(0.18, 0.35);
        Buf a = arc(len, [=](double t) { return e + f * std::exp(-t / dec); }, 0.75, 0.25, bright, g);
        Svf ls; ls.init(sr, 420, 0.8);
        for (size_t i = 0; i < a.size(); ++i) { const double t = (double) i / sr; a[i] = (a[i] + 0.5 * ls.lpf(a[i])) * (std::exp(-t / (len * 0.28)) + 0.18 * std::exp(-t / (len * 0.6))); }
        G.fadeEdges(a, 0.3, 15); return a;
    }
    // mains-like hum with rasp under an arc
    Buf hum(double len, double f, double rasp, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n); Osc a, b; a.sr = b.sr = sr; b.ph = 0.31; Wander w; w.init(g, sr, 11); Svf lp; lp.init(sr, 1400, 0.7);
        for (int i = 0; i < n; ++i) { const double m = w.tick(); const double x = a.saw(f) + 0.8 * b.pulse(f * 2.0, 0.22 + 0.1 * m); o[(size_t) i] = lp.lpf(std::tanh(x * (1.0 + 3.0 * rasp)) * (0.75 + 0.25 * m)); }
        return o;
    }

    // a throat: air torn by loose folds. Mostly turbulent breath, chopped by an unsteady flutter, through a moving mouth.
    // f0 25..60 = growl / roar, 80..160 = groan. rough 1 = beast, 0 = human; breath = how much air
    Buf throat(double len, const Fn& f0, int v0, int v1, double size, double rough, double breath, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n); Svf fm[4]; for (auto& s : fm) s.init(sr, 500, 6); double ph = 0, amp = 1, per = 1;
        const Gen::Vowel A = Gen::vowel(v0), B = Gen::vowel(v1); Wander w, wf, wa, wz; w.init(g, sr, 3.5); wf.init(g, sr, 1.7); wa.init(g, sr, 2.4); wz.init(g, sr, 28); Pink pk; Svf hb; hb.init(sr, 3200 / size, 0.6); OnePole gl; gl.setLP(2200, sr);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr, u0 = (double) i / n, u = clampd(u0 + 0.35 * wf.tick(), 0.0, 1.0);
            ph += f0(t) * per * std::pow(2.0, (0.35 + 0.25 * rough) * w.tick()) / sr;
            if (ph >= 1.0) { ph -= 1.0; per = std::exp(0.28 * rough * g.gauss()); amp = std::exp(0.75 * rough * g.gauss() - 0.2); }
            const double chop = std::exp(-ph * (3.5 + 3.0 * rough)) * amp; const double z = wz.tick();
            const double air = pk.tick(g.bi()) * 3.2; const double tone = gl.lp((ph < 0.12 ? 1.0 : -0.136) * amp);
            const double x = air * (breath + (1.6 - breath) * chop) * (1.0 + 0.45 * z) + tone * (1.15 - 0.75 * rough);
            double y = 0; for (int k = 0; k < 4; ++k) { if ((i & 15) == 0) fm[k].set(lerp(A.f[k], B.f[k], u) / size * (1.0 + 0.10 * z), 3.2 + 1.6 * k); y += fm[k].bpf(x) * std::pow(lerp(A.a[k], B.a[k], u), 0.42); }
            o[(size_t) i] = std::tanh((y + 0.22 * hb.bpf(air) * breath) * (1.0 + 1.6 * rough)) * (0.72 + 0.28 * wa.tick());
        }
        return o;
    }
    // whispering: words made of breath. s / sh / t / k sounds between moving vowels, with word pauses
    Buf whisper(double len, double rate, double size, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0); double t = g.range(0, 0.08); int left = g.irange(2, 5); Gen::Vowel cur = Gen::vowel(g.irange(0, 4));
        while (t < len)
        {
            const double cl = g.range(0.03, 0.11) * 6.0 / rate; const int kind = g.irange(0, 3); // consonant
            { const int s = (int) (t * sr), m = std::min(n - s, N(cl)); Svf a, b; const double f = (kind == 0 ? g.range(5200, 7500) : kind == 1 ? g.range(2300, 3400) : g.range(1500, 4500)) / std::sqrt(size); a.init(sr, f, 1.6); b.init(sr, f * 1.5, 1.4);
              for (int k = 0; k < m; ++k) { const double u = (double) k / std::max(1, m); const double e = kind >= 2 ? (u < 0.45 ? 0.0 : std::exp(-(u - 0.45) * 9)) : std::sin(kPi * u); const double x = g.bi(); o[(size_t) (s + k)] += (a.bpf(x) + 0.6 * b.bpf(x)) * e * (kind == 0 ? 0.55 : 0.8); } }
            t += cl * 0.85; const double vl = g.range(0.06, 0.17) * 6.0 / rate; const Gen::Vowel nx = Gen::vowel(g.irange(0, 4));
            if (t < len) { const int s = (int) (t * sr), m = std::min(n - s, N(vl)); Svf f[4]; for (auto& q : f) q.init(sr, 800, 6); const double acc = g.range(0.5, 1.0);
              for (int k = 0; k < m; ++k) { const double u = (double) k / std::max(1, m); const double e = std::pow(std::sin(kPi * std::pow(u, 0.7)), 0.8) * acc; const double x = g.bi(); double y = 0; for (int j = 0; j < 4; ++j) { if ((k & 15) == 0) f[j].set(lerp(cur.f[j], nx.f[j], smooth01(u)) / size, 7.0); y += f[j].bpf(x) * std::pow(cur.a[j], 0.35); } o[(size_t) (s + k)] += y * e; } }
            cur = nx; t += vl * 0.9; if (--left <= 0) { t += g.range(0.05, 0.28); left = g.irange(2, 6); }
        }
        return o;
    }
    // something unseen: a pale voice-like tone that slides, trembles and splits (ghost)
    Buf ghost(double len, double f, double fall, double size, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0); Wander w, wa; w.init(g, sr, 1.3); wa.init(g, sr, 7); double p1 = 0, p2 = 0.3, p3 = 0.6; Svf a, b, c; a.init(sr, 700, 5); b.init(sr, 1150, 6); c.init(sr, 2600, 4); const double sp = std::pow(2.0, T.range(0.35, 1.2) / 12.0);
        for (int i = 0; i < n; ++i)
        {
            const double u = (double) i / n; const double fr = f * std::pow(2.0, (fall * smooth01(u) + 3.2 * w.tick() + 0.5 * wa.tick()) / 12.0);
            p1 += fr / sr; p2 += fr * sp / sr; p3 += fr * 0.5 / sr; const double x = std::sin(kTwoPi * p1 + 1.4 * std::sin(kTwoPi * p1)) + 0.7 * std::sin(kTwoPi * p2 + 1.2 * std::sin(kTwoPi * p3)) + g.bi() * 2.6;
            if ((i & 31) == 0) { a.set((500 + 420 * std::sin(kPi * u)) / size, 5); b.set((950 + 500 * std::sin(kPi * u)) / size, 6); c.set(2600 / size, 4); }
            o[(size_t) i] = (a.bpf(x) + 0.7 * b.bpf(x) + 0.25 * c.bpf(x)) * (0.7 + 0.3 * wa.tick());
        }
        return o;
    }
    // ice under stress: short dry cracks with a dull solid body, in branching runs (never a long glassy ring)
    Buf iceRun(double len, const Fn& rate, double size, Rng& g)
    {
        const int n = N(len); Buf o((size_t) n, 0.0); double t = 0; int guard = 0;
        auto crack = [&](double at, double a)
        {
            const int s0 = (int) (at * sr); if (s0 < 0 || s0 >= n) return; const double body = g.range(700, 2600) / size, tau = g.range(0.0012, 0.005) * std::sqrt(size); const int m = std::min(n - s0, N(0.05));
            Svf hp; hp.init(sr, 1700, 0.6); Reso r1, r2, r3; r1.set(body, tau, sr); r2.set(body * g.range(1.45, 1.8), tau * 0.7, sr); r3.set(body * g.range(2.4, 3.3), tau * 0.45, sr); const double nt = g.range(0.0004, 0.0022);
            for (int k = 0; k < m; ++k) { const double tt = k / sr, x = g.bi() * std::exp(-tt / nt); o[(size_t) (s0 + k)] += (hp.hpf(x) * 0.55 + (r1.tick(x) + 0.7 * r2.tick(x) + 0.5 * r3.tick(x)) * 0.7) * a; }
        };
        while (t < len && guard++ < 20000)
        {
            t += -std::log(std::max(1e-9, g.uni())) / std::max(0.05, rate(t)); if (t >= len) break;
            const double a = std::min(1.0, 0.09 * std::pow(std::max(1e-4, g.uni()), -0.5)); crack(t, a);
            if (g.chance(0.45)) { double u = t, d = g.range(0.002, 0.012); const double q = g.range(0.85, 1.3); for (int k = g.irange(3, 14); k > 0; --k) { u += d; d *= q; crack(u, a * g.range(0.1, 0.7)); } }
        }
        return o;
    }
};
} // namespace sb
