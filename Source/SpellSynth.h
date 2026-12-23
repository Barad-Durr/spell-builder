#pragma once
// Spell Builder: the spell synthesizer. One call makes one finished spell sound (stereo) plus its four phase stems.
// school x power x length x WEIGHT x CHARACTER x seed. Same request = same sound.
// There are no hits in here: a spell gathers, is let go, flies and fades. What it lands on is somebody else's sound.
#include "SpellPhys.h"
#include "SpellMatter.h"
#include <array>

namespace sb
{
enum School { FIRE = 0, LIGHTNING, ARCANE, HOLY, ICE, EARTH, DARK, NATURE, LIGHT, NumSchools }; // the plugin offers two sides: LIGHT (holy, nature or arcane, whatever comes) and DARK
enum Length { SHORT = 0, MEDIUM, LONG, NumLengths };
enum Stem { ST_CHARGE = 0, ST_CAST, ST_BODY, ST_TAIL, NumStems };

struct SpellRequest
{
    int school = LIGHT, power = 0, tier = MEDIUM;   // power 0 = spell, 1 = ultimate; tier = length
    double weight = 0.5, character = 0.4;
    uint64_t seed = 1;
    int micro = 0;                                 // 0 = the sound itself, 1.. = close variations of it
};

struct SpellSound
{
    double sr = 48000;
    std::vector<float> L, R;
    std::array<std::vector<float>, NumStems> sL, sR;
    double seconds() const { return sr > 0 ? (double) L.size() / sr : 0.0; }
    bool empty() const { return L.empty(); }
};

class SpellRenderer
{
public:
    explicit SpellRenderer(double samplerate = 48000) : sr(samplerate), G(samplerate), P(samplerate), M(samplerate) {}

    SpellSound render(const SpellRequest& q)
    {
        NoDenormals nd;
        setup(q); alloc(D + 0.6); gesture(); school_();
        return finish(false);
    }
    // a seamless loop of the middle of the spell
    SpellSound renderLoop(const SpellRequest& q, double loopSeconds)
    {
        NoDenormals nd;
        setup(q);
        const double xf = std::min(0.6, loopSeconds * 0.25); D = loopSeconds + xf;
        alloc(D + 0.1); shape = 7; tr = 0.0; school_();
        SpellSound s = finish(true);
        const int n = (int) std::lround(loopSeconds * sr), x = (int) std::lround(xf * sr);
        if ((int) s.L.size() < n + x) return s;
        SpellSound o; o.sr = sr; o.L.assign(s.L.begin(), s.L.begin() + n); o.R.assign(s.R.begin(), s.R.begin() + n);
        for (int i = 0; i < x; ++i)
        {
            const double u = (double) i / x, a = std::sin(0.5 * kPi * u), b = std::cos(0.5 * kPi * u);
            o.L[(size_t) i] = (float) clampd(s.L[(size_t) i] * a + s.L[(size_t) (n + i)] * b, -0.95, 0.95);
            o.R[(size_t) i] = (float) clampd(s.R[(size_t) i] * a + s.R[(size_t) (n + i)] * b, -0.95, 0.95);
        }
        return o;
    }

    static const char* schoolName(int s) { static const char* n[] = { "Fire", "Lightning", "Arcane", "Holy", "Ice", "Earth", "Dark", "Nature", "Light" }; return n[std::max(0, std::min(8, s))]; }
    static const char* tierName(int t) { static const char* n[] = { "Short", "Medium", "Long" }; return n[std::max(0, std::min(2, t))]; }
    static const char* powerName(int p) { return p > 0 ? "Ultimate" : "Spell"; }

private:
    double sr; Gen G; Phys P; Matter M;
    Rng R { 1 };                  // the recipe: which layers, which notes, which shape
    Rng Z { 1 };                  // the grain of the noise: different in every close variation
    int school = 0, power = 0, tier = 1, micro = 0; double W = 0.5, C = 0.4, U = 0.0, K = 1.0, D = 2.0, tr = 0.4;
    double bias = 0.0, tint = 1.0; // dark magic: how loud the shared layers are, how open the strings are
    int shape = 0, act = 0; double side = 1.0, wph = 0.0, wn = 3.0, wdir = 1.0;
    std::array<Buf, NumStems> stL, stR;

    // ------------------------------------------------------------------ setup
    void setup(const SpellRequest& q)
    {
        school = std::max(0, std::min(8, q.school)); if (school == LIGHT) { Rng h(q.seed * 7349ull + (uint64_t) (q.tier * 31 + q.power * 5 + 3)); const int k = h.irange(0, 9); school = k < 4 ? HOLY : k < 7 ? NATURE : ARCANE; } power = q.power > 0 ? 1 : 0; tier = std::max(0, std::min(2, q.tier)); micro = std::max(0, q.micro);
        W = clampd(q.weight, 0.0, 1.0); C = clampd(q.character, 0.0, 1.0); U = power;
        const uint64_t base = q.seed * 1000003ull + (uint64_t) (school * 131 + power * 17 + tier * 3 + 7);
        R.seedWith(base); Z.seedWith(base * 31ull + (uint64_t) micro * 7919ull + 5ull); P.T.seedWith(base ^ 0x51ED27ull);
        const double lo[3] = { 0.55, 1.5, 3.4 }, hi[3] = { 1.3, 3.0, 6.6 };
        D = R.range(lo[tier], hi[tier]) * (power ? (tier == SHORT ? 1.6 : 1.3) : 1.0); act = 0;
        K = lerp(1.22, 0.80, W) * R.range(0.90, 1.12);
        if (micro > 0) { D *= 1.0 + 0.055 * Z.bi(); K *= std::pow(2.0, 0.65 * Z.bi() / 12.0); }
        shape = 0; bias = 0.0; tint = 1.0; side = R.chance(0.5) ? 1.0 : -1.0; wph = R.uni(); wn = (double) R.irange(2, 4); wdir = R.chance(0.5) ? 1.0 : 0.0;
    }
    void alloc(double seconds) { const size_t n = (size_t) std::lround(seconds * sr); for (int s = 0; s < NumStems; ++s) { stL[(size_t) s].assign(n, 0.0); stR[(size_t) s].assign(n, 0.0); } }

    // ------------------------------------------------------------------ the gesture: how the whole spell breathes
    // 0 throw  1 surge  2 bloom  3 waves  4 stream  5 vortex  6 rise  7 endless (for loops)
    // an ultimate is a little drama of its own, never just a longer spell:
    // 10 cataclysm (gathers, sucks the air out, breaks loose, aftershocks)  11 three waves, each bigger  12 awakening (climbs in steps, stands, breathes out)
    // 13 onslaught (loose at once, pulses faster and faster, last surge)    14 maelstrom (spins up, stops dead, blooms)
    void gesture()
    {
        if (power > 0)
        {
            static const double w[3][5] = { { 5, 1, 1, 2, 3 }, { 4, 3, 2, 3, 3 }, { 3, 3, 3, 3, 3 } }, a[5] = { 0.46, 0.70, 0.55, 0.72, 0.56 };
            double tot = 0; for (double v : w[tier]) tot += v; double r = R.uni() * tot; int k = 0; for (; k < 4; ++k) { r -= w[tier][k]; if (r <= 0) break; }
            shape = 10 + k; tr = D * a[k] * R.range(0.92, 1.08) * (micro > 0 ? 1.0 + 0.04 * Z.bi() : 1.0); act = R.irange(0, 3); return;
        }
        static const double w[3][7] = { { 5, 2, 4, 0, 0, 0, 1.5 }, { 4, 3, 3, 1.8, 1.8, 1.6, 1.5 }, { 2.5, 3, 2.5, 2.6, 2.4, 2.4, 1.6 } };
        double tot = 0; for (double v : w[tier]) tot += v;
        double r = R.uni() * tot; for (int k = 0; k < 7; ++k) { r -= w[tier][k]; if (r <= 0) { shape = k; break; } }
        const double a[7] = { 0.22, 0.52, 0.16, 0.3, 0.12, 0.2, 0.84 };
        tr = D * a[shape] * R.range(0.8, 1.2) * (micro > 0 ? 1.0 + 0.08 * Z.bi() : 1.0);
        tr = clampd(tr, 0.05, D * 0.93);
    }
    double env(double t) const // the strength of the spell over time, 0..1
    {
        if (shape == 7) return 0.85;
        if (t <= 0 || t >= D) return 0.0;
        const double L = D - tr, a = t / tr, b = (t - tr) / std::max(0.05, L), end = smooth01((D - t) / (0.22 * D));
        switch (shape)
        {
            case 0: { const double aw = school == FIRE || school == EARTH ? 0.24 : 0.10; return t < tr ? 0.38 * std::pow(a, 1.6) + 0.62 * smooth01((t - tr + 0.55 * aw) / aw) : std::min(1.0, 0.38 + 0.62 * smooth01((t - tr + 0.55 * aw) / aw)) * (0.78 * std::exp(-b * 4.2) + 0.22 * std::exp(-b * 1.6)) * end; }
            case 1: return t < tr ? std::pow(smooth01(a), 1.35) : (std::exp(-b * 2.6)) * end;
            case 2: return t < tr ? smooth01(a) : (0.6 * std::exp(-b * 3.0) + 0.4 * (1 - b)) * end;
            case 3: { double e = 0; for (int k = 0; k < (int) wn; ++k) { const double c = D * (0.16 + 0.68 * k / std::max(1.0, wn - 1)), wd = D * 0.52 / wn; const double x = (t - c) / wd; const double g = wdir > 0.5 ? 0.55 + 0.45 * k / (wn - 1) : 1.0 - 0.4 * k / (wn - 1); e = std::max(e, g * std::exp(-(x < 0 ? 2.6 : 1.4) * x * x)); } return e * end * smooth01(t / 0.06); }
            case 4: return smooth01(a) * (0.86 + 0.14 * std::sin(t * 5.1 + wph * 6)) * smooth01((D - t) / (0.3 * D));
            case 5: { const double u = t / D; const double hz = 2.0 + 6.5 * u; return smooth01(u / 0.25) * (0.62 + 0.38 * std::sin(kTwoPi * (hz * t * 0.6 + wph))) * smooth01((D - t) / (0.16 * D)); }
            case 10: { const double gap = std::min(0.16, 0.16 * tr), up = std::min(0.09, 0.12 * tr); if (t < tr - gap) return 0.05 + 0.5 * std::pow(t / (tr - gap), 2.2); if (t < tr - up * 0.5) return lerp(0.55, 0.05, smooth01((t - tr + gap) / (gap - up * 0.5) * 1.6));
                       const double rise = 0.05 + 0.95 * smooth01((t - tr + 0.5 * up) / up), q = std::exp(-2.3 * b) + 0.42 * std::exp(-std::pow((b - 0.38) / 0.10, 2)) + 0.26 * std::exp(-std::pow((b - 0.66) / 0.09, 2)); return std::min(1.0, rise * q) * end; }
            case 11: { static const double cc[3] = { 0.17, 0.42, 0.70 }, gg[3] = { 0.40, 0.66, 1.0 }; double e = 0; for (int k = 0; k < 3; ++k) { const double x = (t / D - cc[k] * (tr / D) / 0.70) / 0.115; e = std::max(e, gg[k] * std::exp(-(x < 0 ? 2.2 : (k == 2 ? 0.75 : 1.3)) * x * x)); } return std::max(e, 0.10 * smooth01(t / (0.1 * D))) * smooth01((D - t) / (0.18 * D)); }
            case 12: { const double u = t / D; double e = 0; for (int k = 0; k < 4; ++k) e += 0.25 * smooth01((u - 0.02 - 0.145 * k) / 0.075); return std::pow(e, 1.25) * (0.94 + 0.06 * std::sin(kTwoPi * 1.3 * t)) * smooth01((D - t) / (0.24 * D)); }
            case 13: { const double u = t / D, hz = lerp(2.2, 9.0, smooth01(u / 0.7)), ph = t * 2.2 + (hz - 2.2) * t * 0.4; const double pulse = 0.5 + 0.5 * std::cos(kTwoPi * (ph + 0.1)); if (t < tr) return smooth01(u / 0.05) * lerp(0.62, 0.72, u) * lerp(0.17, 0.45 + 0.55 * std::pow(pulse, 1.5), smooth01((tr - t) / 0.05)); return (0.122 + 0.878 * smooth01((t - tr) / 0.07)) * std::exp(-2.4 * b) * end; }
            case 14: { const double gap = std::min(0.12, 0.12 * tr); if (t < tr - gap) { const double u = t / (tr - gap), ph = 1.4 * t + 5.5 * t * u * u; return (0.12 + 0.68 * std::pow(u, 1.4)) * lerp(0.5 + 0.5 * std::pow(0.5 + 0.5 * std::sin(kTwoPi * (ph + wph)), 1.0 - 0.4 * u), 1.0, smooth01((u - 0.9) / 0.1)); } if (t < tr) return 0.8 * std::exp(-(t - tr + gap) / (0.2 * gap)) + 0.03; return (0.035 + 0.965 * smooth01((t - tr) / 0.09)) * (0.55 * std::exp(-b * 3.5) + 0.45 * (1 - b)) * end; }
            default: return t < tr ? 0.06 + 0.94 * std::pow(a, 2.0) : std::exp(-b * 3.2) * smooth01((1.0 - b) / 0.6);
        }
    }
    double panAt(double t) const
    {
        if (shape == 5 || shape == 7) return 0.55 * std::sin(kTwoPi * (0.35 * t + wph));
        if (shape == 14) return (t < tr ? 0.8 : 0.8 * std::exp(-(t - tr) / 0.4)) * std::sin(kTwoPi * ((0.5 + 1.6 * t / D) * t + wph));
        if (shape == 11) return side * 0.45 * std::sin(kPi * 2.2 * t / D);
        if (shape == 0) return side * lerp(-0.1, 0.6, smooth01((t - tr) / std::max(0.05, 0.7 * (D - tr))));
        return side * 0.25 * std::sin(kPi * t / D + wph);
    }
    double bright(double t) const { const double e = env(t); return lerp(-3.0, 1.5, std::sqrt(e)) - 2.2 * std::max(0.0, C - 0.4); } // dB per octave

    // ------------------------------------------------------------------ placing layers
    enum Role { FOLLOW, AIR, GATHER, LETGO, AFTER, FREE };
    double roleEnv(int role, double t) const
    {
        if (shape == 7) return role == LETGO || role == GATHER || role == AFTER ? 0.0 : (role == FREE ? 1.0 : 0.85);
        const double e = env(t);
        switch (role)
        {
            case AIR: return std::pow(e, 0.6);
            case GATHER: return t < tr ? std::pow(clampd(t / tr, 0, 1), 1.7) : std::exp(-(t - tr) / 0.05);
            case LETGO: { const double w = 0.16 + 0.05 * D; const double aw = school == FIRE || school == EARTH ? 0.16 : 0.07; return t < tr ? smooth01((t - tr + aw) / aw) : std::exp(-(t - tr) / w); }
            case AFTER: { const double b = (t - tr) / std::max(0.05, D - tr); return b < 0 ? 0.0 : smooth01(b / 0.12) * std::pow(1.0 - clampd(b, 0, 1), 1.4); }
            case FREE: return smooth01(t / (0.08 * D)) * smooth01((D - t) / (0.25 * D));
            default: return e;
        }
    }
    void lay(int stem, Buf m, double db, int role, double width = 0.5, double panScale = 1.0, double at = 0.0)
    {
        if (m.empty()) return;
        db += bias; if (micro > 0) db += 1.6 * Z.bi();
        for (size_t i = 0; i < m.size(); ++i) m[i] *= roleEnv(role, at + (double) i / sr);
        if (shape != 7) { const size_t f = std::min(m.size() / 3, (size_t) (0.09 * sr)); for (size_t i = 0; i < f; ++i) m[m.size() - 1 - i] *= smooth01((double) i / (double) f); }
        // level by loudness (loudest 80 ms), but a spiky layer is never allowed to be all spike
        const int w = std::max(1, (int) (0.08 * sr)); double acc = 0, best = 1e-14, pk = 1e-9;
        for (size_t i = 0; i < m.size(); ++i) { acc += m[i] * m[i]; if (i >= (size_t) w) acc -= m[i - (size_t) w] * m[i - (size_t) w]; best = std::max(best, acc / w); pk = std::max(pk, std::fabs(m[i])); }
        if (pk < 1e-7) return;
        const double g = dbToGain(db) * 0.2 / std::max(std::sqrt(best), pk * 0.13);
        (void) R.irange(97, 331); (void) R.irange(353, 911);
        place(stem, m, g, width, panScale, 0, true, at);
    }
    // stereo width out of sparse random echoes (they never repeat, so they never ring like metal)
    void place(int stem, const Buf& m, double g, double width, double panv, double dummy, bool follow, double at)
    {
        (void) dummy; Buf& L = stL[(size_t) stem]; Buf& Q = stR[(size_t) stem]; const long s0 = std::lround(at * sr), n = (long) m.size(), N0 = (long) L.size();
        int td[10]; double ta[10]; for (int k = 0; k < 10; ++k) { const double u = (k + Z.uni()) / 10.0; td[k] = (int) ((0.0012 + 0.021 * u) * sr); ta[k] = ((k & 1) ? 1 : -1) * std::exp(-1.6 * u) * 0.42; }
        const double c0 = std::cos((clampd(panv, -1, 1) + 1) * 0.25 * kPi), s1 = std::sin((clampd(panv, -1, 1) + 1) * 0.25 * kPi); double cl = c0, cr = s1;
        for (long i = 0; i < n; ++i)
        {
            const long k = s0 + i; if (k < 0) continue; if (k >= N0) break; double d = 0; for (int q = 0; q < 10; ++q) if (i >= td[q]) d += m[(size_t) (i - td[q])] * ta[q];
            if (follow && ((i & 31) == 0)) { const double th = (clampd(panAt((double) k / sr) * panv, -1, 1) + 1.0) * 0.25 * kPi; cl = std::cos(th); cr = std::sin(th); }
            const double v = m[(size_t) i] * g * 1.41421356 * (1 - 0.25 * width), x = d * g * width * 0.75; L[(size_t) k] += v * cl + x; Q[(size_t) k] += v * cr - x;
        }
    }
    // a layer that already lives in stereo. follow = shaped by its role; otherwise only placed in time
    void layS(int stem, St m, double db, int role, double at = 0.0, double panScale = 0.6, bool shaped = true)
    {
        if (m.size() == 0) return;
        db += bias; if (micro > 0) db += 1.4 * Z.bi();
        if (shape == 7 && at > 0) at = std::fmod(at, std::max(0.1, D - 0.7));
        if (shaped) for (size_t i = 0; i < m.size(); ++i) { const double e = roleEnv(role, at + (double) i / sr); m.L[i] *= e; m.R[i] *= e; }
        if (shape != 7) { const size_t f = std::min(m.size() / 3, (size_t) (0.09 * sr)); for (size_t i = 0; i < f; ++i) { const double k = smooth01((double) i / (double) f); m.L[m.size() - 1 - i] *= k; m.R[m.size() - 1 - i] *= k; } }
        const int w = std::max(1, (int) (0.08 * sr)); double acc = 0, best = 1e-14, pk = 1e-9;
        for (size_t i = 0; i < m.size(); ++i) { acc += 0.5 * (m.L[i] * m.L[i] + m.R[i] * m.R[i]); if (i >= (size_t) w) acc -= 0.5 * (m.L[i - (size_t) w] * m.L[i - (size_t) w] + m.R[i - (size_t) w] * m.R[i - (size_t) w]); best = std::max(best, acc / w); pk = std::max(pk, std::max(std::fabs(m.L[i]), std::fabs(m.R[i]))); }
        if (pk < 1e-7) return;
        const double g = dbToGain(db) * 0.2 / std::max(std::sqrt(best), pk * 0.10); Buf& L = stL[(size_t) stem]; Buf& Q = stR[(size_t) stem]; const size_t s0 = (size_t) std::lround(std::max(0.0, at) * sr); double bl = 1, br = 1;
        for (size_t i = 0; i < m.size() && s0 + i < L.size(); ++i) { if ((i & 31) == 0) { const double p = clampd(panAt((double) (s0 + i) / sr) * panScale, -0.9, 0.9); bl = std::min(1.0, 1 - p); br = std::min(1.0, 1 + p); } L[s0 + i] += (m.L[i] * bl + m.R[i] * (1 - br) * 0.6) * g; Q[s0 + i] += (m.R[i] * br + m.L[i] * (1 - bl) * 0.6) * g; }
    }
    St wide(const Buf& b, double p, double depth = 0.0, double len = 0.35, double lp = 3500) // mono source set in space; depth moves it away
    {
        St o(b.size()); double l, r; Matter::pan(p, l, r); for (size_t i = 0; i < b.size(); ++i) { o.L[i] = b[i] * l * (1 - 0.6 * depth); o.R[i] = b[i] * r * (1 - 0.6 * depth); }
        if (depth > 0) { St e = M.scatter(b, len, 110, lp, Z); for (size_t i = 0; i < b.size(); ++i) { o.L[i] += e.L[i] * depth; o.R[i] += e.R[i] * depth; } } return o;
    }
    static void reverseS(St& a) { Gen::reverse(a.L); Gen::reverse(a.R); }
    static St addS(St a, const St& b, double g) { for (size_t i = 0; i < a.size() && i < b.size(); ++i) { a.L[i] += b.L[i] * g; a.R[i] += b.R[i] * g; } return a; }
    bool ch(double p) { return R.chance(p); }
    double amt(double a, double b) { return R.range(a, b); } // a layer level in dB, part of the recipe
    static Fn c(double v) { return [v](double) { return v; }; }
    Fn live(double lo, double hi) const { return [this, lo, hi](double t) { return lo + (hi - lo) * env(t); }; }

    Buf tex(int id, double pitch = 1.0, double depth = 1.0, double speed = 1.0, double lo = 0, double hi = 1e9)
    {
        TexOpt o; o.pitch = pitch * std::pow(K, 0.6); o.depth = depth; o.speed = speed; o.lo = lo; o.hi = hi;
        o.tilt = [this](double t) { return bright(t); }; o.stir = [this](double t) { return shape == 7 ? 0.2 : 1.1 * env(t) - 0.5; };
        return texture(sr, D, id, o, Z);
    }
    // reversed bloom: the sound is heard before it happens (ghostly, magical)
    Buf smear(Buf b, bool back, double lp)
    {
        if (back) Gen::reverse(b);
        { St e = M.scatter(b, 0.55, 150, lp, Z); for (size_t i = 0; i < b.size(); ++i) b[i] = 0.35 * b[i] + e.L[i]; }
        if (back) Gen::reverse(b);
        return b;
    }
    // the weight under a spell: it swells, it never thumps
    void lowSwell(double db, double lp = 95) { lay(ST_BODY, G.rumble(D, lp * K, 3, 0.35, Z), db + lerp(-7.0, 5.0, W) + 3.0 * U, FOLLOW, 0.3, 0.3); }
    // moving air when the spell is let go
    void rush(double db, double f0, double f1, double q, double air, int stem = ST_CAST)
    {
        const double pre = std::min(tr, 0.10 + 0.05 * D), L = pre + std::min(D - tr, 0.22 + 0.16 * D);
        lay(stem, G.whoosh(L, f0 * K, f1 * K, q, pre / L, air, Z, 1.6), db, FREE, 0.5, 1.0, tr - pre);
    }
    std::vector<double> scale(double root, int kind) const
    {
        static const std::vector<std::vector<double>> s = { { 0, 4, 7, 12 }, { 0, 2, 7, 14 }, { 0, 5, 7, 12 }, { 0, 4, 7, 11, 14 }, { 0, 4, 6, 11 }, { 0, 3, 7, 14 }, { 0, 2, 4, 6, 8, 10 }, { 0, 1, 6, 7 }, { 0, 2, 4, 7, 9, 12 }, { 0, 3, 6, 9 } };
        std::vector<double> o; for (double n : s[(size_t) kind]) o.push_back(root * std::pow(2.0, n / 12.0)); return o;
    }
    std::vector<Gen::Mode> glass(double f, double tau)
    {
        const double r[5] = { 1.0, 2.32, 4.25, 6.63, 9.38 }, a[5] = { 1.0, 0.55, 0.32, 0.2, 0.1 }; std::vector<Gen::Mode> m;
        for (int k = 0; k < 5; ++k) { m.push_back({ f * r[k], tau / (1 + 0.6 * k), a[k] }); m.push_back({ f * r[k] * 1.0035, tau / (1 + 0.6 * k), a[k] * 0.5 }); } return m;
    }
    // tone that wanders and folds: living energy without bells
    Buf morph(const std::vector<double>& fs, double index, double warble)
    {
        const int n = G.N(D); Buf o((size_t) n, 0.0); std::vector<double> a(fs.size()), b(fs.size()); for (size_t k = 0; k < fs.size(); ++k) { a[k] = Z.uni(); b[k] = Z.uni(); }
        Wander w, v; w.init(Z, sr, 0.9); v.init(Z, sr, 6.5); const double rt = R.chance(0.5) ? 1.414 : (R.chance(0.5) ? 0.5 : 2.76);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr, e = env(t), bend = std::pow(2.0, (warble * (0.6 * w.tick() + 0.4 * v.tick())) / 12.0); double x = 0;
            for (size_t k = 0; k < fs.size(); ++k) { a[k] += fs[k] * bend / sr; b[k] += fs[k] * rt * bend / sr; x += std::sin(kTwoPi * a[k] + index * (0.3 + e) * std::sin(kTwoPi * b[k])) / (1.0 + 0.35 * k); }
            o[(size_t) i] = x;
        }
        return o;
    }
    Buf choir(const std::vector<double>& notes, int v0, int v1, double size, double breath)
    {
        Buf s((size_t) G.N(D), 0.0);
        for (double f : notes) { const double pitch = f, sh = R.range(0.96, 1.05) / size, vb = R.range(4.4, 5.8); Buf v = G.voice(D, [pitch](double) { return pitch; }, v0, v1, sh, breath, vb, 15, Z); for (size_t i = 0; i < s.size() && i < v.size(); ++i) s[i] += v[i]; }
        return s;
    }

    void school_()
    {
        switch (school) { case FIRE: fire(); break; case LIGHTNING: lightning(); break; case ARCANE: arcane(); break; case HOLY: holy(); break;
                          case ICE: ice(); break; case EARTH: earth(); break; case DARK: dark(); break; default: nature(); break; }
        if (power > 0 && shape != 7) { signature(); colossus(); }
        if (C > 0.6) { const double r0 = R.range(44, 62); lay(ST_BODY, G.pad(D, { r0, r0 * 1.0595, r0 * 1.414 }, 18, 260, 0.1, 0.1, Z), -20 + 14 * (C - 0.6) / 0.4, FOLLOW, 0.6, 0.3); }
    }

    // =================================================================== FIRE: burning gas that tears, splitting wood, embers. No hiss
    void fire()
    {
        const int kind = R.irange(0, 5); // 0 thrown fireball, 1 flame jet, 2 bonfire flare, 3 circling flames, 4 embers, 5 breath of the furnace
        const double sz = R.range(0.8, 1.5) / K, br = R.range(0.55, 1.15); auto F = [this](double lo, double p) { return [this, lo, p](double t) { return lo + (1 - lo) * std::pow(env(t), p); }; };
        // the wood: few, big and dry. This is what says "real fire"
        const double pr = (kind == 4 ? 16 : kind == 2 ? 13 : 8) * R.range(0.8, 1.3); lay3(ST_BODY, M.splinters(D, live(pr * 0.5, pr * 1.4), R.range(0.8, 1.4), 1.0, Z), kind == 4 || kind == 2 ? 4 : amt(-1, 2), AIR);
        // the flame
        const double fl = kind == 4 ? -9 : (kind == 2 ? -4 : 0);
        layS(ST_BODY, M.flame(D, F(0.25, 0.8), sz, kind == 5 ? 0.45 * br : br, kind == 1 ? 1.35 : R.range(0.5, 1.1), Z), fl, FOLLOW);
        if (kind == 1) { layS(ST_BODY, M.flame(D, F(0.45, 0.6), sz * 0.55, 1.3, 1.6, Z), -4, FOLLOW); }                                                      // the hard blue root of the jet
        if (kind == 3) { St a = M.flame(D, F(0.4, 0.7), sz * 0.7, br * 1.2, 0.8, Z); const double hz = R.range(1.3, 2.6), ph = R.uni(); for (size_t i = 0; i < a.size(); ++i) { const double x = std::sin(kTwoPi * (hz * (double) i / sr + ph)), v = 0.35 + 0.65 * std::pow(0.5 + 0.5 * std::sin(kTwoPi * (2 * hz * (double) i / sr + ph)), 1.6); a.L[i] *= v * (1 - 0.7 * x); a.R[i] *= v * (1 + 0.7 * x); } layS(ST_BODY, a, -1, FOLLOW, 0, 0); }
        if (kind == 5) { St a = M.flame(D, F(0.2, 1.0), sz * 2.2, 0.35, 0.4, Z); layS(ST_BODY, a, 0, FOLLOW, 0, 0.3); }
        // it catches, then it is let go: flame tongues, each a gust of its own
        const int tongues = shape == 7 ? 0 : (kind == 0 ? 1 : R.irange(0, 2)) + (tier == LONG ? 1 : 0);
        for (int k = 0; k < tongues; ++k) { const double ln = R.range(0.35, 0.8), pk = R.range(0.2, 0.42), at = clampd((k == 0 ? tr : R.range(0.1, 0.8) * D) - ln * pk, 0, std::max(0.0, D - ln)), s2 = sz * R.range(0.6, 1.1), b2 = br * 1.35; St a = M.flame(ln, [ln, pk](double t) { const double u = t / ln; return u < pk ? std::pow(u / pk, 1.7) : std::pow(1 - (u - pk) / (1 - pk), 1.6); }, s2, b2, R.range(0.7, 1.5), Z); layS(k ? ST_BODY : ST_CAST, a, (k ? -6 : -2) + 5 * std::log10(0.25 + env(at + ln * pk)), FREE, at, 0.9, false); }
        lay3(ST_CHARGE, M.splinters(D, [this](double t) { return 2 + 26 * std::pow(clampd(t / tr, 0, 1), 2.0); }, 0.75, 0.9, Z), amt(-9, -4), GATHER);
        if (ch(0.55)) lay3(ST_CAST, M.splinters(D, [this](double t) { return 46 * roleEnv(LETGO, t); }, R.range(0.7, 1.2), 1.0, Z), amt(-6, -1), LETGO);
        lay3(ST_TAIL, M.splinters(D, [this](double t) { return 14 * roleEnv(AFTER, t) + 1; }, 0.8, 1.0, Z), amt(-5, 0), AFTER); // embers go on after the flame
        if (ch(0.14)) { Matter::Throat h; h.size = 1.5; h.jitter = 0.07; h.sub = 0.8; h.air = 0.5; h.v0 = 1; h.v1 = 0; h.v2 = 1; const double f = R.range(48, 70) * K; layS(ST_BODY, wide(M.throat(D, [this, f](double t) { return f * (0.7 + 0.6 * env(t)); }, h, Z), 0, 0.5, 0.12, 1500), amt(-13, -9), FOLLOW); }
        layS(ST_BODY, M.tremor(D, 95 * K, 6, Z), -13 + lerp(-6, 5, W), FOLLOW);
    }
    void lay3(int stem, St m, double db, int role) { layS(stem, std::move(m), db, role, 0, 0.35); }


    // =================================================================== LIGHTNING: crooked channels of torn air. Every tick is a different spark
    void lightning()
    {
        const int kind = R.irange(0, 5); // 0 held arc, 1 chain of bolts, 2 coil, 3 static storm, 4 one great bolt, 5 crawling sparks
        const double f = R.range(70, 150) * std::sqrt(K), th = clampd(R.range(0.45, 0.9) + 0.3 * (W - 0.5), 0.2, 1.2);
        const double arcDb = kind == 4 ? -8 : kind == 1 ? -6 : 0;
        layS(ST_BODY, M.arc(D, [this, f, kind](double t) { return f * (kind == 5 ? 0.18 + 0.5 * env(t) : 0.5 + 0.9 * env(t)); }, th, kind == 2 ? 0.12 : kind == 0 ? 0.4 : R.range(0.55, 0.95), Z), arcDb, FOLLOW);
        if (kind == 2) { const double f2 = f * R.range(1.5, 2.1); layS(ST_BODY, M.arc(D, [f2](double) { return f2; }, 0.5, 0.06, Z), -5, FOLLOW); }                                 // a coil singing: two steady arcs beating
        if (kind == 3 || ch(0.45)) layS(ST_BODY, M.arc(D, c(R.range(14, 40)), 0.95, 1.0, Z), kind == 3 ? 0 : amt(-7, -3), AIR, 0, -0.9);                                          // the wild one: grabs, dies, grabs elsewhere
        if (ch(0.6)) layS(ST_BODY, M.arc(D, live(6, 26), 0.25, 1.0, Z), amt(-9, -4), AIR);                                                                                       // little dry sparks
        { const double f3 = f * 0.4; layS(ST_CHARGE, M.arc(D, [this, f3](double t) { return f3 * (0.25 + 3.0 * std::pow(clampd(t / tr, 0, 1), 2.0)); }, 0.45, 0.6, Z), amt(-9, -4), GATHER); }
        const int nb = shape == 7 ? 0 : kind == 1 ? (tier == SHORT ? 2 : tier == MEDIUM ? R.irange(3, 5) : R.irange(4, 7)) : kind == 4 ? 1 : kind == 5 ? 0 : R.irange(0, 1) + (tier == LONG ? 1 : 0);
        for (int k = 0; k < nb; ++k) strike(k, nb, kind == 4 ? R.range(0.7, 1.0) : R.range(0.05, 0.55), kind == 4 ? 4.0 : kind == 1 ? 1.0 : -1.0);
        if (kind == 4 || ch(0.2)) layS(ST_TAIL, M.thunder(D, R.range(120, 260), Z), kind == 4 ? -4 : amt(-12, -7), AFTER);
        layS(ST_TAIL, M.arc(D, c(R.range(9, 24)), 0.4, 1.0, Z), amt(-10, -5), AFTER, 0, -0.8);
        layS(ST_BODY, M.tremor(D, 85 * K, 11, Z), -20 + lerp(-4, 6, W), FOLLOW);
    }
    void strike(int k, int n, double might, double db)
    {
        const double ln = R.range(0.35, 0.6) + 0.5 * might, u = R.uni(), p = R.bi() * 0.75, d2 = R.range(-6, 0); const double at = clampd(k == 0 && n < 3 ? tr - 0.11 : (0.04 + 0.86 * (k + 0.75 * u) / std::max(1, n)) * D - 0.1, 0, std::max(0.0, D - ln)); const double e = env(at + 0.12);
        layS(k == 0 ? ST_CAST : at > tr + 0.4 * (D - tr) ? ST_TAIL : ST_BODY, M.bolt(ln, might, p, Z), db + (k ? d2 : 0) + (power > 0 ? 3 : 0) + 8 * std::log10(0.2 + 0.8 * e), FREE, at, 0, false);
    }


    // =================================================================== ARCANE: swirling force. Bells are one spice out of many
    void arcane()
    {
        const double f = R.range(95, 230) * K; const auto sc = scale(f, ch(0.5) ? 6 : (ch(0.5) ? 1 : 4)); const int a = R.irange(0, 6), b = (a + R.irange(1, 6)) % 7;
        lay(ST_BODY, G.swirl(D, 0.0015, R.range(0.006, 0.02), R.range(0.3, 1.6), R.range(0.5, 0.78), R.range(1800, 5000), Z), amt(-4, 0), FOLLOW, 0.7);
        for (int k : { a, b }) color(k, f, sc, k == a ? 0.0 : -5.0);
        if (ch(0.6)) lay(ST_BODY, tex(T_Portal, R.range(1.2, 2.6), 0.9, R.range(0.8, 2.0)), amt(-7, -2), FOLLOW, 0.7);
        rush(amt(-6, -1), R.range(300, 900), R.range(1500, 4500), R.range(0.8, 3.0), 0.25);
        if (ch(0.22)) lay(ch(0.5) ? ST_CHARGE : ST_TAIL, G.twinkles(D, c(R.range(8, 26)), 1400, 6500, 0.04, 0.25, &sc, Z), amt(-14, -8), ch(0.5) ? AIR : AFTER, 1.0);
        if (ch(0.45)) { Buf w = G.whoosh(std::max(0.08, tr), 500 * K, 3200 * K, 1.0, 0.95, 0.4, Z); lay(ST_CHARGE, w, amt(-9, -4), GATHER, 0.7); }
        lowSwell(-14);
        if (U > 0) { color((b + R.irange(1, 5)) % 7, f * 0.5, sc, -3.0); lay(ST_BODY, morph({ f * 0.25, f * 0.25 * 1.5 }, 2.5, 0.3), -5, FOLLOW, 0.4); }
    }
    void color(int k, double f, const std::vector<double>& sc, double db)
    {
        switch (k)
        {
            case 0: lay(ST_BODY, morph({ f, f * 1.498, f * 2.01 }, R.range(1.5, 5.0), R.range(1, 5)), db - 4, FOLLOW, 0.6); break;                          // folding energy
            case 1: { Buf p = G.pad(D, { sc[0], sc[1], sc[sc.size() / 2] }, 12, R.range(900, 2600), 0.05, 0.05, Z); G.tremolo(p, R.range(5, 15), 0.75, Z); lay(ST_BODY, p, db - 4, FOLLOW, 0.7); break; } // pulsing pad
            case 2: { const double g0 = f * 2.0, bend = R.range(-9, 9); lay(ST_BODY, P.ghost(D, g0, bend, 0.8, Z), db - 5, FOLLOW, 0.7); break; }               // unknown voice
            case 3: { Buf m = G.modal(D, glass(f * 3.0, D * 0.35), 0.3, Z, 6); Gen::reverse(m); lay(ST_CHARGE, m, db - 5, FREE, 0.8); break; }                 // glass running backwards
            case 4: { const int n = 5 + (int) (D * 5); for (int i = 0; i < n; ++i) { const double u = R.uni(), q = sc[(size_t) R.irange(0, (int) sc.size() - 1)] * (R.chance(0.5) ? 2 : 4), at = u * D * 0.85, ln = R.range(0.06, 0.2), up = R.range(0.6, 1.9); // bubbles of force: little gliding blips
                          Buf z((size_t) G.N(ln)); double ph = 0; for (size_t j = 0; j < z.size(); ++j) { const double t = j / sr / ln; ph += q * std::pow(up, t) / sr; z[j] = std::sin(kTwoPi * ph + 1.2 * std::sin(kPi * ph)) * std::sin(kPi * t) * (0.2 + env(at)); } layRaw(ST_BODY, z, db - 9 + 4 * R.bi(), R.bi() * 0.8, 0.5, at); } break; }
            case 5: { Buf m = G.modal(D, glass(f * 4.0, 0.3 + 0.2 * D), 1.0, Z, 6); layRaw(ST_CAST, m, db - 8, 0, 0.7, std::max(0.0, tr - 0.01)); lay(ST_TAIL, G.twinkles(D, c(18), 1600, 6500, 0.05, 0.3, &sc, Z), db - 10, AFTER, 1.0); break; } // bells
            default: { Buf r = tex(T_RevCym, R.range(0.6, 1.2), 0.6, 1.0); lay(ST_CHARGE, r, db - 5, shape == 7 ? FOLLOW : GATHER, 0.9); Buf h = G.pad(D, { f, f * 2.0 }, 7, 700, 0.05, 0.05, Z); lay(ST_BODY, h, db - 5, FOLLOW, 0.4); break; } // breath of a gate
        }
    }

    // =================================================================== HOLY: light. A different group of players every time
    void holy()
    {
        const double f = R.range(185, 300) * std::sqrt(K); const int sk = R.irange(0, 5); auto sc = scale(f, sk); std::vector<double> up; for (double x : sc) up.push_back(x * 2);
        const bool sing = ch(0.72); const int lead = R.irange(0, 4);
        if (sing) { std::vector<double> v(sc.begin(), sc.begin() + std::min<size_t>(sc.size(), (size_t) (3 + R.irange(0, 1)))); if (ch(0.4)) for (auto& x : v) x *= 0.5; if (U > 0) v.push_back(f * 2.0); const int v0 = R.irange(0, 2), v1 = R.irange(0, 2); lay(ST_BODY, choir(v, v0, v1, R.range(0.8, 1.05), R.range(0.06, 0.3)), amt(-3, 0), FOLLOW, 0.9, 0.3); }
        else lay(ST_BODY, G.pad(D, { sc[0], sc[1], sc[2] }, R.range(4, 10), R.range(1400, 3200), 0.08, 0.1, Z), amt(-3, 0), FOLLOW, 0.9, 0.3);
        switch (lead)
        {
            case 0: { const double br = R.range(1.5, 2.6); std::vector<Gen::Mode> m; for (int i = 0; i < 4; ++i) for (double x : sc) m.push_back({ x * br * (i + 1), 9.0, 1.0 / (1 + i) }); Buf b = G.modal(D, m, D * 300, Z, 5); G.tremolo(b, R.range(3, 7), 0.35, Z); lay(ST_BODY, b, -8, FOLLOW, 0.9); break; } // bowed glass
            case 1: { const double r[8] = { 0.5, 1, 1.2, 1.5, 2, 2.5, 3, 4.2 }, a[8] = { 0.5, 1, 0.8, 0.45, 0.9, 0.35, 0.3, 0.22 }; std::vector<Gen::Mode> m; for (int k = 0; k < 8; ++k) m.push_back({ f * 2 * r[k], (0.5 + 0.35 * D) / (1 + 0.3 * k), a[k] }); layRaw(ST_CAST, G.modal(D, m, 6, Z, 3), -7, 0, 0.6, std::max(0.0, tr - 0.01)); break; } // one soft bell
            case 2: { const int n = R.irange(4, 9); const double st = R.range(0.03, 0.11); for (int k = 0; k < n; ++k) layRaw(ST_CAST, G.pluck(1.4, up[(size_t) (k % (int) up.size())] * (k >= (int) up.size() ? 2 : 1), 0.7, 1.3, Z), -12 - 0.4 * k, -0.6 + 1.2 * k / n, 0.3, std::max(0.0, tr - 0.05) + k * st); break; } // harp run (only here)
            case 3: lay(ST_BODY, morph({ f * 2, f * 3, f * 4.01 }, 0.7, 0.35), -9, AIR, 0.9); break;                                                    // flute-like light
            default: break;                                                                                                                            // no lead at all
        }
        if (ch(0.55)) { Buf a = G.burst(D, 13000, 9000, 50, 0.01, false, Z); G.highpass(a, 5000); lay(ST_BODY, a, amt(-22, -15), AIR, 1.0); }
        if (ch(0.38)) lay(ST_TAIL, G.twinkles(D, c(R.range(10, 40)), 2200, 9000, 0.05, 0.35, &sc, Z), amt(-13, -7), ch(0.5) ? AFTER : AIR, 1.0);
        if (ch(0.35)) { const int n = tier == SHORT ? 1 : R.irange(1, 3); for (int k = 0; k < n; ++k) { const double ln = R.range(0.35, 0.8); layRaw(ST_BODY, G.whoosh(ln, 260, 1300, 0.8, 0.35, 0.25, Z), amt(-9, -5), side * (k % 2 ? -0.5 : 0.5), 0.6, clampd(tr - 0.12 + k * 0.38, 0, std::max(0.0, D - ln))); } } // wings
        if (ch(0.35)) lay(ST_BODY, G.pad(D, { sc[0] * 0.5, sc[2] * 0.5 }, 4, 900, 0.1, 0.1, Z), amt(-10, -6), FOLLOW, 0.6, 0.2);
        if (ch(0.5)) { Buf s = choir({ sc[0] * 2, sc[2] * 2 }, 1, 2, 0.85, 0.4); lay(ST_CHARGE, smear(s, true, 5000), amt(-10, -5), shape == 7 ? FOLLOW : GATHER, 1.0); }
        rush(amt(-13, -7), 900, 5200, 0.7, 0.6);
        if (U > 0) { std::vector<double> v { f * 0.5, f * 0.75, f, f * 1.5 }; lay(ST_BODY, choir(v, 1, 0, 1.1, 0.1), -4, FOLLOW, 0.9, 0.2); lay(ST_BODY, G.pad(D, { f * 0.25, f * 0.5 }, 5, 600, 0.1, 0.1, Z), -7, FOLLOW, 0.4, 0.2); }
    }

    // =================================================================== ICE: plates that break, frost that grows, a slow cold wind. Every crack has a body; nothing buzzes
    Matter::Solid iceStuff(double lo, double hi, double ring) const
    {
        Matter::Solid s; s.fLo = lo * K; s.fHi = hi * std::sqrt(K); s.qLo = 9 * ring; s.qHi = 26 * ring; s.modes = 9; s.contact = 0.00009; s.split = 0.65; s.splitMax = 14; s.splitGap = 0.0065; s.tail = 0.62; s.tick = 0.32; s.lean = 0.42; s.width = 0.8; return s;
    }
    void ice()
    {
        const int kind = R.irange(0, 5); // 0 freezing over, 1 cracking sheet, 2 frost breath, 3 crushed ice, 4 ice shards, 5 glacier
        const double lo = kind == 5 ? R.range(110, 190) : kind == 1 ? R.range(260, 420) : R.range(420, 760);
        // breaking plates
        { auto s = iceStuff(lo, kind == 5 ? 1500 : 4300, 1.0); s.sizeBias = R.range(0.9, 1.8); const double r = kind == 1 ? 11 : kind == 5 ? 7 : kind == 2 ? 3 : 8; layS(ST_BODY, M.solids(D, live(r * 0.3, r * 1.6), s, Z), kind == 2 ? -7 : 0, FOLLOW); }
        // crushing: many small dull pieces rubbing together, like a boot in hard snow
        { auto s = iceStuff(650, 3600, 0.42); s.modes = 6; s.contact = 0.00018; s.tick = 0.4; s.split = 0.8; s.splitMax = 9; s.splitGap = 0.0035; s.tail = 0.4; const double r = kind == 3 ? 60 : kind == 0 ? 42 : 26; layS(ST_BODY, M.solids(D, live(r * 0.25, r * 1.3), s, Z), kind == 3 ? 1 : kind == 0 ? -2 : amt(-9, -5), FOLLOW); }
        // frost creeping forward: little snaps closer and closer together
        { auto s = iceStuff(1300, 5200, 1.3); s.modes = 6; s.split = 0.35; s.tail = 0.45; const double r = R.range(28, 60); layS(ST_CHARGE, M.solids(D, [this, r](double t) { return 2 + r * std::pow(clampd(t / tr, 0, 1), 2.3); }, s, Z), amt(-7, -2), GATHER); }
        // shards: small clear pieces, short, never a bell
        if (kind == 4 || ch(0.45)) { auto s = iceStuff(1900, 6400, 4.2); s.modes = 5; s.split = 0.75; s.splitMax = 8; s.splitGap = 0.02; s.tick = 0.1; const double r = kind == 4 ? 20 : 8; layS(kind == 4 ? ST_BODY : ST_TAIL, M.solids(D, [this, r, kind](double t) { return 0.5 + r * (kind == 4 ? env(t) : roleEnv(AFTER, t)); }, s, Z), kind == 4 ? -2 : amt(-10, -5), kind == 4 ? FOLLOW : AFTER); }
        // the cold itself: slow air, dark on top
        layS(ST_BODY, M.wind(D, [this](double t) { return 0.15 + 0.85 * env(t); }, R.range(420, 760), kind == 2 ? 0.9 : R.range(0.2, 0.7), kind == 2 ? 6500 : 5000, Z), kind == 2 ? -1 : amt(-12, -7), FOLLOW);
        // the moment it is let go: a sheet gives way
        if (shape != 7) { auto s = iceStuff(lo * 0.8, 3800, 1.0); s.split = 0.95; s.splitMax = 22; s.splitGap = 0.007; layS(ST_CAST, M.solids(D, [this](double t) { return 26 * roleEnv(LETGO, t); }, s, Z), amt(-4, 0), LETGO); }
        if (ch(0.35)) rush(amt(-15, -10), 420, 1500, 0.7, 0.03);
        if (kind == 5 || ch(0.18)) { const double r0 = R.range(9, 17); layS(ST_BODY, M.grind(D, [this, r0](double t) { return r0 * (0.6 + 0.9 * env(t)); }, R.range(120, 210) * K, 14, 1.2, Z), kind == 5 ? -3 : amt(-12, -8), FOLLOW, 0, 0.3); }                   // deep ice under load
        { auto s = iceStuff(700, 4200, 1.4); layS(ST_TAIL, M.solids(D, [this](double t) { return 0.6 + 8 * roleEnv(AFTER, t); }, s, Z), amt(-9, -4), AFTER); }
        layS(ST_BODY, M.tremor(D, 100 * K, 5, Z), -21 + lerp(-5, 6, W), FOLLOW);
    }


    // =================================================================== TONES: a sung line of energy. Pitch and richness move freely; two sides slightly apart
    using Line = std::function<double(double)>;
    St tone(double len, const Line& f, const Line& rich, double ratio, double spreadCents, double soft)
    {
        const int n = G.N(len); St o((size_t) n); double p[6], m[6], det[6]; Wander w[6]; OnePole a, b; a.setLP(soft, sr); b.setLP(soft, sr);
        for (int k = 0; k < 6; ++k) { p[k] = Z.uni(); m[k] = Z.uni(); det[k] = std::pow(2.0, spreadCents * (k - 2.5) / 2.5 / 1200.0); w[k].init(Z, sr, 0.8 + 0.3 * k); }
        double fq = 100, ix = 1;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr; if ((i & 7) == 0) { fq = clampd(f(t), 12.0, 9000.0); ix = std::max(0.0, rich(t)); } double l = 0, r = 0;
            for (int k = 0; k < 6; ++k) { const double q = fq * det[k] * (1.0 + 0.0016 * w[k].tick()); p[k] += q / sr; m[k] += q * ratio / sr; const double x = std::sin(kTwoPi * p[k] + ix * std::sin(kTwoPi * m[k])), g = k / 5.0; l += x * (1 - 0.8 * g); r += x * (0.2 + 0.8 * g); }
            o.L[(size_t) i] = a.lp(l) * 0.3; o.R[(size_t) i] = b.lp(r) * 0.3;
        }
        return o;
    }
    // an endless fall (dir < 0) or climb: octaves slide past, the ear never finds the end
    St endless(double len, double f, double rate, double centre, double detune = 1.0)
    {
        const int n = G.N(len); St o((size_t) n); double ph[8], sh = Z.uni(); for (double& x : ph) x = Z.uni(); Buf q((size_t) n);
        for (int c = 0; c < 2; ++c) { double s = sh; for (double& x : ph) x = std::fmod(x + 0.37, 1.0); Buf& y = c ? o.R : o.L;
            for (int i = 0; i < n; ++i)
            {
                const double was = std::floor(s); s += rate / sr; const double now = std::floor(s), fr = s - now;
                if (now > was) { const double t0 = ph[7]; for (int k = 7; k > 0; --k) ph[k] = ph[k - 1]; ph[0] = t0; }
                else if (now < was) { const double t0 = ph[0]; for (int k = 0; k < 7; ++k) ph[k] = ph[k + 1]; ph[7] = t0; }
                double v = 0; for (int k = 0; k < 8; ++k) { const double oct = k + fr, fk = f * std::pow(2.0, oct - 2) * (c ? detune : 1.0); ph[k] += fk / sr; const double d = std::log2(fk / centre) / 1.5; v += std::sin(kTwoPi * ph[k]) * std::exp(-d * d) * smooth01(std::min(oct, 8.0 - oct)); }
                y[(size_t) i] = v * 0.4;
            } }
        return o;
    }
    static St pulse(St a, const Line& hz, double depth, double sr) { double p = 0.25; for (size_t i = 0; i < a.size(); ++i) { p += hz((double) i / sr) / sr; const double g = 1 - depth * (0.5 + 0.5 * std::cos(kTwoPi * p)); a.L[i] *= g; a.R[i] *= g; } return a; }
    double go(double t) const { return clampd(t / std::max(0.05, tr), 0, 1); }                   // 0..1 while it gathers
    double off(double t) const { return clampd((t - tr) / std::max(0.05, D - tr), 0, 1); }        // 0..1 after it is let go
    std::vector<Gen::Mode> plate(double f, double tau, int n, double bend) { std::vector<Gen::Mode> m; double x = f; for (int k = 0; k < n; ++k) { m.push_back({ x, tau / (1 + 0.35 * k), 1.0 / (1 + 0.45 * k) }); x *= R.range(1.22, 1.62) * bend; } return m; }

    // =================================================================== EARTH: mass. Broad, dull, heavy noise that rolls, drags and heaves (as in the first build). No tones, no chimes, no single stones
    // a moving mass: wide noise around fc that shudders unevenly, like something huge being dragged
    St mass(double len, const Line& fc, double q, const Line& shudder, double depth)
    {
        const int n = G.N(len); St o((size_t) n); Pink pa, pb; Brown bb; Svf a, b, a2, b2; for (auto* s : { &a, &b }) s->init(sr, 300, q); for (auto* s : { &a2, &b2 }) s->init(sr, 600, 0.6); Matter::Turb tb; tb.init(Z, sr, { { 1.3, 0.5 }, { 3.6, 0.35 } });
        double ph = 0, jit = 1, amp = 1, last = 1, e = 0, slow = 0.5;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr; ph += shudder(t) * jit / sr; if (ph >= 1) { ph -= 1; jit = std::exp(0.38 * Z.gauss()); last = amp; amp = std::exp(0.32 * Z.gauss()); }
            const double hump = lerp(last, amp, smooth01(ph)) * (0.30 + 0.70 * std::pow(std::sin(kPi * ph), 2)), k = (1 - depth) + depth * 1.45 * hump; e += (k - e) * std::min(1.0, 160.0 / sr); slow += (e - slow) * std::min(1.0, 40.0 / sr);
            const double g = e * std::exp(0.75 * tb.tick()), m = bb.tick(Z.bi()) * 0.5; if ((i & 15) == 0) { const double f = clampd(fc(t) * (0.80 + 0.35 * std::min(1.8, slow)), 40, 4000); a.set(f, q); b.set(f * 1.04, q); a2.set(f * 2.4, 0.6); b2.set(f * 2.4, 0.6); }
            o.L[(size_t) i] = std::tanh(a2.lpf(a.lpf(pa.tick(Z.bi()) * 1.3 + m * 0.55)) * g * 2.0); o.R[(size_t) i] = std::tanh(b2.lpf(b.lpf(pb.tick(Z.bi()) * 1.3 + m * 0.55)) * g * 2.0);
        }
        return o;
    }
    void earth()
    {
        const int kind = R.irange(0, 5); const double k0 = std::sqrt(K);
        layS(ST_BODY, M.tremor(D, R.range(85, 135) * K, R.range(2.5, 6), Z), (kind == 2 ? -3 : -9) + lerp(-3, 4, W), FOLLOW, 0, 0.2);
        const double h = R.range(11, 19);
        switch (kind)
        {
            case 0: { const double fc = R.range(330, 560) * k0; layS(ST_BODY, mass(D, [=](double t) { return fc * (0.55 + 0.6 * env(t)); }, 0.7, c(h * 0.7), 0.6), 1, FOLLOW, 0, 0.7); break; }                                                 // a slope lets go and rolls
            case 1: { const double fc = R.range(300, 520) * k0; layS(ST_BODY, mass(D, [=](double t) { return fc * (0.8 + 0.4 * env(t)); }, 1.7, c(h), 0.92), 1, FOLLOW, 0, 0.4); break; }                                                          // a slab is dragged
            case 2: { layS(ST_BODY, mass(D, c(190 * k0), 0.8, c(R.range(3.5, 6)), 0.85), 1, FOLLOW, 0, 0.3); break; }                                                                                                                              // deep quake, slow heaves
            case 3: { const double hz = R.range(0.8, 1.6); St a = mass(D, [=](double t) { return 900 + 900 * env(t) * (0.6 + 0.4 * std::sin(kTwoPi * hz * t)); }, 0.6, c(4), 0.25); layS(ST_BODY, a, -1, FOLLOW, 0, 1.0); break; }                  // sand pours like a wave
            case 4: { const double r = R.range(1.5, 2.6); layS(ST_BODY, mass(D, [=](double t) { return (170 + 420 * std::pow(t / D, 1.2)) * k0; }, 1.4, [=](double t) { return h * 0.5 * std::pow(r, 2 * t / D); }, 0.88), 1, FOLLOW, 0, 0.3); break; } // a wall pushes up through the ground
            default: { layS(ST_BODY, mass(D, [=](double t) { return (650 * env(t) + 180) * k0; }, 0.7, c(h * 1.5), 0.75), 0, FOLLOW, 0, 0.8); layS(ST_BODY, mass(D, c(150 * k0), 0.9, c(h * 0.35), 0.8), -1, FOLLOW, 0, 0.3); }                 // the ground opens: two masses at two speeds
        }
        // it is made: the ground starts to shake, harder and harder
        layS(ST_CHARGE, mass(D, [=](double t) { return (130 + 330 * go(t) * go(t)) * k0; }, 1.1, [=](double t) { return 4 + h * go(t); }, 0.85), amt(-4, -1), GATHER, 0, 0.4);
        // it is let go: a wide dull push of air and soil
        if (shape != 7) layS(ST_CAST, mass(D, [=](double t) { return (180 + 620 * std::exp(-std::max(0.0, t - tr) / 0.25)) * k0; }, 0.7, c(h * 1.2), 0.45), amt(-2, 1), LETGO, 0, 0.6);
        layS(ST_TAIL, mass(D, c(240 * k0), 0.8, [=](double t) { return h * (1 - 0.65 * off(t)); }, 0.95), amt(-7, -4), AFTER, 0, 0.6);     // it settles, slower and slower
        lowSwell(-14, 85);
    }

    // =================================================================== DARK: filth and dread. Low clashing saws, distortion, everything sinks and closes. No bells, no clean tones, nothing climbs
    St chant(int voices, double f, int mood, double depth) // mood 0 low monks, 1 moaning crowd, 2 lament
    {
        St o((size_t) G.N(D)); static const double iv[3][6] = { { 0, -12, 1, 7, -11.9, 0.15 }, { 0, 1, 6, 7.3, -5, 13 }, { 0, 3, 7, 8, 12, 1 } };
        for (int k = 0; k < voices; ++k)
        {
            Matter::Throat h; h.size = R.range(0.98, 1.3) * (mood == 0 ? 1.12 : 1.0); h.jitter = R.range(0.008, 0.03); h.sub = mood == 0 ? R.range(0.3, 0.9) : R.range(0.0, 0.25); h.air = R.range(0.02, 0.10); h.vib = mood == 2 ? 0.35 : 0.12; h.v0 = R.irange(1, 2); h.v1 = mood == 0 ? 1 : R.irange(0, 1); h.v2 = 2;
            const double f1 = f * std::pow(2.0, (iv[mood][k % 6] + 0.12 * R.bi()) / 12.0), g0 = mood == 0 ? 0.0 : R.range(-4, 2.0), g1 = mood == 0 ? R.range(-0.6, 0.2) : R.range(-7, -1), dl = R.uni() * 0.16 * D, pn = voices > 1 ? -0.8 + 1.6 * k / (voices - 1) : 0.0, lv = R.range(0.6, 1.0);
            Buf v = M.throat(D, [this, f1, g0, g1](double t) { const double u = t / D; return f1 * std::pow(2.0, (g0 * std::exp(-u * 7) + g1 * smooth01((u - 0.35) / 0.65)) / 12.0); }, h, Z); for (size_t i = 0; i < v.size(); ++i) v[i] *= smooth01(((double) i / sr - dl) / (0.18 * D)) * lv;
            o = addS(std::move(o), wide(v, pn, depth, 0.3, 2600), 1.0);
        }
        return o;
    }
    Buf wail(double len, double f, double size, double pain)
    {
        Matter::Throat h; h.size = size; h.jitter = 0.012 + 0.03 * pain; h.scream = 0.25 + 0.6 * pain; h.air = 0.06; h.vib = R.range(0.3, 0.8); h.v0 = R.irange(0, 1); h.v1 = ch(0.5) ? 0 : 3; h.v2 = R.irange(1, 2); const double up = R.range(2, 7), dn = R.range(4, 14), top = R.range(0.2, 0.45);
        Buf v = M.throat(len, [len, f, up, dn, top](double t) { const double u = t / len; return f * std::pow(2.0, (u < top ? -up * (1 - smooth01(u / top)) : -dn * std::pow((u - top) / (1 - top), 1.6)) / 12.0); }, h, Z);
        for (size_t i = 0; i < v.size(); ++i) { const double u = (double) i / (double) v.size(); v[i] *= std::pow(std::sin(kPi * std::pow(u, 0.7)), 1.2); } return v;
    }
    // a pack of rough strings: each follows its own line; semis = where they stand, slack = how much they crawl
    St pack(double len, const Line& f, std::vector<double> semis, const Line& cut, double res, double grit, double slack, double bow)
    {
        const int n = G.N(len), v = (int) semis.size(); St o((size_t) n); std::vector<double> p((size_t) v), dt((size_t) v), pn((size_t) v), mul((size_t) v); std::vector<Wander> w((size_t) v), b((size_t) v); for (int k = 0; k < v; ++k) { const size_t j = (size_t) k; p[j] = Z.uni(); w[j].init(Z, sr, 0.5 + 0.9 * Z.uni()); b[j].init(Z, sr, bow * Z.range(0.7, 1.4)); pn[j] = v > 1 ? (double) k / (v - 1) : 0.5; }
        Svf l1, l2, r1, r2, hl, hr; l1.init(sr, 300, res); r1.init(sr, 300, res); l2.init(sr, 300, 0.6); r2.init(sr, 300, 0.6); hl.init(sr, 62, 0.6); hr.init(sr, 62, 0.6); const double nrm = 1.0 / std::sqrt((double) v);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr; if ((i & 15) == 0) { const double q = f(t); for (int k = 0; k < v; ++k) { const size_t j = (size_t) k; dt[j] = q * std::pow(2.0, semis[j] / 12.0) / sr; } const double fc = clampd(cut(t) * tint, 50, 5200); l1.set(fc, res); r1.set(fc * 1.03, res); l2.set(fc * 1.7, 0.6); r2.set(fc * 1.7, 0.6); }
            double l = 0, r = 0; for (int k = 0; k < v; ++k) { const size_t j = (size_t) k; const double d = dt[j] * (1.0 + slack * 0.0578 * w[j].tick()); p[j] += d; if (p[j] >= 1) p[j] -= 1; double x = 2 * p[j] - 1; if (p[j] < d) { const double u = p[j] / d; x -= u + u - u * u - 1; } else if (p[j] > 1 - d) { const double u = (p[j] - 1) / d; x -= u * u + u + u + 1; } x *= 0.75 + 0.45 * b[j].tick(); l += x * (1 - 0.8 * pn[j]); r += x * (0.2 + 0.8 * pn[j]); }
            const double dr = 1 + 5 * grit; l = std::tanh(l1.lpf(l * nrm) * dr) / std::sqrt(dr); r = std::tanh(r1.lpf(r * nrm) * dr) / std::sqrt(dr); o.L[(size_t) i] = hl.hpf(l2.lpf(l)); o.R[(size_t) i] = hr.hpf(r2.lpf(r));
        }
        return o;
    }
    // rough shaking of the loudness, the thing that makes screams and growls unpleasant
    St harsh(St a, double hz, double depth) { Wander w; w.init(Z, sr, 3); double p = 0; for (size_t i = 0; i < a.size(); ++i) { p += hz * (1 + 0.35 * w.tick()) / sr; const double g = 1 - depth * (0.5 + 0.5 * std::sin(kTwoPi * p)); a.L[i] *= g; a.R[i] *= g; } return a; }
    St murk(double lp, double rate) { Buf b = G.swirl(D, 0.004, 0.03, rate, 0.7, lp, Z); G.lowpass(b, lp * 1.5); return wide(b, 0, 0.3, 0.08, lp); }   // thick black air
    // every partial moved by the same number of hertz: harmony breaks, nothing in nature sounds like that
    St shifted(St a, const Line& hz)
    {
        static const double A[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 }, B[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
        double ph0 = Z.uni(); for (int c = 0; c < 2; ++c)
        {
            Buf& x = c ? a.R : a.L; double xa[4][2] {}, ya[4][2] {}, xb[4][2] {}, yb[4][2] {}, dl = 0, ph = ph0 + 0.07 * c, h = 0;
            for (size_t i = 0; i < x.size(); ++i)
            {
                if ((i & 31) == 0) h = hz((double) i / sr); double u = x[i], v = x[i];
                for (int k = 0; k < 4; ++k) { const double y = A[k] * A[k] * (u + ya[k][1]) - xa[k][1]; xa[k][1] = xa[k][0]; xa[k][0] = u; ya[k][1] = ya[k][0]; ya[k][0] = y; u = y; const double z = B[k] * B[k] * (v + yb[k][1]) - xb[k][1]; xb[k][1] = xb[k][0]; xb[k][0] = v; yb[k][1] = yb[k][0]; yb[k][0] = z; v = z; }
                ph += h / sr; x[i] = dl * std::cos(kTwoPi * ph) + v * std::sin(kTwoPi * ph); dl = u;
            }
        }
        return a;
    }
    // a mouth without a throat: the sound is squeezed through moving vowels, like a vocoder
    St mouth(St a, double size, double speed)
    {
        const Gen::Vowel V[4] = { Gen::vowel(2), Gen::vowel(1), Gen::vowel(0), Gen::vowel(1) }; Wander w; w.init(Z, sr, speed); Svf f[2][3]; for (auto& c : f) for (auto& x : c) x.init(sr, 400, 5); static const double lv[3] = { 1.0, 0.75, 0.22 };
        for (size_t i = 0; i < a.size(); ++i)
        {
            const double u = clampd(1.5 + 1.7 * w.tick(), 0, 2.999); const int k = (int) u; const double q = u - k;
            if ((i & 15) == 0) for (int j = 0; j < 3; ++j) { const double fc = lerp(V[k].f[j], V[k + 1].f[j], q) / size; f[0][j].set(fc, 5 + j); f[1][j].set(fc * 1.02, 5 + j); }
            double l = 0.12 * a.L[i], r = 0.12 * a.R[i]; for (int j = 0; j < 3; ++j) { l += f[0][j].bpf(a.L[i]) * lv[j]; r += f[1][j].bpf(a.R[i]) * lv[j]; } a.L[i] = l; a.R[i] = r;
        }
        return a;
    }
    // roughness: the loudness trembles 30 to 150 times a second and never evenly. This is what a scream has and a song has not
    St terror(St a, const Line& hz, double depth) { Wander w, v; w.init(Z, sr, 7); v.init(Z, sr, 45); double p = 0, h = 60; for (size_t i = 0; i < a.size(); ++i) { if ((i & 31) == 0) h = hz((double) i / sr); p += h * (1 + 0.45 * w.tick()) / sr; const double g = 1 - depth * clampd(0.5 + 0.42 * std::sin(kTwoPi * p) + 0.35 * v.tick(), 0, 1); a.L[i] *= g; a.R[i] *= g; } return a; }
    // a low bowl ground into dust and thrown around the temple
    St temple(double f, double lp)
    {
        Buf src = G.modal(3.0, plate(f, 2.6, 12, 0.94), 30, Z, 12); G.lowpass(src, lp); G.lowpass(src, lp * 1.4); St o((size_t) G.N(D)); const int n = 6 + (int) (D * 16);
        for (int k = 0; k < n; ++k)
        {
            const double ln = Z.range(0.18, 0.6), at = Z.uni() * std::max(0.01, D - ln), sp = Z.chance(0.5) ? 1.0 : Z.chance(0.5) ? 0.5 : 0.944, dir = Z.chance(0.5) ? 1 : -1; double l, r; Matter::pan(0.95 * Z.bi(), l, r); const size_t m = (size_t) G.N(ln), s0 = (size_t) (at * sr); double pos = Z.uni() * std::max(1.0, (double) src.size() - m - 4) + (dir < 0 ? (double) m : 0.0);
            for (size_t i = 0; i < m && s0 + i < o.size(); ++i) { const size_t j = (size_t) clampd(pos, 0, (double) src.size() - 2); const double fr = clampd(pos - (double) j, 0, 1), v = (src[j] * (1 - fr) + src[j + 1] * fr) * std::pow(std::sin(kPi * (double) i / (double) m), 2); o.L[s0 + i] += v * l; o.R[s0 + i] += v * r; pos += sp * dir; }
        }
        return o;
    }
    // a sick heart: two swells, a wrong pause, two swells
    double heart(double t, double rate, double lop) const { const double u = t * rate - std::floor(t * rate); auto b = [](double x, double w) { return std::exp(-x * x / (w * w)); }; return 0.10 + 0.9 * std::max(b(u - 0.22, 0.10), 0.7 * b(u - 0.22 - lop, 0.09)); }
    void gatherDark(double f)
    {
        switch (R.irange(0, 7))
        {
            case 5: layS(ST_CHARGE, mouth(pack(D, [=](double t) { return f * 2 * std::pow(2.0, -2.0 * go(t) / 12); }, { 0, 1, 6, 7.1 }, [=](double t) { return 500 + 2200 * go(t); }, 0.8, 1.0, 0.4, 12), 1.25, 3.5), amt(-3, 0), GATHER); break;     // the formula is spoken, by no one
            case 6: { St a = shifted(murk(1300, R.range(0.5, 1.2)), [=](double t) { return 90 - 260 * go(t); }); layS(ST_CHARGE, a, amt(-3, 0), GATHER); break; }                                                                                    // everything rushes inwards
            case 7: { St a = pack(D, c(f * 1.5), { 0, 1, 12 }, [=](double t) { return 150 + 900 * go(t); }, 1.2, 0.9, 0.3, 6); const double h0 = R.range(1.6, 2.4), lp = R.range(0.26, 0.34); for (size_t i = 0; i < a.size(); ++i) { const double t = (double) i / sr, e = heart(t, h0 * (1 + 0.5 * t / D), lp); a.L[i] *= e; a.R[i] *= e; } layS(ST_CHARGE, a, amt(-2, 1), GATHER); break; } // it wakes up and starts to beat
            case 0: layS(ST_CHARGE, pack(D, [=](double t) { return f * 2 * std::pow(2.0, -3.0 * go(t) / 12); }, { 0, 1, 6, 6.4 }, [=](double t) { return 110 + 900 * std::pow(go(t), 2.5); }, 1.4, 0.8, 0.3, 9), amt(-3, 0), GATHER); break;   // a throat of strings opens while sinking
            case 1: { St a = murk(850, R.range(0.4, 0.9)); layS(ST_CHARGE, a, amt(-3, 0), GATHER); break; }                                                                                                                                       // black air is sucked in
            case 2: { const double h = R.range(20, 34); layS(ST_CHARGE, harsh(pack(D, c(f), { 0, 0.3, 1, 12.2 }, [=](double t) { return 160 + 1000 * go(t) * go(t); }, 1.0, 1.0, 0.2, 6), h, 0.9), amt(-3, 0), GATHER); break; }                 // it starts to rattle
            case 3: { St a = pack(D, [=](double t) { return f * 2 * std::pow(2.0, 7.0 * t / D / 12); }, { 0, 1, 2, 3, 6 }, [=](double t) { return 200 + 1300 * std::exp(-t / (0.3 * D)); }, 0.9, 0.6, 0.6, 7); reverseS(a); layS(ST_CHARGE, a, amt(-3, 0), GATHER); break; } // backwards, falling
            default: { St a = pack(D, [=](double t) { return f * 3; }, { -5, -3.6, -2, -0.7, 0.9, 2.2, 4, 5.1 }, [=](double t) { return 220 + 900 * go(t); }, 0.7, 0.35, 1.8 , 11); layS(ST_CHARGE, a, amt(-4, -1), GATHER); }                      // a swarm of strings crawling over each other
        }
    }
    void releaseDark(double f)
    {
        if (shape == 7) return;
        const double ex = R.range(0.14, 0.4);
        switch (R.irange(0, 4))
        {
            case 3: layS(ST_CAST, shifted(pack(D, c(f * 2), { 0, 1, 6 }, [=](double t) { return 200 + 1700 * std::exp(-std::max(0.0, t - tr) / 0.25); }, 1.0, 1.0, 0.2, 9), [=](double t) { return 130 * std::exp(-std::max(0.0, t - tr) / ex) - 70; }), amt(-1, 1), LETGO); break;    // it is torn off its pitch
            case 4: for (int k = 0; k < 3; ++k) layS(ST_CAST, pack(D, [=](double t) { return f * (1 << k) * (0.8 + 0.9 * std::exp(-std::max(0.0, t - tr + 0.02) / ex)); }, { 0, 1 }, [=](double t) { return (160 + 1100 * std::exp(-std::max(0.0, t - tr) / 0.3)) * (1 + 0.4 * k); }, 1.0, 1.0, 0.2, 9), -1 - 2.5 * k, LETGO, 0, 0.8 * (k - 1)); break; // one blow in three octaves
            case 0: layS(ST_CAST, pack(D, [=](double t) { return f * (0.75 + 2.6 * std::exp(-std::max(0.0, t - tr + 0.02) / ex)); }, { 0, 0.5, 1, 6 }, [=](double t) { return 170 + 1500 * std::exp(-std::max(0.0, t - tr) / (ex * 1.2)); }, 1.2, 1.0, 0.2, 12), amt(-1, 1), LETGO); break;    // it plunges
            case 1: layS(ST_CAST, harsh(pack(D, [=](double t) { return f * std::pow(2.0, -4.0 * off(t) / 12); }, { 0, 0.2, 1, 12, 13.1 }, [=](double t) { return 130 + 1700 * std::exp(-std::max(0.0, t - tr) / 0.3); }, 1.6, 1.0, 0.15, 8), 38, 0.5), amt(-1, 1), LETGO); break;           // a black horn, choking
            default: { Buf w = G.whoosh(D, 700, 110, 0.8, clampd(tr / D, 0.05, 0.9), 0.0, Z); G.lowpass(w, 900); lay(ST_CAST, w, amt(-2, 1), LETGO, 0.8); layS(ST_CAST, pack(D, [=](double t) { return f * 1.5 * std::pow(2.0, -9.0 * off(t) / 12); }, { 0, 1, 1.4 }, c(420), 0.8, 0.9, 0.3, 9), amt(-3, 0), LETGO); }   // a heavy cloak drops
        }
    }
    // the blackest shelf: slower, lower, stranger. Each of these is built its own way and shares almost nothing with the others
    St breathing(double size, double rate, double lp) // something huge breathes in the dark: in is thin, out is wide
    {
        St a = mass(D, [=](double t) { const double u = rate * t - std::floor(rate * t); return (u < 0.45 ? 420 + 700 * u : 330) * (lp / 700); }, 0.7, c(23), 0.35); a = mouth(a, size, 0.9);
        for (size_t i = 0; i < a.size(); ++i) { const double u = rate * (double) i / sr - std::floor(rate * (double) i / sr), e = u < 0.42 ? 0.55 * std::pow(std::sin(kPi * u / 0.42), 1.5) : u < 0.5 ? 0.0 : std::pow(std::sin(kPi * std::pow((u - 0.5) / 0.5, 0.6)), 1.3); a.L[i] *= 0.04 + e; a.R[i] *= 0.04 + e; } return a;
    }
    St locusts(int n, double f, double lp) // wings: many small rough voices, each with its own path from ear to ear
    {
        St o((size_t) G.N(D)); for (int k = 0; k < n; ++k) { const double q = f * Z.range(0.8, 1.35), sw = Z.range(0.25, 0.9), p0 = Z.uni(), wr = Z.range(5, 13); Wander w; w.init(Z, sr, wr); double ph = 0, y = 0; OnePole a, b; a.setLP(lp, sr); b.setLP(lp, sr);
            for (size_t i = 0; i < o.size(); ++i) { const double t = (double) i / sr, near = std::pow(0.5 + 0.5 * std::sin(kTwoPi * (sw * t + p0)), 3), p = std::sin(kTwoPi * (sw * 0.5 * t + p0)); ph += q * (1 + 0.07 * w.tick() + 0.05 * near * std::cos(kTwoPi * (sw * t + p0))) / sr; ph -= std::floor(ph); y = b.lp(a.lp(std::tanh(3.0 * std::sin(kTwoPi * ph) + 1.5 * std::sin(kTwoPi * 2.0 * ph)))) * (0.12 + near); o.L[i] += y * (1 - 0.85 * std::max(0.0, p)); o.R[i] += y * (1 + 0.85 * std::min(0.0, p)); } }
        return o;
    }
    St closing(double f, double wide0, double lp, double when) // seven lines from far apart crawl into one sick note
    {
        St o((size_t) G.N(D)); for (int k = 0; k < 7; ++k) { const double s0 = (k - 3) * wide0 / 3.0, e0 = (k - 3) * 0.22; o = addS(std::move(o), pack(D, [=](double t) { return f * std::pow(2.0, lerp(s0, e0, smooth01(t / (when * D))) / 12); }, { 0, 0.12 }, [=](double t) { return lp * (0.5 + 0.8 * env(t)); }, 0.7, 0.5, 0.35, 11), 1.0); } return o;
    }
    St implode(double f) // it falls into itself faster and faster; the bottom is almost silence, then a dull bloom
    {
        St a = pack(D, [=](double t) { return t < tr ? f * 5 * std::pow(2.0, -3.6 * std::pow(go(t), 2.6)) : f * 0.8; }, { 0, 1, 6 }, [=](double t) { return t < tr ? 1500 - 1330 * std::pow(go(t), 1.6) : 140 + 520 * std::exp(-(t - tr) / 0.3); }, 1.1, 1.0, 0.4, 9);
        double p = 0; for (size_t i = 0; i < a.size(); ++i) { const double t = (double) i / sr; p += (3 + 24 * std::pow(go(t), 3)) / sr; const double g = t < tr ? 0.45 + 0.55 * std::sin(kTwoPi * p) * std::sin(kTwoPi * p) : 1.0; const double hole = 1 - 0.93 * std::exp(-std::pow((t - tr + 0.05) / 0.07, 2)); const double e = lerp(g, 1.0, smooth01((t - tr + 0.05) / 0.05)) * hole; a.L[i] *= e; a.R[i] *= e; } return a;
    }
    void abyss()
    {
        const double f = R.range(32, 46) * std::sqrt(K); const int kind = R.irange(0, 9); tint = R.range(0.6, 1.1); const int body = ch(0.65) ? AIR : FOLLOW;
        bias = R.range(-15, -8); if (ch(0.5)) gatherDark(f); if (ch(0.5)) releaseDark(f); bias = 0;
        switch (kind)
        {
            case 0: layS(ST_BODY, breathing(R.range(1.5, 2.1), clampd(1.3 / D, 0.45, 1.1), 620), 2, body, 0, 0.3); layS(ST_BODY, pack(D, c(f), { 0, 0.4 }, c(170), 0.8, 0.9, 0.2, 2), -7, FOLLOW, 0, 0.2); break;                                  // it breathes
            case 1: layS(ST_BODY, locusts(tier == SHORT ? 12 : 20, R.range(95, 150), 900), 0, body, 0, 0); layS(ST_BODY, pack(D, c(f), { 0, 1 }, c(220), 0.8, 0.8, 0.2, 3), -4, FOLLOW, 0, 0.2); break;                                                // locusts
            case 2: { St a = closing(f * 4, R.range(9, 16), 900, 0.75); layS(ST_BODY, a, 1, body, 0, 0.3); break; }                                                                                                                                    // the walls close in
            case 3: if (shape == 7) layS(ST_BODY, murk(500, 0.3), 0, FOLLOW, 0, 0.5); else layS(ST_BODY, implode(f), 2, FREE, 0, 0.3); break;                                                                                                          // implosion
            case 4: { St a = pack(D, [=](double t) { return f * 2 * std::pow(2.0, -1.0 * t / D / 12); }, { 0, 1, 6, 11 }, [=](double t) { return 330 - 190 * t / D; }, 0.6, 1.0, 0.5, 5); layS(ST_BODY, addS(std::move(a), M.tremor(D, 260, 3.0, Z), 0.35), 2, body, 0, 0.3); break; } // buried alive: earth over everything, darker with every second
            case 5: { const double q = R.range(6, 8.5); St a = pack(D, [=](double t) { const double u = t / D; return f * q * std::pow(2.0, (3.0 * std::sin(kPi * std::pow(u, 0.7)) - 11 * u * u) / 12); }, { 0, 0.35, 1.1 }, [=](double t) { return 1500 * (0.4 + 0.6 * env(t)); }, 1.0, 0.7, 1.2, 15); a = terror(a, c(R.range(62, 95)), 0.9); Buf m(a.size()); for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5 * (a.L[i] + a.R[i]); layS(ST_BODY, M.scatter(m, 0.5, 160, 1300, Z), 0, body, 0, 0.4); layS(ST_BODY, pack(D, c(f), { 0, 1 }, c(240), 0.8, 0.9, 0.2, 3), -3, FOLLOW, 0, 0.2); break; } // a scream behind ten walls, and it is not human
            case 6: { const double bt = R.range(2.2, 5.5); St a = tone(D, c(f * 1.5), c(1.6), 1.0, 3, 420); a = addS(std::move(a), tone(D, [=](double t) { return f * 1.5 + bt * (1 + t / D); }, c(1.6), 1.0, 3, 420), 1.0); layS(ST_BODY, a, 2, body, 0, 0.2); layS(ST_BODY, murk(380, 0.12), -5, body, 0, 0.8); break; } // nothing: two tones that hate each other
            case 7: { const double r0 = R.range(13, 21); St a = M.grind(D, [=](double t) { return r0 * (1.15 - 0.5 * t / D); }, f * 1.7, 11, 0.9, Z); OnePole x, y; x.setLP(620, sr); y.setLP(620, sr); for (size_t i = 0; i < a.size(); ++i) { a.L[i] = x.lp(a.L[i]); a.R[i] = y.lp(a.R[i]); } layS(ST_BODY, shifted(a, [=](double t) { return -10 - 14 * t / D; }), 2, body, 0, 0.4); break; } // the crypt door
            case 8: { St a = pack(D, [=](double t) { return f * 2 * std::pow(2.0, -7.0 * std::pow(t / D, 1.2) / 12); }, { 0, 1, 6, 7 }, [=](double t) { return 900 * (0.3 + 0.7 * env(t)); }, 0.8, 1.0, 0.3, 18); a = terror(mouth(a, R.range(1.7, 2.3), 1.2), c(R.range(26, 36)), 0.9); layS(ST_BODY, a, 2, body, 0, 0.3); break; }                                                            // an old god says one word
            default: { const double h0 = R.range(0.9, 1.5); St a = murk(700, 0.25); a = addS(std::move(a), pack(D, [=](double t) { return f * 3 * std::pow(2.0, -2.0 * std::floor(t * h0 * 2) / 12); }, { 0, 1, 1.9 }, [=](double t) { const double u = t * h0 * 2 - std::floor(t * h0 * 2); return 160 + 700 * std::pow(std::sin(kPi * u), 1.5); }, 0.9, 0.9, 0.3, 7), 1.0); for (size_t i = 0; i < a.size(); ++i) { const double u = (double) i / sr * h0 * 2, w = std::pow(std::sin(kPi * (u - std::floor(u))), 0.8); a.L[i] *= 0.05 + w; a.R[i] *= 0.05 + w; } layS(ST_BODY, a, 1, body, 0, 0.5); } // steps going down, and down
        }
        if (ch(0.4)) layS(ST_TAIL, murk(420, 0.2), amt(-9, -5), AFTER, 0, 0.8);
        lowSwell(-14, 66); if (power == 0) tint = 1.0;
    }
    void dark()
    {
        if (ch(0.40)) { abyss(); return; }
        // where it lives: deep, middle or a thin nasty register. Always closed on top
        const int reg = R.irange(0, 5); const double f = R.range(39, 56) * std::sqrt(K) * (reg < 3 ? 1.0 : reg < 5 ? 1.5 : 2.2); tint = R.range(0.65, 1.75);
        const int k0 = ch(0.14) ? 8 : R.irange(0, 17), kind = k0;
        const int body = ch(0.6) ? AIR : FOLLOW;
        // sometimes the making is the show, sometimes the release, most often the spell itself
        bias = ch(0.35) ? 0.0 : R.range(-12, -6); gatherDark(f); bias = ch(0.40) ? 0.0 : R.range(-14, -7); releaseDark(f); bias = 0.0;
        switch (kind)
        {
            case 0: layS(ST_BODY, pack(D, [=](double t) { return f * std::pow(2.0, -2.0 * t / D / 12); }, { 0, 1, 12.1, 13, 18 }, [=](double t) { return 130 + 1100 * std::pow(env(t), 1.6); }, 1.5, 1.0, 0.2, 7), 1, FOLLOW, 0, 0.3); break;                                              // doom: one enormous sick chord
            case 1: { const double dn = R.range(7, 14); layS(ST_BODY, pack(D, [=](double t) { return f * 4 * std::pow(2.0, -dn * std::pow(t / D, 1.3) / 12); }, { -3, -1.8, -0.6, 0.5, 1.7, 3, 4.1 }, [=](double t) { return 300 + 900 * env(t); }, 0.7, 0.4, 1.3, 9), 1, FOLLOW, 0, 0.6); break; }   // curse: a cluster slides down the wall
            case 2: { const double h0 = R.range(2.2, 3.4); St a = pulse(pack(D, [=](double t) { return f * 2 * std::pow(2.0, -1.5 * std::fabs(std::sin(kPi * h0 * t)) / 12); }, { 0, 1, 6 }, [=](double t) { return 180 + 1000 * env(t); }, 1.8, 0.9, 0.3, 6), [=](double t) { return h0 * (1 + 0.8 * t / D); }, 1.0, sr); reverseS(a); layS(ST_BODY, a, 1, FOLLOW, 0, 0.8); break; } // drain: swallowed in gulps, backwards
            case 3: { layS(ST_BODY, murk(R.range(600, 950), R.range(0.15, 0.4)), 0, FOLLOW, 0, 0.7); layS(ST_BODY, pack(D, c(f), { 0, 1.1, 6, 11.3 }, [=](double t) { return 140 + 420 * env(t); }, 1.0, 0.8, 0.4, 3), 0, FOLLOW, 0, 0.3); break; }                                                          // the pit
            case 4: { const double h = R.range(24, 42); layS(ST_BODY, harsh(pack(D, [=](double t) { return f * 1.5 * (1 + 0.03 * std::sin(kTwoPi * 1.3 * t)); }, { 0, 0.4, 12.3, 13 }, [=](double t) { return 220 + 1500 * env(t); }, 1.2, 1.0, 0.3, 16), h, 0.95), 0, FOLLOW, 0, 0.4); break; }      // corruption: it rots and rattles
            case 5: { const double hz = R.range(0.45, 0.9); for (int k = 0; k < 2; ++k) layS(ST_BODY, pack(D, [=](double t) { const double u = hz * t + 0.5 * k; return f * 4 * std::pow(2.0, -(u - std::floor(u))); }, { 0, 1, 6 }, [=](double t) { const double u = hz * t + 0.5 * k; return 150 + 900 * std::pow(std::sin(kPi * (u - std::floor(u))), 2); }, 0.8, 0.7, 0.3, 8), 0, FOLLOW, 0, k ? 0.6 : -0.6); break; } // falling and falling
            case 6: { const double tr0 = R.range(9, 14); St a = pack(D, [=](double t) { return f * 5; }, { -7, -5.7, -4.1, -2.8, -1.2, 0.3, 1.4, 2.9, 4.5, 6.1 }, [=](double t) { return 500 + 1300 * env(t); }, 0.6, 0.25, 1.0, tr0); layS(ST_BODY, a, -2, FOLLOW, 0, 0.5); layS(ST_BODY, pack(D, c(f), { 0, 1 }, c(240), 0.8, 0.8, 0.2, 3), -1, FOLLOW, 0, 0.2); break; }            // terror: trembling strings, no key at all
            case 7: { const double h = R.range(5, 8); layS(ST_BODY, pulse(pack(D, [=](double t) { return f * std::pow(2.0, -3.0 * t / D / 12); }, { 0, 0.3, 7, 13 }, [=](double t) { return 160 + 900 * env(t); }, 2.4, 1.0, 0.2, 5), [=](double t) { return h * (1 - 0.55 * t / D); }, 0.9, sr), 1, FOLLOW, 0, 0.8); break; }                                                       // plague: thick beating that slows down
            case 9: layS(ST_BODY, mouth(pack(D, [=](double t) { return f * 1.5 * std::pow(2.0, (std::sin(kTwoPi * 0.6 * t) - 3.0 * t / D) / 12); }, { 0, 1, 6, 12.2 }, [=](double t) { return 700 + 2000 * env(t); }, 0.8, 1.0, 0.4, 12), R.range(1.15, 1.5), R.range(2.0, 4.5)), 1, body, 0, 0.4); break;                                             // possession: strings that try to speak
            case 10: layS(ST_BODY, shifted(temple(f * 2.2, 480), [=](double t) { return -18 - 40 * t / D; }), 1, body, 0, 0.4); layS(ST_BODY, pack(D, c(f), { 0, 1 }, c(260), 0.8, 0.9, 0.2, 3), -4, body, 0, 0.2); break;                                                                                                                 // the evil temple
            case 11: { const double h0 = R.range(34, 60), h1 = R.range(80, 135); layS(ST_BODY, terror(pack(D, [=](double t) { return f * 3 * std::pow(2.0, -4.0 * std::pow(t / D, 1.5) / 12); }, { 0, 1, 2.1, 6 }, [=](double t) { return 260 + 1500 * env(t); }, 1.0, 0.8, 0.8, 14), [=](double t) { return lerp(h0, h1, env(t)); }, 0.95), 1, body, 0, 0.6); break; } // fear itself
            case 12: { const double dn = R.range(3, 8); for (int k = 0; k < 3; ++k) layS(ST_BODY, pack(D, [=](double t) { return f * (1 << k) * std::pow(2.0, -dn * std::pow(t / D, 1.4) / 12); }, { 0, 1 }, [=](double t) { return (180 + 900 * env(t)) * (1 + 0.35 * k); }, 1.0, 0.9, 0.3, 5 + 2 * k), 1 - 2.5 * k, body, 0, 0.9 * (k - 1)); break; }                // three octaves of the same evil
            case 13: { const double hz = R.range(1.3, 2.6), a0 = R.range(3, 7); layS(ST_BODY, pack(D, [=](double t) { const double u = hz * t - std::floor(hz * t); return f * 3 * std::pow(2.0, (u < 0.35 ? a0 * u / 0.35 : a0 - 2.2 * a0 * (u - 0.35) / 0.65 * std::min(1.0, 0.45 + u)) / 12 - 0.5 * t / D); }, { 0, 0.9, 6.1 }, [=](double t) { return 240 + 1300 * env(t); }, 1.1, 0.9, 0.5, 9), 0, body, 0, 0.8); break; } // time is scratched back and forth
            case 14: { St a = pack(D, [=](double t) { return f * 1.5 * std::pow(2.0, -2.0 * t / D / 12); }, { 0, 1, 7, 12.3 }, [=](double t) { return 190 + 1100 * env(t); }, 1.4, 1.0, 0.3, 5); const double h = R.range(1.3, 2.2), lp = R.range(0.25, 0.36); for (size_t i = 0; i < a.size(); ++i) { const double e = heart((double) i / sr, h, lp); a.L[i] *= e; a.R[i] *= e; } layS(ST_BODY, a, 2, body, 0, 0.3); break; }   // the black heart
            case 15: { const double wr = R.range(5, 9); layS(ST_BODY, pack(D, [=](double t) { return f * 4 * std::pow(2.0, (-15.0 * t / D + 1.6 * std::sin(kTwoPi * wr * t * (1 - 0.35 * t / D))) / 12); }, { 0, 1 }, [=](double t) { return 250 + 1200 * env(t); }, 1.5, 0.7, 0.3, 7), 0, body, 0, 0.7); layS(ST_BODY, shifted(murk(1500, 0.8), [=](double t) { return 120 - 300 * t / D; }), -3, body, 0, 0.7); break; }   // leech: strength leaves, wobbling down, with a sucking breath
            case 16: { const double r0 = R.range(1.31, 1.43); layS(ST_BODY, terror(tone(D, [=](double t) { return f * 2 * std::pow(2.0, -3.0 * t / D / 12); }, [this](double t) { return 2.0 + 5.0 * env(t); }, r0 * 0.5, 30, 1300), c(R.range(32, 48)), 0.6), 0, body, 0, 0.9); layS(ST_BODY, murk(800, 0.5), -4, body, 0, 0.9); break; }                                             // forbidden arcana: energy that went bad
            case 17: { const double h = R.range(8, 15); layS(ST_BODY, mass(D, [=](double t) { return 240 + 500 * env(t); }, 1.3, [=](double t) { return h * (0.6 + 0.6 * env(t)); }, 0.7), 0, body, 0, 0.5); layS(ST_BODY, pack(D, c(f), { 0, 1, 6, 13 }, [=](double t) { return 150 + 800 * env(t); }, 1.3, 1.0, 0.3, 5), 0, body, 0, 0.3); break; }                             // a black gate drags itself open
            default: // the only kind with voices, and they are buried under the magic
                if (ch(0.5)) layS(ST_BODY, chant(4, f * 1.4, 0, 0.45), 0, FOLLOW, 0, 0.3); else { const double ln = std::min(D, 1.8); layS(ST_BODY, wide(wail(ln, R.range(170, 300), 1.25, 0.6), 0, 1.0, 0.55, 1900), -3, FREE, clampd(tr - 0.3 * ln, 0, std::max(0.0, D - ln)), 0, false); }
                layS(ST_BODY, pack(D, c(f), { 0, 1, 6 }, [=](double t) { return 130 + 500 * env(t); }, 1.0, 0.9, 0.3, 5), -1, FOLLOW, 0, 0.3);
        }
        if (kind != 3 && ch(0.45)) layS(ST_BODY, murk(R.range(450, 750), R.range(0.2, 0.6)), amt(-9, -5), FOLLOW, 0, 0.8);
        if (ch(0.5)) layS(ST_TAIL, pack(D, [=](double t) { return f * std::pow(2.0, -5.0 * off(t) / 12); }, { 0, 1 }, [=](double t) { return 330 - 200 * off(t); }, 0.9, 0.9, 0.4, 6), amt(-8, -4), AFTER, 0, 0.4);
        lowSwell(-15 - (reg == 5 ? 6 : 0), 72); if (power == 0) tint = 1.0;
    }

    // =================================================================== NATURE: clean and warm. Wood, flutes, drops of light, things that grow. No leaves, no noise
    Buf wood(double len, double f, double ring) { std::vector<Gen::Mode> m { { f, ring, 1.0 }, { f * 3.93, ring * 0.32, 0.30 }, { f * 9.2, ring * 0.12, 0.10 }, { f * 2.0, ring * 0.5, 0.10 } }; for (auto& x : m) x.amp *= 1.0 - smooth01((x.f - 3500.0) / 4000.0); // never a sharp tick on top
        return G.modal(len, m, 1.6, Z, 2); }
    St flute(double len, const Line& f, double breath)
    {
        const int n = G.N(len); Buf o((size_t) n); double ph = 0, vb = Z.uni(); Wander w; w.init(Z, sr, 3); Svf b; b.init(sr, 800, 7); double fq = 440;
        for (int i = 0; i < n; ++i) { const double t = i / sr; if ((i & 15) == 0) { fq = f(t); b.set(fq * 1.0, 8); } const double v = smooth01((t - 0.15) / 0.4), q = fq * (1 + 0.006 * v * std::sin(kTwoPi * (5.1 * t + vb))); ph += q / sr; const double a = 1 + 0.10 * v * std::sin(kTwoPi * (5.1 * t + vb + 0.2)) + 0.08 * w.tick(); o[(size_t) i] = (std::sin(kTwoPi * ph) + 0.22 * std::sin(kTwoPi * 2 * ph) + 0.11 * std::sin(kTwoPi * 3 * ph)) * a + b.bpf(Z.bi()) * breath; }
        return wide(o, 0, 0.45, 0.25, 5000);
    }
    void ripple(const std::vector<double>& sc, int n, double from, double step, bool up, double ring, double db)
    {
        for (int k = 0; k < n; ++k) { const int j = up ? k : n - 1 - k; const double q = sc[(size_t) j % sc.size()] * std::pow(2.0, (double) (j / (int) sc.size())); layRaw(k * step + from > tr + 0.5 * (D - tr) ? ST_TAIL : ST_CAST, wood(ring * 4, q, ring), db + 1.2 * R.bi(), -0.7 + 1.4 * k / std::max(1, n - 1), 0.45, std::min(from + k * step, 0.86 * D)); }
    }
    void nature()
    {
        static const double pn[4][5] = { { 0, 2, 4, 7, 9 }, { 0, 3, 5, 7, 10 }, { 0, 2, 5, 7, 9 }, { 0, 2, 7, 9, 14 } }; const double f = R.range(210, 330) * std::sqrt(K); const int mode = R.irange(0, 3); std::vector<double> sc; for (double s : pn[mode]) sc.push_back(f * std::pow(2.0, s / 12));
        const int kind = R.irange(0, 6), nn = tier == SHORT ? 4 : tier == MEDIUM ? 7 : 12;
        { Buf p = G.pad(D, { sc[0] * 0.5, sc[0], sc[2], sc[3] }, 7, 3200, 0.08, 0.1, Z); G.sweepLP(p, [this](double t) { return 350 + 2100 * env(t); }, 0.8); lay(ST_BODY, p, kind == 0 ? 0 : amt(-7, -3), FOLLOW, 0.9, 0.4); }   // warm ground under everything
        if (kind == 0) ripple(sc, nn, std::max(0.0, tr - 0.12), R.range(0.05, 0.1), true, 0.35, -6);                                                                                              // bloom
        if (kind == 1) { const int a = R.irange(1, 3), b = R.irange(0, 4); const double f0 = sc[(size_t) a] * 2, f1 = sc[(size_t) b] * (ch(0.5) ? 2 : 4), g0 = R.range(0.05, 0.14); layS(ST_BODY, flute(D, [=](double t) { return f0 * std::pow(f1 / f0, smooth01((t - tr) / g0 + 0.5)); }, 0.12), -1, FOLLOW, 0, 0.4); }  // a flute calls
        if (kind == 2) ripple(sc, nn + 3, 0.02, 0.75 * D / (nn + 3), ch(0.7), 0.22, -5);                                                                                                         // hollow wood
        if (kind == 3) for (int k = 0; k < 4; ++k) { const double q = sc[(size_t) (k + 1)] * (k & 1 ? 2 : 1), up = R.range(5, 14), d = 0.12 * k; layS(ST_BODY, tone(D, [=](double t) { return q * std::pow(2.0, -up * std::pow(1 - smooth01((t / D - d) / 0.5), 1.5) / 12); }, c(0.5), 2.0, 7, 4000), -4 - k, FOLLOW, 0, 0.7 * (k - 1.5)); } // vines growing: four lines reach their notes
        if (kind == 4) { const int n = 5 + (int) (D * 5); for (int k = 0; k < n; ++k) { const double at = 0.88 * D * (k + 0.8 * R.uni()) / n, q = sc[(size_t) R.irange(0, 4)] * 4, ln = 0.16; Buf z((size_t) G.N(ln)); double ph = 0; for (size_t j = 0; j < z.size(); ++j) { const double t = j / sr; ph += q * (1 + 0.35 * smooth01(t / 0.05)) / sr; z[j] = std::sin(kTwoPi * ph) * smooth01(t / 0.004) * std::exp(-t / 0.032) * (0.25 + env(at)); } layRaw(ST_BODY, wide1(z), -7 + 3 * R.bi(), R.bi() * 0.85, 0.6, at); } }                      // clear drops
        if (kind == 5) { Buf s = choir({ sc[0], sc[2], sc[3] }, 2, 1, 0.95, 0.06); lay(ST_BODY, s, -2, FOLLOW, 1.0, 0.3); ripple(sc, 4, std::max(0.0, tr - 0.05), 0.13, true, 0.4, -9); }                                   // spirit of the grove
        if (kind == 6) { for (int k = 0; k < nn; ++k) layRaw(ST_CAST, [&] { Buf b = G.pluck(1.6, sc[(size_t) (k % 5)] * (k >= 5 ? 4 : 2), 0.45, 1.0, Z); G.lowpass(b, 4200); G.lowpass(b, 6000); return b; }(), -8 - 0.3 * k, -0.7 + 1.4 * k / nn, 0.4, std::min(0.85 * D, std::max(0.0, tr - 0.1) + k * 0.075)); }    // strings of light
        // how it is made: always something that wakes up and climbs
        switch (R.irange(0, 3)) { case 0: layS(ST_CHARGE, tone(D, [=](double t) { return sc[0] * std::pow(2.0, 1.0 * smooth01(go(t))); }, [this](double t) { return 0.2 + 0.9 * go(t); }, 1.0, 9, 3200), amt(-6, -3), GATHER); break;
            case 1: { std::vector<Gen::Mode> m; for (double x : sc) m.push_back({ x * 2, 0.25 * D, 1.0 }); Buf b = G.modal(D, m, 6, Z, 4); Gen::reverse(b); lay(ST_CHARGE, b, amt(-6, -3), GATHER, 0.9); break; }
            case 2: { const int n = 3 + (int) (tr * 6); for (int k = 0; k < n; ++k) { const double u = std::pow((double) k / n, 0.65); layRaw(ST_CHARGE, wood(0.8, sc[(size_t) k % 5] * (k >= 5 ? 4 : 2), 0.16), -13 + 6 * u, R.bi() * 0.7, 0.5, u * tr * 0.95); } break; }
            default: layS(ST_CHARGE, flute(D, [=](double t) { return sc[3] * (0.75 + 0.25 * go(t)); }, 0.2), amt(-9, -6), GATHER); }
        if (ch(0.35)) lay(ST_TAIL, G.twinkles(D, c(R.range(5, 14)), 900, 3600, 0.08, 0.35, &sc, Z), amt(-13, -9), AFTER, 1.0);
        lowSwell(-19, 110);
    }
    static Buf wide1(Buf b) { return b; }

    // =================================================================== ULTIMATES: what an ordinary spell never does. Four different events per school
    void signature()
    {
        auto at01 = [this](double u) { return u * D; }; const double hush = std::max(0.3, D - tr);
        switch (school)
        {
            case FIRE:
                if (act == 0) { Matter::Throat h; h.size = 1.75; h.jitter = 0.09; h.sub = 0.9; h.air = 0.5; h.scream = 0.45; h.v0 = 1; h.v1 = 0; h.v2 = 1; const double f = R.range(50, 72); layS(ST_BODY, wide(M.throat(D, [this, f](double t) { return f * (0.55 + 1.0 * env(t)); }, h, Z), 0, 0.35, 0.12, 2600), -1, FOLLOW); layS(ST_BODY, M.flame(D, [this](double t) { return env(t); }, 0.9, 1.4, 1.7, Z), 1, FOLLOW); } // the dragon breathes
                else if (act == 1) { const int n = tier == SHORT ? 3 : tier == MEDIUM ? 5 : 8; for (int k = 0; k < n; ++k) { const double ln = R.range(0.55, 1.0), a = clampd(at01((k + 0.4 * R.uni()) / n), 0, std::max(0.0, D - ln)); St m = M.flame(ln, [ln](double t) { const double u = t / ln; return std::pow(u, 2.4) * smooth01((1 - u) / 0.22) * 1.3; }, R.range(0.6, 1.3), R.range(0.9, 1.6), 1.3, Z); layS(ST_BODY, m, -3 + 4 * (double) k / n, FREE, a, 1.2 * (k & 1 ? 1 : -1), false); } } // meteors come down one after another
                else if (act == 2) { St a = M.flame(D, [this](double t) { return 0.15 + env(t); }, 3.0, 0.5, 0.35, Z); layS(ST_BODY, a, 2, FOLLOW, 0, 0.2); lay3(ST_BODY, M.splinters(D, live(6, 70), 2.0, 1.15, Z), 0, FOLLOW); } // a whole forest burns
                else { St a = M.flame(D, [this](double t) { return 0.3 + env(t); }, 0.8, 1.2, 1.0, Z); double ph = 0; for (size_t i = 0; i < a.size(); ++i) { const double t = (double) i / sr; ph += (1.0 + 6.0 * std::pow(std::min(1.0, t / tr), 2)) / sr; const double x = std::sin(kTwoPi * ph); a.L[i] *= 1 + 0.9 * x; a.R[i] *= 1 - 0.9 * x; } layS(ST_BODY, a, 2, FOLLOW, 0, 0); } // tornado of fire
                break;
            case LIGHTNING:
                if (act == 0) { const int n = tier == SHORT ? 4 : tier == MEDIUM ? 7 : 12; for (int k = 0; k < n; ++k) strike(k + 1, n + 1, k == n - 1 ? 1.0 : R.range(0.1, 0.7), 1.0); layS(ST_BODY, M.thunder(D, 220, Z), -9, FREE); } // storm overhead
                else if (act == 1) { strike(0, 1, 1.0, 6.0); layS(ST_CAST, M.bolt(std::min(1.6, hush + 0.11), 1.0, -0.6, Z), 3, FREE, std::max(0.0, tr - 0.09), 0, false); layS(ST_TAIL, M.thunder(hush, 150, Z), 0, FREE, tr, 0, true); layS(ST_CHARGE, M.arc(D, [this](double t) { return 8 + 220 * std::pow(clampd(t / tr, 0, 1), 3); }, 1.0, 0.5, Z), -1, GATHER); } // wrath of the sky
                else if (act == 2) { const double f = R.range(48, 62); for (int k = 0; k < 3; ++k) layS(ST_BODY, M.arc(D, [this, f, k](double t) { return f * (1 + k * 0.5) * std::pow(2.0, 1.4 * smooth01(t / tr)); }, 1.1, 0.10, Z), -1.5 * k, FOLLOW, 0, k - 1.0); } // reactor winding up
                else { layS(ST_BODY, M.arc(D, live(20, 210), 1.0, 0.9, Z), 1, FOLLOW, 0, 1.4); layS(ST_BODY, M.arc(D, live(12, 160), 0.8, 1.0, Z), 0, FOLLOW, 0, -1.4); for (int k = 0; k < 3; ++k) strike(k, 3, 0.8, 1); } // it jumps from everything to everything
                break;
            case ICE:
                if (act == 0) { auto s = iceStuff(70, 520, 1.3); s.contact = 0.0005; s.split = 0.9; s.splitMax = 20; s.splitGap = 0.016; layS(ST_BODY, M.solids(D, live(1.5, 12), s, Z), 3, FOLLOW, 0, 0.4); layS(ST_BODY, M.grind(D, live(6, 15), 72, 16, 1.3, Z), -2, FOLLOW, 0, 0.3); } // the glacier breaks off
                else if (act == 1) { layS(ST_BODY, M.wind(D, live(0.2, 1.3), 560, 1.1, 6500, Z), 2, FOLLOW, 0, 1.2); auto s = iceStuff(1500, 5200, 2.2); s.modes = 5; layS(ST_BODY, M.solids(D, live(8, 60), s, Z), -3, FOLLOW, 0, -1.0); } // blizzard
                else if (act == 2) { const int n = tier == SHORT ? 4 : tier == MEDIUM ? 7 : 11; for (int k = 0; k < n; ++k) { const double ln = 0.5, a = clampd(at01(0.05 + 0.85 * std::pow((k + 0.2 * R.uni()) / n, 0.8)), 0, std::max(0.0, D - ln)); auto s = iceStuff(R.range(260, 620), 3400, 1.2); s.split = 1.0; s.splitMax = 26; s.splitGap = 0.009; layS(ST_BODY, M.solids(ln, [](double t) { return 34 * smooth01(t / 0.12) * std::exp(-t / 0.16); }, s, Z), -3 + 5.0 * k / n, FREE, a, 1.3, false); } } // spikes shoot up in a row, coming closer
                else { auto s = iceStuff(1700, 6000, 5.0); s.modes = 5; s.split = 0.9; s.splitMax = 16; s.splitGap = 0.022; s.tick = 0.1; layS(ST_CAST, M.solids(hush, [hush](double t) { return 75 * std::exp(-t / (0.35 * hush)); }, s, Z), 1, FREE, tr, 0.5, true); auto d = iceStuff(240, 2400, 1.0); d.split = 1; d.splitMax = 24; layS(ST_CHARGE, M.solids(D, [this](double t) { return 1 + 30 * std::pow(clampd(t / tr, 0, 1), 3); }, d, Z), 0, GATHER); } // frozen solid, then it bursts
                break;
            case EARTH:
            {
                const double k0 = std::sqrt(K);
                if (act == 0) { layS(ST_BODY, mass(D, c(120 * k0), 0.8, [=](double t) { return 2.5 + 4 * go(t); }, 0.9), 3, FOLLOW, 0, 0.2); layS(ST_BODY, mass(D, [=](double t) { return 250 + 700 * env(t); }, 0.7, c(17), 0.7), 1, FOLLOW, 0, 0.9); } // the plates of the world move
                else if (act == 1) { for (int k = 0; k < 3; ++k) { const double hz = 6.0 + 7 * k; layS(ST_BODY, mass(D, [=](double t) { return (140 + 230 * k) * (0.6 + 0.9 * env(t)) * k0; }, 1.0, c(hz), 0.85), 2 - 2 * k, FOLLOW, 0, 0.8 * (k - 1)); } } // the mountain comes down
                else if (act == 2) { const int n = tier == SHORT ? 3 : tier == MEDIUM ? 5 : 7; for (int k = 0; k < n; ++k) { const double ln = std::min(1.1, 1.7 * D / n), a = clampd(at01(0.82 * k / n), 0, std::max(0.0, D - ln)); St m = mass(ln, [=](double t) { return (170 + 420 * std::sin(kPi * t / ln)) * k0; }, 0.8, c(15), 0.6); for (size_t i = 0; i < m.size(); ++i) { const double e = std::pow(std::sin(kPi * std::pow((double) i / (double) m.size(), 0.75)), 1.5); m.L[i] *= e; m.R[i] *= e; } layS(ST_BODY, m, -1 + 4.0 * k / n, FREE, a, k & 1 ? 1.0 : -1.0, false); } } // it heaves again and again, each time closer
                else { layS(ST_BODY, mass(D, [=](double t) { return (150 + 500 * std::pow(t / D, 1.3)) * k0; }, 1.8, [=](double t) { return 4 + 15 * go(t); }, 0.95), 3, FOLLOW, 0, 0.3); layS(ST_BODY, M.tremor(D, 100, 3, Z), 2, FOLLOW, 0, 0.2); } // something buried stands up
                break;
            }
            case DARK:
            {
                const double f = R.range(33, 44);
                const int da = R.irange(0, 9);
                if (da == 7) { layS(ST_BODY, implode(f), 4, FREE, 0, 0.3); layS(ST_BODY, closing(f * 5, 14, 1100, tr / D), 0, FOLLOW, 0, 0.5); break; }                                                                                                       // the star of night collapses
                if (da == 8) { layS(ST_BODY, locusts(tier == SHORT ? 18 : 34, 120, 1100), 2, FOLLOW, 0, 0); layS(ST_BODY, breathing(2.2, clampd(1.6 / D, 0.35, 0.9), 700), 2, AIR, 0, 0.3); layS(ST_BODY, pack(D, c(f), { 0, 1, 6 }, [=](double t) { return 130 + 700 * env(t); }, 1.2, 1.0, 0.2, 4), 1, FOLLOW, 0, 0.2); break; } // the swarm and its master
                if (da == 9) { for (int k = 0; k < 3; ++k) { St a = terror(mouth(pack(D, [=](double t) { return f * (k + 1) * std::pow(2.0, -5.0 * t / D / 12); }, { 0, 1, 6.1 }, [=](double t) { return 300 + 1500 * env(t); }, 0.8, 1.0, 0.3, 12), 1.9 - 0.3 * k, 1.0), c(28 + 9 * k), 0.85); layS(ST_BODY, a, 3 - 2.5 * k, FOLLOW, 0, 0.7 * (k - 1)); } layS(ST_BODY, M.tremor(D, 190, 2.5, Z), -1, FOLLOW, 0, 0.2); break; } // three old gods answer
                if (da == 4) { St a = mouth(pack(D, [=](double t) { return f * 2 * (1 - 0.1 * t / D); }, { 0, 1, 6, 12.1, 13 }, [=](double t) { return 600 + 2600 * env(t); }, 0.8, 1.0, 0.4, 14), 1.45, 3.0); layS(ST_BODY, terror(a, [=](double t) { return 32 + 70 * env(t); }, 0.8), 3, FOLLOW, 0, 0.4); layS(ST_BODY, pack(D, c(f), { 0, 0.3, 1 }, [=](double t) { return 140 + 500 * env(t); }, 1.2, 1.0, 0.2, 4), 2, FOLLOW, 0, 0.2); break; } // the mouth of hell
                if (da == 5) { St a = pack(D, [=](double t) { return f * (1 + 0.25 * go(t)); }, { 0, 0.2, 1, 12, 18 }, [=](double t) { return 150 + 1500 * env(t); }, 1.6, 1.0, 0.2, 5); double p = 0; for (size_t q = 0; q < a.size(); ++q) { const double t = (double) q / sr; p += (1.2 + 2.6 * go(t) * go(t)) / sr; const double e = lerp(heart(p, 1.0, 0.3), 1.0, smooth01((t - tr + 0.06) / 0.12)); a.L[q] *= e; a.R[q] *= e; } layS(ST_BODY, a, 4, FOLLOW, 0, 0.3); layS(ST_BODY, shifted(temple(f * 2.5, 560), c(-35)), 0, FOLLOW, 0, 0.6); break; } // the heart of the dark beats faster, then bursts open
                if (da == 6) { for (int k = 0; k < 4; ++k) { const double d0 = 0.16 * D * k; layS(ST_BODY, shifted(pack(D, [=](double t) { return f * (k & 1 ? 3 : 2) * std::pow(2.0, -8.0 * clampd((t - d0) / (0.5 * D), 0, 1) / 12); }, { 0, 1, 6.3 }, [=](double t) { return 170 + 1500 * smooth01((t - d0) / 0.1) * std::exp(-std::max(0.0, t - d0) / (0.3 * D)); }, 1.1, 1.0, 0.4, 10), [=](double t) { return -60.0 * t / D * (1 + k); }), 2 - k, FOLLOW, 0, 0.8 * (k - 1.5)); } break; } // reality is torn, piece after piece
                if (da == 0) { for (int k = 0; k < 3; ++k) layS(ST_BODY, pack(D, [=](double t) { return f * (1 << k) * std::pow(2.0, -5.0 * off(t) / 12); }, { 0, 0.2, 1, 6 }, [=](double t) { return (140 + 1500 * std::pow(env(t), 1.7)) * (1 + 0.3 * k); }, 1.5, 1.0, 0.2, 6), 3 - 3 * k, FOLLOW, 0, 0.5 * (k - 1)); } // black sun
                else if (da == 1) { const int n = tier == SHORT ? 3 : tier == MEDIUM ? 5 : 8; layS(ST_BODY, chant(5, f * 1.7, 0, 0.5), 1, FOLLOW, 0, 0.2); layS(ST_BODY, pack(D, c(f), { 0, 1, 12 }, [=](double t) { return 130 + 700 * env(t); }, 1.0, 1.0, 0.2, 5), 1, FOLLOW, 0, 0.2); for (int k = 0; k < n; ++k) { const double ln = std::min(D, R.range(0.8, 1.6)), a = clampd(at01(0.9 * std::pow((double) k / n, 0.75)), 0, std::max(0.0, D - ln)); layS(ST_BODY, wide(wail(ln, R.range(160, 340), 1.25, 0.7), R.bi(), 0.9, 0.5, 2000), -9 + 5.0 * k / n, FREE, a, 0, false); } } // legion: the only one with voices
                else if (da == 2) { St a = pack(D, [=](double t) { return f * 5 * std::pow(2.0, -14.0 * std::pow(t / D, 1.4) / 12); }, { -8, -6.3, -4.6, -3.1, -1.4, 0, 1.6, 3.3, 5.2, 7 }, [=](double t) { return 350 + 1700 * env(t); }, 0.7, 0.6, 1.2, 12); layS(ST_BODY, a, 0, FOLLOW, 0, 0.8); layS(ST_BODY, murk(900, 0.25), 0, FOLLOW, 0, 0.6); } // the sky slides into the pit
                else { layS(ST_BODY, harsh(pack(D, [=](double t) { return f * (1 - 0.12 * go(t)); }, { 0, 0.3, 12, 13.1, 18 }, [=](double t) { return 150 + 2000 * std::pow(env(t), 1.5); }, 1.8, 1.0, 0.25, 9), 29, 0.85), 3, FOLLOW, 0, 0.3); layS(ST_CAST, pack(D, [=](double t) { return f * (0.9 + 4.5 * std::exp(-std::max(0.0, t - tr) / 0.5)); }, { 0, 1, 6.2 }, [=](double t) { return 160 + 1700 * std::exp(-std::max(0.0, t - tr) / 0.6); }, 1.2, 1.0, 0.3, 10), 2, LETGO); } // plague god
                break;
            }
            case HOLY:
            {
                const double f = R.range(185, 262); static const double seq[4][3][3] = { { { 0, 7, 16 }, { 5, 9, 17 }, { 7, 14, 19 } }, { { -3, 4, 12 }, { 5, 12, 17 }, { 0, 7, 16 } }, { { 0, 7, 14 }, { 2, 9, 18 }, { 4, 11, 19 } }, { { -5, 2, 11 }, { -3, 4, 12 }, { 0, 7, 16 } } }; // the light changes: three chords, not one
                for (int k = 0; k < 3; ++k) { const double a = k == 0 ? 0.0 : k == 1 ? tr * 0.5 : tr * 0.94, b = k == 0 ? tr * 0.5 : k == 1 ? tr * 0.94 : D; Buf s = choir({ f * std::pow(2.0, seq[act][k][0] / 12), f * std::pow(2.0, seq[act][k][1] / 12), f * std::pow(2.0, seq[act][k][2] / 12), f * 0.5 * std::pow(2.0, seq[act][k][0] / 12) }, 1, 0, 1.0, 0.08); for (size_t i = 0; i < s.size(); ++i) { const double t = (double) i / sr; s[i] *= smooth01((t - a + 0.06) / 0.14) * smooth01((b + 0.12 - t) / 0.2); } layS(ST_BODY, wide(s, 0, 0.8, 0.5, 5000), k == 2 ? 3 : 0, AIR, 0, 0.2); }
                break;
            }
            case ARCANE:
            {
                const double f = R.range(70, 120); const int n = G.N(D); St o((size_t) n); double p[4] = { 0, 0.2, 0.5, 0.7 }; Wander w; w.init(Z, sr, 2); // space bends: a chord dives (or climbs) for octaves, stops, and comes back wide
                static const double iv[4][4] = { { 1, 1.498, 2.01, 3.0 }, { 1, 1.335, 1.78, 2.67 }, { 1, 1.26, 1.587, 2.52 }, { 1, 1.414, 2.0, 2.83 } }; const double oct = act & 1 ? -2.0 : 2.2;
                for (int i = 0; i < n; ++i) { const double t = i / sr, b = t < tr ? std::pow(2.0, oct * (1 - std::pow(t / tr, 1.8)) ) : std::pow(2.0, 0.06 * w.tick()); double l = 0, r = 0; for (int k = 0; k < 4; ++k) { p[k] += f * iv[act][k] * b / sr; const double x = std::sin(kTwoPi * p[k] + (0.6 + 2.2 * env(t)) * std::sin(kTwoPi * p[k] * 0.5)); l += x * (k & 1 ? 0.45 : 1); r += x * (k & 1 ? 1 : 0.45); } o.L[(size_t) i] = l; o.R[(size_t) i] = r; }
                layS(ST_BODY, o, 1, FOLLOW, 0, 0.6); Buf s = tex(T_Portal, 0.8, 1.0, 1.0); lay(ST_BODY, s, -3, FOLLOW, 0.9); break;
            }
            default:
            {
                static const double pn[5] = { 0, 2, 4, 7, 9 }; const double f = R.range(150, 210); std::vector<double> sc; for (double x : pn) sc.push_back(f * std::pow(2.0, x / 12)); const int n = tier == SHORT ? 10 : tier == MEDIUM ? 18 : 30;
                if (act == 0) { for (int k = 0; k < n; ++k) layRaw(ST_BODY, wood(1.6, sc[(size_t) k % 5] * (1 << std::min(3, k * 4 / n)), 0.4), -9 + 5.0 * k / n, k & 1 ? 0.7 : -0.7, 0.5, 0.85 * D * std::pow((double) k / n, 0.7)); } // the world tree: a run that climbs four octaves
                else if (act == 1) { for (int k = 0; k < 3; ++k) { const double q = sc[(size_t) (k * 2)] * (k == 1 ? 4 : 2); layS(ST_BODY, flute(D, [=](double t) { return q * std::pow(2.0, (t < tr * (0.4 + 0.2 * k) ? -5.0 : t < tr ? -3.0 : 0.0) / 12); }, 0.08), 0 - 2 * k, FOLLOW, 0, 0.8 * (k - 1)); } } // three flutes answer each other
                else if (act == 2) layS(ST_BODY, wide(choir({ f, f * 1.5, f * 2, f * 2.52 }, 2, 0, 1.0, 0.05), 0, 0.8, 0.5, 3500), 2, FOLLOW); // spirits of the grove
                else { for (int k = 0; k < 5; ++k) { const double q = sc[(size_t) k] * (k & 1 ? 2 : 1); layS(ST_BODY, tone(D, [=](double t) { return q * std::pow(2.0, -1.5 * std::pow(1 - go(t), 1.5)); }, [this](double t) { return 0.3 + 1.6 * env(t); }, 1.0, 9, 4200), -1 - k, FOLLOW, 0, 0.5 * (k - 2)); } } // everything grows at once and meets in one chord
                break;
            }
        }
    }
    // the giant behind it: the moment of release heard again at half speed, an octave down
    void colossus()
    {
        const double a = std::max(0.0, tr - 0.06), ln = std::min(0.5 * (D - a), 1.4); if (ln < 0.1) return; const size_t s0 = (size_t) (a * sr), n = (size_t) (2 * ln * sr); St o(n); double pl[2] = { 0, 0 };
        for (int c = 0; c < 2; ++c) for (size_t i = 0; i < n; ++i) { const size_t j = s0 + i / 2; if (j + 1 >= stL[0].size()) break; double v = 0; for (int s : { ST_CAST, ST_BODY }) { const Buf& b = c ? stR[(size_t) s] : stL[(size_t) s]; v += (i & 1) ? 0.5 * (b[j] + b[j + 1]) : b[j]; } (c ? o.R : o.L)[i] = v; }
        (void) pl; OnePole l1, l2, r1, r2; for (auto* f : { &l1, &l2, &r1, &r2 }) f->setLP(school == HOLY || school == NATURE ? 1400 : 2600, sr);
        for (size_t i = 0; i < n; ++i) { const double u = (double) i / (double) n, e = smooth01(u / 0.05) * smooth01((1 - u) / 0.6); o.L[i] = l2.lp(l1.lp(o.L[i])) * e; o.R[i] = r2.lp(r1.lp(o.R[i])) * e; }
        layS(ST_BODY, o, school == HOLY || school == NATURE ? -7 : school == LIGHTNING ? -8 : -4, FREE, a, 0, false);
    }

    // a finished little sound placed at its own time (snaps, notes): only levelled, not shaped
    void layRaw(int stem, Buf m, double db, double pan, double width, double at)
    {
        { const size_t f = std::min(m.size() / 3, (size_t) (0.25 * sr)); for (size_t i = 0; i < f; ++i) m[m.size() - 1 - i] *= 0.5 - 0.5 * std::cos(kPi * (double) i / (double) f); } // a ring is never cut off
        if (shape == 7) at = std::fmod(at, std::max(0.1, D - 0.7));
        if (micro > 0) { db += 1.6 * Z.bi(); at = std::max(0.0, at + 0.012 * Z.bi()); }
        const int w = std::max(1, (int) (0.08 * sr)); double acc = 0, best = 1e-14, pk = 1e-9;
        for (size_t i = 0; i < m.size(); ++i) { acc += m[i] * m[i]; if (i >= (size_t) w) acc -= m[i - (size_t) w] * m[i - (size_t) w]; best = std::max(best, acc / w); pk = std::max(pk, std::fabs(m[i])); }
        const double g = dbToGain(db) * 0.2 / std::max(std::sqrt(best), pk * 0.13), dummy = 0; (void) R.irange(97, 331); (void) R.irange(353, 911);
        place(stem, m, g, width, pan, dummy, false, at);
    }

    // =================================================================== finishing: no thumps, clean, glue, level, limit
    SpellSound finish(bool keepLength)
    {
        const size_t n = stL[0].size();
        if (!keepLength) // everything has faded by the planned end
            for (int s = 0; s < NumStems; ++s) for (size_t i = 0; i < n; ++i)
            {
                const double t = (double) i / sr, E = D + 0.25, F = std::max(0.15, 0.2 * D); if (t < E - F) continue;
                const double k = t >= E ? 0.0 : 0.5 + 0.5 * std::cos(kPi * (t - (E - F)) / F); stL[(size_t) s][i] *= k; stR[(size_t) s][i] *= k;
            }
        // the low end may only swell: a sudden jump below 170 Hz is what the ear calls a hit
        for (int s = 0; s < NumStems; ++s)
        {
            Buf& A = stL[(size_t) s]; Buf& B = stR[(size_t) s]; Svf l1, l2, h1, h2; for (auto* f : { &l1, &l2, &h1, &h2 }) f->init(sr, 28, 0.6);
            OnePole a, b; a.setLP(190, sr); b.setLP(190, sr); const double kf = std::exp(-1.0 / (0.03 * sr)), up = std::pow(10.0, 110.0 / 20.0 / sr), dn = 1.0 / (0.25 * sr);
            Buf la(n), lb(n); double top = 1e-9; for (size_t i = 0; i < n; ++i) { A[i] = h1.hpf(A[i]); B[i] = h2.hpf(B[i]); la[i] = a.lp(A[i]); lb[i] = b.lp(B[i]); top = std::max(top, std::max(std::fabs(la[i]), std::fabs(lb[i]))); }
            const double fl = top * 0.05; double slow = fl, fast = 0;
            for (size_t i = 0; i < n && !keepLength; ++i)
            {
                fast = std::max(std::max(std::fabs(la[i]), std::fabs(lb[i])), fast * kf); const double want = std::max(fast, fl);
                slow = want > slow ? std::min(want, slow * up) : slow + (want - slow) * dn; // rises no faster than 110 dB per second
                const double g = std::min(1.0, slow / (fast + 1e-9)); A[i] += la[i] * (g - 1.0); B[i] += lb[i] * (g - 1.0);
            }
        }
        Buf L(n, 0.0), Q(n, 0.0);
        for (int s = 0; s < NumStems; ++s) for (size_t i = 0; i < n; ++i) { L[i] += stL[(size_t) s][i]; Q[i] += stR[(size_t) s][i]; }
        // no single crack or snap may stick out like a blow: it can rise about 6 dB above what surrounds it, not more
        if (!keepLength)
        {
            const double kf = std::exp(-1.0 / (0.025 * sr)), up = std::pow(10.0, 130.0 / 20.0 / sr), dn = 1.0 / (0.20 * sr); double top = 1e-9; for (size_t i = 0; i < n; ++i) top = std::max(top, std::max(std::fabs(L[i]), std::fabs(Q[i])));
            const double fl = top * 0.07; double slow = fl, fast = 0, sm = 1.0; const double ks = 1.0 / (0.0004 * sr);
            for (size_t i = 0; i < n; ++i)
            {
                fast = std::max(std::max(std::fabs(L[i]), std::fabs(Q[i])), fast * kf); const double want = std::max(fast, fl); slow = want > slow ? std::min(want, slow * up) : slow + (want - slow) * dn;
                sm += (std::min(1.0, slow * (school == FIRE || school == ICE || school == LIGHTNING ? 3.2 : school == EARTH ? 2.6 : 1.9) / (fast + 1e-9)) - sm) * std::min(1.0, ks); L[i] *= sm; Q[i] *= sm;
            }
        }
        if (!keepLength && power > 0) { double sm = 0.2; const double k = 1.0 / (0.004 * sr); for (size_t i = 0; i < n; ++i) { const double t = (double) i / sr, q = t < D ? 0.16 + 0.84 * std::pow(env(t), 0.7) : 0.16; sm += (q - sm) * k; L[i] *= sm; Q[i] *= sm; } }
        const double lpF = lerp(20000.0, school == ICE || school == LIGHTNING || school == FIRE ? 10500.0 : 6500.0, clampd((C - 0.45) / 0.55, 0.0, 1.0));
        if (lpF < 19000) { OnePole a, b; a.setLP(lpF, sr); b.setLP(lpF, sr); for (size_t i = 0; i < n; ++i) { L[i] = lerp(L[i], a.lp(L[i]), 0.65); Q[i] = lerp(Q[i], b.lp(Q[i]), 0.65); } }
        // glue: gentle saturation around the loudest part (more when dark)
        const int win = std::max(1, (int) (0.15 * sr)); auto loud = [&]() { double acc = 0, best = 1e-12; for (size_t i = 0; i < n; ++i) { acc += 0.5 * (L[i] * L[i] + Q[i] * Q[i]); if (i >= (size_t) win) { const size_t j = i - (size_t) win; acc -= 0.5 * (L[j] * L[j] + Q[j] * Q[j]); } best = std::max(best, acc / win); } return std::sqrt(best); };
        const double pre = 0.22 / loud(), drv = 1.0 + 1.6 * C;
        for (size_t i = 0; i < n; ++i) { L[i] = std::tanh(L[i] * pre * drv) / drv; Q[i] = std::tanh(Q[i] * pre * drv) / drv; }
        { Svf a, b; a.init(sr, 24, 0.7); b.init(sr, 24, 0.7); for (size_t i = 0; i < n; ++i) { L[i] = a.hpf(L[i]); Q[i] = b.hpf(Q[i]); } }
        double g = dbToGain(-11.5) / loud();
        double pk = 0; for (size_t i = 0; i < n; ++i) pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(Q[i])));
        g = std::min(g, 1.9 / std::max(1e-9, pk)); // at most about 6 dB of limiting, so cracks stay sharp
        for (size_t i = 0; i < n; ++i) { L[i] *= g; Q[i] *= g; }
        limit(L, Q, 0.891);
        SpellSound out; out.sr = sr; const double sg = pre * g;
        size_t last = n;
        if (!keepLength) { double pm = 1e-9; for (size_t i = 0; i < n; ++i) pm = std::max(pm, std::max(std::fabs(L[i]), std::fabs(Q[i]))); const double thr = pm * dbToGain(-54.0); while (last > 1 && std::fabs(L[last - 1]) < thr && std::fabs(Q[last - 1]) < thr) --last; last = std::min(n, last + (size_t) (0.02 * sr)); }
        for (int s = 0; s < NumStems; ++s)
        {
            auto& a = out.sL[(size_t) s]; auto& b = out.sR[(size_t) s]; a.resize(last); b.resize(last);
            for (size_t i = 0; i < last; ++i) { a[i] = (float) (std::tanh(stL[(size_t) s][i] * sg / 0.891) * 0.891); b[i] = (float) (std::tanh(stR[(size_t) s][i] * sg / 0.891) * 0.891); }
        }
        const size_t fo = std::min(last / 4, (size_t) (0.03 * sr)), fi = std::min(last / 4, (size_t) (0.003 * sr)); out.L.resize(last); out.R.resize(last);
        for (size_t i = 0; i < last; ++i)
        {
            double f = 1.0; if (!keepLength) { if (i + fo >= last) f = 0.5 + 0.5 * std::cos(kPi * (double) (i + fo - last) / (double) std::max<size_t>(1, fo)); if (i < fi) f *= (double) i / (double) fi; }
            out.L[i] = (float) (L[i] * f); out.R[i] = (float) (Q[i] * f);
        }
        return out;
    }
    void limit(Buf& L, Buf& Q, double ceil)
    {
        const size_t n = L.size(); const size_t la = (size_t) std::max(1, (int) (0.002 * sr)); std::vector<double> gm(n, 1.0);
        for (size_t i = 0; i < n; ++i) { const double a = std::max(std::fabs(L[i]), std::fabs(Q[i])); if (a > ceil) { const double q = ceil / a; for (size_t k = i >= la ? i - la : 0; k <= i; ++k) gm[k] = std::min(gm[k], q); } }
        double gc = 1.0; const double rel = std::exp(-1.0 / (0.06 * sr)), att = std::exp(-1.0 / (0.0005 * sr));
        for (size_t i = 0; i < n; ++i) { const double t = gm[i]; gc = t < gc ? t + (gc - t) * att : t + (gc - t) * rel; const double g = std::min(gc, t < 1.0 ? std::max(t, gc) : gc); L[i] = clampd(L[i] * g, -ceil, ceil); Q[i] = clampd(Q[i] * g, -ceil, ceil); }
    }
};
} // namespace sb
