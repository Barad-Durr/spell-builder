#pragma once
// Spell Builder: matter. Real materials built out of separate physical events (a splinter, a spark channel, a breaking plate,
// a rolling stone, a throat), each with its own place in the stereo picture. No sliced noise, no fixed resonances, no combs.
#include "SpellGen.h"
#include <functional>

namespace sb
{
struct St { Buf L, R; explicit St(size_t n = 0) : L(n, 0.0), R(n, 0.0) {} size_t size() const { return L.size(); } };

struct Matter
{
    using Fn = std::function<double(double)>;
    double sr; explicit Matter(double s) : sr(s) {}
    int N(double t) const { return std::max(1, (int) std::lround(t * sr)); }
    static void pan(double p, double& l, double& r) { const double th = (clampd(p, -1, 1) + 1) * 0.25 * kPi; l = std::cos(th) * 1.41421356; r = std::sin(th) * 1.41421356; }

    // several random curves of different speeds added up: how turbulent things breathe
    struct Turb
    {
        Wander w[5]; double a[5]; int n = 0;
        void init(Rng& g, double sr, std::initializer_list<std::pair<double, double>> v) { n = 0; for (auto& p : v) { w[n].init(g, sr, p.first); a[n++] = p.second; } }
        double tick() { double x = 0; for (int k = 0; k < n; ++k) x += a[k] * w[k].tick(); return x; }
    };

    // sparse random echoes: diffuses a sound without any repeating delay (so nothing rings like metal)
    St scatter(const Buf& x, double len, int taps, double lp, Rng& g) const
    {
        const size_t n = x.size(); St o(n); Buf y(n); OnePole f, f2; f.setLP(lp, sr); f2.setLP(lp * 1.6, sr); for (size_t i = 0; i < n; ++i) y[i] = f2.lp(f.lp(x[i]));
        for (int c = 0; c < 2; ++c) { Buf& q = c ? o.R : o.L;
            for (int k = 0; k < taps; ++k)
            {
                const double u = (k + g.uni()) / taps; const size_t d = (size_t) N(0.0015 + u * len); const double a = (g.chance(0.5) ? 1 : -1) * std::exp(-3.2 * u) * 1.9 / std::sqrt((double) taps);
                for (size_t i = d; i < n; ++i) q[i] += y[i - d] * a;
            } }
        return o;
    }

    // ------------------------------------------------------------------ FIRE
    // burning gas: one noise, one breath. Every gust is louder, wider and brighter at the same moment; fast flutter makes it tear
    St flame(double len, const Fn& force, double size, double bright, double tear, Rng& g) const
    {
        const int n = N(len); St o((size_t) n); Turb sh, tl, tr; sh.init(g, sr, { { 2.6 / size, 0.55 }, { 7.0 / size, 0.5 }, { 17.0 / size, 0.35 * tear }, { 38.0 / size, 0.30 * tear } });
        tl.init(g, sr, { { 5, 0.25 }, { 24, 0.22 * tear } }); tr.init(g, sr, { { 5, 0.25 }, { 24, 0.22 * tear } });
        Pink pa, pb; Brown ba, bb; Svf la, lb, l2a, l2b, ha, hb, ma, mb; for (auto* s : { &la, &lb, &l2a, &l2b }) s->init(sr, 500, 0.55); ha.init(sr, 55 / size, 0.7); hb.init(sr, 55 / size, 0.7); ma.init(sr, 210 / size, 0.8); mb.init(sr, 210 / size, 0.8);
        double el = 1, er = 1;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr, F = std::max(0.0, force(t)); const double s = sh.tick(), a = tl.tick(), b = tr.tick();
            el = std::exp(1.55 * (s + a) - 0.25); er = std::exp(1.55 * (s + b) - 0.25);
            if ((i & 7) == 0)
            {
                const double c0 = 210 / size + 90 * F, cl = c0 + 1900 * bright * F * std::pow(el, 1.25), cr = c0 + 1900 * bright * F * std::pow(er, 1.25);
                la.set(std::min(cl, 9000.0), 0.55); lb.set(std::min(cr, 9000.0), 0.55); l2a.set(std::min(cl * 2.4, 14000.0), 0.6); l2b.set(std::min(cr * 2.4, 14000.0), 0.6);
            }
            const double na = pa.tick(g.bi()), nb = pb.tick(g.bi());
            const double xa = l2a.lpf(la.lpf(na)) * 2.6 + ma.bpf(ba.tick(g.bi())) * 1.3, xb = l2b.lpf(lb.lpf(nb)) * 2.6 + mb.bpf(bb.tick(g.bi())) * 1.3;
            const double ga = el / (1 + 0.22 * el), gb = er / (1 + 0.22 * er);
            o.L[(size_t) i] = ha.hpf(std::tanh((0.86 * xa + 0.14 * xb) * ga * 1.4)) * F; o.R[(size_t) i] = hb.hpf(std::tanh((0.86 * xb + 0.14 * xa) * gb * 1.4)) * F;
        }
        return o;
    }
    // wood splitting in the heat: a click of torn fibre and the small hollow knock of the log behind it. Quiet ones many, big ones rare, in families
    St splinters(double len, const Fn& rate, double size, double big, Rng& g) const
    {
        const int n = N(len); St o((size_t) n); double t = 0; int guard = 0;
        auto one = [&](double at, double a, double p)
        {
            const int s0 = (int) (at * sr); if (s0 < 0 || s0 >= n) return; const double loud = std::sqrt(a);
            const double tau = g.range(0.00012, 0.0007) * (0.7 + 1.6 * loud) * size, f = g.range(420, 1700) / size, q = g.range(3.5, 8.0), tw = q / (kPi * f); const int m = std::min(n - s0, N(0.045));
            Reso w1, w2; w1.set(f, tw, sr); w2.set(f * g.range(1.7, 2.9), tw * 0.5, sr); OnePole lp; lp.setLP(lerp(8000, 19000, loud) * g.range(0.7, 1.2), sr); double l, r; pan(p, l, r); const double kn = g.range(0.5, 1.8), pol = g.chance(0.5) ? 1 : -1;
            const int e1 = N(g.range(0.004, 0.011)), e2 = N(g.range(0.012, 0.024)); // the ground and the logs around it
            for (int k = 0; k < m; ++k)
            {
                const double tt = k / sr, x = (g.bi() * 0.9 + pol * (k < 2 ? 1.5 : 0)) * std::exp(-tt / tau), y = (lp.lp(x) * 1.5 + (w1.tick(x) + 0.6 * w2.tick(x)) * 3.0 * kn * std::exp(-tt / 0.012)) * a;
                const size_t i = (size_t) (s0 + k); o.L[i] += y * l; o.R[i] += y * r;
                if (i + (size_t) e2 < (size_t) n) { o.R[i + (size_t) e1] += y * l * 0.16; o.L[i + (size_t) e2] += y * r * 0.12; }
            }
        };
        while (t < len && guard++ < 40000)
        {
            t += -std::log(std::max(1e-9, g.uni())) / std::max(0.05, rate(t)); if (t >= len) break;
            const double a = std::min(1.0, 0.035 * std::pow(std::max(1e-4, g.uni()), -0.75 * big)), p = g.bi() * 0.85; one(t, a, p);
            if (g.chance(0.22 + 0.4 * a)) { double u = t, d = g.range(0.003, 0.02); for (int k = g.irange(1, 7); k > 0; --k) { u += d * g.range(0.4, 1.8); d *= 1.25; one(u, a * g.range(0.1, 0.6), p + 0.15 * g.bi()); } }
        }
        return o;
    }

    // ------------------------------------------------------------------ LIGHTNING
    // a crooked channel of hot air: every piece of it sends a tiny shock wave, and they arrive one after another (Ribner & Roy).
    // reach = metres of channel, dist = how far you stand, T0 = length of one shock wave: 0.0001 spark .. 0.004 thunder
    void channel(St& o, double at, double reach, double dist, double T0, int segs, double amp, double p, Rng& g, double dir = 0, double away = 0) const
    {
        const size_t n = o.size(); double x = dist, y = 0, z = 0; const double ls = reach / segs; double hx = 0.25 * g.bi() + away, hy = dir != 0 ? dir : (g.chance(0.5) ? 1.0 : -1.0), hz = 0.4 * g.bi(); double px = p; const double r0 = dist;
        for (int s = 0; s < segs; ++s)
        {
            const double ux = hx + 0.75 * g.gauss(), uy = hy + 0.55 * g.gauss(), uz = hz + 0.75 * g.gauss(), un = std::sqrt(ux * ux + uy * uy + uz * uz) + 1e-9;
            const double nx = x + ls * ux / un, ny = y + ls * uy / un, nz = z + ls * uz / un, mx = 0.5 * (x + nx), my = 0.5 * (y + ny), mz = 0.5 * (z + nz); x = nx; y = ny; z = nz;
            const double r = std::sqrt(mx * mx + my * my + mz * mz) + 0.02, cs = std::fabs((ux * mx + uy * my + uz * mz) / (un * r)), T = T0 * std::exp(0.35 * g.gauss()) + ls * cs / 343.0 * 0.6;
            const double a = amp * std::exp(0.55 * g.gauss()) * (r0 / r) * std::sqrt(T0 / T); px = clampd(px + 0.10 * g.gauss(), -1, 1); double l, rr; pan(px, l, rr);
            const double st = (at + std::fabs(r - r0) / 343.0) * sr, w = std::max(2.0, T * sr); const long i0 = (long) std::ceil(st), i1 = (long) std::floor(st + w);
            for (long i = std::max(0L, i0); i <= i1 && (size_t) i < n; ++i) { const double u = (i - st) / w, e = std::min(1.0, std::min(u, 1 - u) * 5.0); const double v = (1.0 - 2.0 * u) * e * a; o.L[(size_t) i] += v * l; o.R[(size_t) i] += v * rr; }
        }
    }
    // living arc: it grabs, crackles, dies and grabs again. Each strike of it is a new crooked channel, so no two ticks are alike
    St arc(double len, const Fn& rate, double thick, double wild, Rng& g) const
    {
        const int n = N(len); St o((size_t) n), low((size_t) n); double t = g.uni() * 0.02; Wander wp, wa, wr; wp.init(g, 1000, 1.6); wa.init(g, 1000, 9); wr.init(g, 1000, 5); double clock = 0, vp = 0, va = 0, vr = 0;
        while (t < len)
        {
            const double run = g.range(0.03, 0.10) + g.uni() * g.uni() * 0.5 * (1.25 - wild), t1 = std::min(len, t + run), acc = std::exp(0.45 * g.gauss()), tone = std::pow(2.0, 0.55 * g.bi()); const double t0 = t; const double sp = g.bi() * 0.5;
            while (t < t1)
            {
                while (clock < t) { vp = wp.tick(); va = wa.tick(); vr = wr.tick(); clock += 0.001; }
                const double r = std::max(12.0, rate(t) * std::pow(2.0, 0.9 * wild * vr) * (1.0 + 1.2 * std::exp(-(t - t0) / 0.02)));
                const double a = acc * std::exp(0.5 * va + (0.35 + 0.35 * wild) * g.gauss()) * (1.0 + 1.1 * std::exp(-(t - t0) / 0.012)), T0 = (0.00009 + 0.00022 * thick * g.uni()) * tone, p = clampd(0.7 * vp + sp, -0.95, 0.95);
                channel(o, t, g.range(0.25, 1.9) * (0.6 + thick), g.range(0.7, 1.6), T0, g.irange(8, 26), 0.32 * a, p, g);
                if (g.chance(0.45)) channel(low, t, g.range(0.8, 2.6), 1.5, g.range(0.0007, 0.0019) * (0.6 + 0.7 * thick), g.irange(3, 7), 0.30 * a * thick, p * 0.5, g);
                t += (1.0 / r) * std::exp((0.10 + 0.5 * wild) * g.gauss());
            }
            t += g.chance(0.35 + 0.5 * wild) ? g.range(0.008, 0.05) + g.uni() * g.uni() * 0.25 * wild : 0.0;
        }
        OnePole a, b; a.setLP(1500, sr); b.setLP(1500, sr);
        for (int i = 0; i < n; ++i) { const size_t k = (size_t) i; o.L[k] = std::tanh((o.L[k] + a.lp(low.L[k])) * 1.3); o.R[k] = std::tanh((o.R[k] + b.lp(low.R[k])) * 1.3); }
        return o;
    }
    // one bolt: leaders feel their way, the main channel tears open, then the same path flickers two to five more times
    St bolt(double len, double power, double p, Rng& g) const
    {
        const int n = N(len); St o((size_t) n); const double lead = std::min(len * 0.3, g.range(0.05, 0.16)); double t = 0;
        while (t < lead) { const double u = t / lead; channel(o, t, g.range(0.4, 2.0), 1.0, 0.00012, g.irange(6, 16), 0.05 + 0.25 * u * u, p + 0.4 * g.bi(), g); t += lerp(0.016, 0.0022, u) * std::exp(0.5 * g.gauss()); }
        const int strokes = g.irange(3, 6); const uint64_t path = g.fork(); double at = lead, a = 1.0;
        for (int s = 0; s < strokes && at < len; ++s)
        {
            Rng h(path); const double T0 = (0.00022 + 0.0005 * power) * (s ? 0.8 : 1.0); // the same crooked path every time
            channel(o, at, lerp(14, 60, power), g.range(3, 6), T0, (int) lerp(130, 420, power), 0.85 * a, p, h);
            channel(o, at + 0.002, lerp(8, 30, power), 4, T0 * 0.4, (int) lerp(90, 220, power), 0.55 * a, p + 0.3, h, 1);
            channel(o, at, lerp(10, 34, power), 6, T0 * 4.5, 40, 0.26 * a * (0.5 + power), p * 0.4, h, -1);
            for (int k = g.irange(3, 10); k > 0; --k) channel(o, at + g.uni() * g.uni() * 0.14, g.range(0.5, 2.5), 1.2, 0.00011, g.irange(6, 18), 0.28 * a * g.uni(), p + 0.7 * g.bi(), g); // side branches
            at += 0.022 + 0.11 * g.uni() * g.uni(); a *= g.range(0.45, 0.95);
        }
        for (int i = 0; i < n; ++i) { const double e = smooth01((len - i / sr) / (0.35 * len)); o.L[(size_t) i] = std::tanh(o.L[(size_t) i] * 1.2) * e; o.R[(size_t) i] = std::tanh(o.R[(size_t) i] * 1.2) * e; }
        return o;
    }
    // the same thing far away: kilometres of channel, the claps roll in for seconds
    St thunder(double len, double dist, Rng& g) const
    {
        St o((size_t) N(len)); const double reach = std::max(300.0, (len * 0.75) * 343.0 * 1.3);
        for (int k = 0; k < 4; ++k) channel(o, g.uni() * 0.05 * k, reach * g.range(0.4, 1.0), dist * g.range(0.8, 1.3), g.range(0.003, 0.008), g.irange(220, 420), 0.25, 0.5 * g.bi(), g, k & 1 ? 1 : -1, 1.1);
        for (Buf* b : { &o.L, &o.R }) { OnePole f1, f2; const double dt = 1.0 / sr; for (size_t i = 0; i < b->size(); ++i) { if ((i & 63) == 0) { const double fc = 260 + 1500 * std::exp(-(double) i * dt / 0.35); f1.setLP(fc, sr); f2.setLP(fc * 1.5, sr); } (*b)[i] = f2.lp(f1.lp((*b)[i])); } }
        return o;
    }

    // ------------------------------------------------------------------ SOLID THINGS: ice, stone, bone
    struct Solid
    {
        double fLo = 300, fHi = 3000, sizeBias = 1.0;    // small pieces are more common when > 1
        double qLo = 10, qHi = 25; int modes = 7;        // how long it rings (Q) and how rich it is
        double contact = 0.0006;                         // softness of the touch in seconds: long = dull
        double split = 0.4; int splitMax = 10; double splitGap = 0.004; // a break is a run of small breaks
        double tail = 0.6;                               // loudness spread: more = rarer, bigger events
        double lean = 0.18;                              // how bright the ring is: lower f modes fall behind when it is negative
        double tick = 0.5;                               // the bright edge of the touch
        double width = 0.8;
    };
    void piece(St& o, double at, const Solid& s, double f0, double a, double p, Rng& g) const
    {
        const long n = (long) o.size(), s0 = std::lround(at * sr); if (s0 < 0 || s0 >= n || a < 0.004) return; const double q = g.range(s.qLo, s.qHi), ct = s.contact * std::pow(900.0 / f0, 0.55) * g.range(0.7, 1.4);
        double l, r; pan(p, l, r); const double f1 = std::max(f0, 60.0), tmax = std::min(0.35, 7.0 * q / (kPi * f1) + 3 * ct); const int m = (int) std::min((long) N(tmax), n - s0), ex = std::min(m, N(ct * 5));
        Buf y((size_t) m, 0.0), x((size_t) ex); OnePole lp, dc; lp.setLP(1.7 / ct, sr); dc.setLP(std::min(1400.0, 0.7 * f0), sr); const double pol = g.chance(0.5) ? 1 : -1;
        for (int k = 0; k < ex; ++k) { const double u = k / sr / ct; x[(size_t) k] = dc.hp(lp.lp((pol * 0.8 + 0.9 * g.bi()) * std::exp(-u))); } // no thud under every little break
        double fr = f0; for (int j = 0; j < s.modes; ++j)
        {
            if (fr > 13000) break;
            const double qj = q * g.range(0.55, 1.15), aj = std::pow(f0 / fr, 0.25 - s.lean) * g.range(0.35, 1.0); Reso z; z.set(fr, qj / (kPi * fr), sr); const double k0 = 4.5 * aj * std::pow(700.0 / fr, 0.12);
            for (int k = 0; k < m; ++k) y[(size_t) k] += z.tick(k < ex ? x[(size_t) k] : 0.0) * k0;
            fr *= g.range(1.18, 1.75);
        }
        const size_t dl = (size_t) (p > 0 ? p * 0.00035 * sr : 0), dr = (size_t) (p < 0 ? -p * 0.00035 * sr : 0);
        for (int k = 0; k < m; ++k) { const double v = (y[(size_t) k] + (k < ex ? x[(size_t) k] * s.tick : 0.0)) * a * std::min(1.0, (m - k) / 60.0); const size_t i = (size_t) (s0 + k); if (i + dl < (size_t) n) o.L[i + dl] += v * l;
            if (i + dr < (size_t) n) o.R[i + dr] += v * r; }
    }
    St solids(double len, const Fn& rate, const Solid& s, Rng& g) const
    {
        St o((size_t) N(len)); double t = 0; int guard = 0;
        while (t < len && guard++ < 9000)
        {
            t += -std::log(std::max(1e-9, g.uni())) / std::max(0.05, rate(t)); if (t >= len) break;
            const double u = std::pow(g.uni(), 1.0 / s.sizeBias), f = s.fLo * std::pow(s.fHi / s.fLo, u), a = std::min(1.0, 0.10 * std::pow(std::max(1e-4, g.uni()), -s.tail) * std::pow(s.fLo / f, 0.25)), p = g.bi() * s.width; piece(o, t, s, f, a, p, g);
            if (g.chance(s.split)) { double v = t, d = s.splitGap * g.range(0.4, 1.8); const double gr = g.range(0.92, 1.25); for (int k = g.irange(2, s.splitMax); k > 0; --k) { v += d * g.range(0.5, 1.5); d *= gr; piece(o, v, s, f * g.range(0.75, 1.7), a * g.range(0.12, 0.7), p + 0.2 * g.bi(), g); } }
        }
        return o;
    }
    // a big mass dragging: it sticks and slips unevenly, and the whole body answers
    St grind(double len, const Fn& rate, double f0, double q, double rough, Rng& g) const
    {
        const int n = N(len); St o((size_t) n); Buf x((size_t) n, 0.0); double ph = 0, jit = 1; Wander wr, wa; wr.init(g, sr, 2.2); wa.init(g, sr, 6); Brown br; OnePole lx; lx.setLP(2600, sr); double k = 0, amp = 1;
        for (int i = 0; i < n; ++i) { const double t = i / sr; ph += std::max(1.0, rate(t)) * std::pow(2.0, 0.8 * wr.tick()) * jit / sr; if (ph >= 1) { ph -= 1; jit = std::exp(0.55 * rough * g.gauss()); amp = std::exp(0.6 * g.gauss()); k = 1; } const double wv = 0.6 + 0.5 * wa.tick(); x[(size_t) i] = lx.lp(g.bi() * k * amp * 2.2 + br.tick(g.bi()) * 0.10) * wv; k *= std::exp(-1.0 / (0.0022 * sr)); }
        for (int c = 0; c < 2; ++c) { Buf& y = c ? o.R : o.L; Rng h(g.fork()); double fr = f0; for (int j = 0; j < 9; ++j) { Reso z; const double f = fr * h.range(0.97, 1.03); z.set(f, q * h.range(0.6, 1.2) / (kPi * f), sr); const double a = std::pow(f0 / fr, 0.45) * h.range(0.4, 1.0) * 5; for (int i = 0; i < n; ++i) y[(size_t) i] += z.tick(x[(size_t) i]) * a; fr *= h.range(1.22, 1.6); } for (int i = 0; i < n; ++i) y[(size_t) i] = std::tanh(y[(size_t) i] + 0.25 * x[(size_t) i]); }
        return o;
    }
    // ground moving under you: lumps of low noise, no hiss
    St tremor(double len, double lp, double lumpHz, Rng& g) const
    {
        const int n = N(len); St o((size_t) n); Turb tb; tb.init(g, sr, { { lumpHz * 0.3, 0.6 }, { lumpHz, 0.7 }, { lumpHz * 2.7, 0.5 } }); Brown a, b; Svf f1, f2, f3, f4; f1.init(sr, lp, 0.6); f2.init(sr, lp, 0.6); f3.init(sr, lp * 1.8, 0.6); f4.init(sr, lp * 1.8, 0.6);
        for (int i = 0; i < n; ++i) { const double e = std::exp(1.3 * tb.tick() - 0.2), x = a.tick(g.bi()), y = b.tick(g.bi()); if ((i & 15) == 0) { const double fc = lp * (0.6 + 0.6 * std::min(2.5, e)); f1.set(fc, 0.6); f2.set(fc, 0.6); } o.L[(size_t) i] = std::tanh(f3.lpf(f1.lpf(x * 0.8 + y * 0.2)) * e * 1.5); o.R[(size_t) i] = std::tanh(f4.lpf(f2.lpf(y * 0.8 + x * 0.2)) * e * 1.5); }
        return o;
    }
    // moving air: smooth and deep; with `whistle` it finds edges to sing on (cold wind)
    St wind(double len, const Fn& force, double fc, double whistle, double top, Rng& g) const
    {
        const int n = N(len); St o((size_t) n); Turb tb; tb.init(g, sr, { { 0.8, 0.6 }, { 2.3, 0.5 }, { 6, 0.18 } }); Pink pa, pb; Svf a, b, ta, tb2, w[3], v[3]; Wander wf[3]; const double wr[3] = { 1.0, 1.52, 2.35 }; for (auto* s : { &a, &b }) s->init(sr, fc, 0.6); ta.init(sr, top, 0.6); tb2.init(sr, top, 0.6); for (int k = 0; k < 3; ++k) { w[k].init(sr, fc, 9); v[k].init(sr, fc, 9); wf[k].init(g, sr, 1.1 + 0.6 * k); }
        double fw[3] = { fc, fc, fc }; Svf h1, h2; h1.init(sr, 0.42 * fc, 0.6); h2.init(sr, 0.42 * fc, 0.6);
        for (int i = 0; i < n; ++i)
        {
            const double F = std::max(0.0, force(i / sr)), e = std::exp(0.9 * tb.tick()) * F; const double x = pa.tick(g.bi()), y = pb.tick(g.bi()); for (int k = 0; k < 3; ++k) { const double q = wf[k].tick(); if ((i & 15) == 0) { fw[k] = fc * 1.5 * wr[k] * std::pow(2.0, 0.42 * q + 0.35 * (e - 0.7)); w[k].set(fw[k], 5.5); v[k].set(fw[k] * 1.03, 5.5); } }
            if ((i & 15) == 0) { a.set(fc * (0.5 + 0.8 * e), 0.6); b.set(fc * (0.5 + 0.8 * e), 0.6); }
            double l = a.lpf(x) * 1.6, r = b.lpf(y) * 1.6; for (int k = 0; k < 3; ++k) { l += w[k].bpf(0.7 * x + 0.3 * y) * whistle * (0.30 - 0.07 * k); r += v[k].bpf(0.7 * y + 0.3 * x) * whistle * (0.30 - 0.07 * k); } o.L[(size_t) i] = h1.hpf(ta.lpf(l)) * e; o.R[(size_t) i] = h2.hpf(tb2.lpf(r)) * e;
        }
        return o;
    }

    // ------------------------------------------------------------------ VOICES of the dead: real vocal folds and a moving mouth, very little air
    struct Throat { double size = 1.1, jitter = 0.02, sub = 0.0, scream = 0.0, air = 0.05, vib = 0.2, open = 0.6; int v0 = 1, v1 = 0, v2 = 2; };
    Buf throat(double len, const Fn& f0, const Throat& h, Rng& g) const
    {
        const int n = N(len); Buf o((size_t) n); Svf fm[5]; for (auto& s : fm) s.init(sr, 500, 8); Wander wj, wm, wa, ws; wj.init(g, sr, 9); wm.init(g, sr, 1.1); wa.init(g, sr, 3); ws.init(g, sr, 55); double ph = g.uni(), per = 1, amp = 1, last = 0; int cyc = 0; const Gen::Vowel V[3] = { Gen::vowel(h.v0), Gen::vowel(h.v1), Gen::vowel(h.v2) }; OnePole tilt, al; al.setLP(4500, sr); const double vh = g.range(3.6, 5.2), vp = g.uni();
        static const double lev[5] = { 1.0, 0.62, 0.30, 0.20, 0.10 };
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr, u = clampd((double) i / n + 0.12 * wm.tick(), 0, 1); const double f = f0(t) * std::pow(2.0, (h.vib * std::sin(kTwoPi * (vh * t + vp)) + 0.35 * wj.tick()) / 12.0); if ((i & 63) == 0) tilt.setLP(700 + 5.0 * f + 2600 * h.scream, sr);
            ph += f * per / sr; if (ph >= 1) { ph -= 1; ++cyc; per = std::exp(h.jitter * g.gauss()); amp = (1.0 - h.sub * ((cyc & 1) ? 0.85 : 0.0) - 0.3 * h.sub * ((cyc & 2) ? 0.5 : 0.0)) * std::exp(2.2 * h.jitter * g.gauss()); }
            const double op = h.open, fl = (ph < op * 0.65 ? 0.5 - 0.5 * std::cos(kPi * ph / (op * 0.65)) : ph < op ? std::cos(0.5 * kPi * (ph - op * 0.65) / (op * 0.35)) : 0.0) * amp; double d = (fl - last) * sr / std::max(60.0, f) * 0.16; last = fl; // the fold opens slowly and shuts fast
            if (h.scream > 0) d = lerp(d, std::tanh(d * 3.5) * (1.0 + 0.8 * ws.tick()), h.scream);
            const double x = tilt.lp(d) + al.lp(g.bi()) * h.air * (0.35 + fl); double y = 0; const Gen::Vowel& A = u < 0.5 ? V[0] : V[1]; const Gen::Vowel& B = u < 0.5 ? V[1] : V[2]; const double q = smooth01(u < 0.5 ? 2 * u : 2 * u - 1);
            for (int k = 0; k < 5; ++k) { if ((i & 15) == 0) fm[k].set((k < 4 ? lerp(A.f[k], B.f[k], q) : 4600.0) / h.size, 5.0 + 1.6 * k); y += fm[k].bpf(x) * lev[k] * (k == 1 ? 1.0 : 1.0); }
            o[(size_t) i] = y * (0.78 + 0.22 * wa.tick());
        }
        return o;
    }
};
} // namespace sb
