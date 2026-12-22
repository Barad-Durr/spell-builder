#pragma once
// Spell Builder: the spell synthesizer. One call makes one finished spell sound (stereo) plus its four phase stems.
// school x power x length x WEIGHT x CHARACTER x seed. Same request = same sound.
// There are no hits in here: a spell gathers, is let go, flies and fades. What it lands on is somebody else's sound.
#include "SpellPhys.h"
#include <array>

namespace sb
{
enum School { FIRE = 0, LIGHTNING, ARCANE, HOLY, ICE, EARTH, DARK, NATURE, NumSchools };
enum Length { SHORT = 0, MEDIUM, LONG, NumLengths };
enum Stem { ST_CHARGE = 0, ST_CAST, ST_BODY, ST_TAIL, NumStems };

struct SpellRequest
{
    int school = FIRE, power = 0, tier = MEDIUM;   // power 0 = spell, 1 = ultimate; tier = length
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
    explicit SpellRenderer(double samplerate = 48000) : sr(samplerate), G(samplerate), P(samplerate) {}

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

    static const char* schoolName(int s) { static const char* n[] = { "Fire", "Lightning", "Arcane", "Holy", "Ice", "Earth", "Necromancy", "Nature" }; return n[std::max(0, std::min(7, s))]; }
    static const char* tierName(int t) { static const char* n[] = { "Short", "Medium", "Long" }; return n[std::max(0, std::min(2, t))]; }
    static const char* powerName(int p) { return p > 0 ? "Ultimate" : "Spell"; }

private:
    double sr; Gen G; Phys P;
    Rng R { 1 };                  // the recipe: which layers, which notes, which shape
    Rng Z { 1 };                  // the grain of the noise: different in every close variation
    int school = 0, power = 0, tier = 1, micro = 0; double W = 0.5, C = 0.4, U = 0.0, K = 1.0, D = 2.0, tr = 0.4;
    int shape = 0; double side = 1.0, wph = 0.0, wn = 3.0, wdir = 1.0;
    std::array<Buf, NumStems> stL, stR;

    // ------------------------------------------------------------------ setup
    void setup(const SpellRequest& q)
    {
        school = std::max(0, std::min(7, q.school)); power = q.power > 0 ? 1 : 0; tier = std::max(0, std::min(2, q.tier)); micro = std::max(0, q.micro);
        W = clampd(q.weight, 0.0, 1.0); C = clampd(q.character, 0.0, 1.0); U = power;
        const uint64_t base = q.seed * 1000003ull + (uint64_t) (school * 131 + power * 17 + tier * 3 + 7);
        R.seedWith(base); Z.seedWith(base * 31ull + (uint64_t) micro * 7919ull + 5ull); P.T.seedWith(base ^ 0x51ED27ull);
        const double lo[3] = { 0.55, 1.5, 3.4 }, hi[3] = { 1.3, 3.0, 6.6 };
        D = R.range(lo[tier], hi[tier]) * (power ? 1.15 : 1.0);
        K = lerp(1.22, 0.80, W) * R.range(0.90, 1.12);
        if (micro > 0) { D *= 1.0 + 0.055 * Z.bi(); K *= std::pow(2.0, 0.65 * Z.bi() / 12.0); }
        shape = 0; side = R.chance(0.5) ? 1.0 : -1.0; wph = R.uni(); wn = (double) R.irange(2, 4); wdir = R.chance(0.5) ? 1.0 : 0.0;
    }
    void alloc(double seconds) { const size_t n = (size_t) std::lround(seconds * sr); for (int s = 0; s < NumStems; ++s) { stL[(size_t) s].assign(n, 0.0); stR[(size_t) s].assign(n, 0.0); } }

    // ------------------------------------------------------------------ the gesture: how the whole spell breathes
    // 0 throw  1 surge  2 bloom  3 waves  4 stream  5 vortex  6 rise  7 endless (for loops)
    void gesture()
    {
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
            case 4: return (t < tr ? smooth01(a) : 0.86 + 0.14 * std::sin(t * 5.1 + wph * 6)) * smooth01((D - t) / (0.3 * D));
            case 5: { const double u = t / D; const double hz = 2.0 + 6.5 * u; return smooth01(u / 0.25) * (0.62 + 0.38 * std::sin(kTwoPi * (hz * t * 0.6 + wph))) * smooth01((D - t) / (0.16 * D)); }
            default: return t < tr ? 0.06 + 0.94 * std::pow(a, 2.0) : std::exp(-b * 3.2) * end;
        }
    }
    double panAt(double t) const
    {
        if (shape == 5 || shape == 7) return 0.55 * std::sin(kTwoPi * (0.35 * t + wph));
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
        if (micro > 0) db += 1.6 * Z.bi();
        for (size_t i = 0; i < m.size(); ++i) m[i] *= roleEnv(role, at + (double) i / sr);
        // level by loudness (loudest 80 ms), but a spiky layer is never allowed to be all spike
        const int w = std::max(1, (int) (0.08 * sr)); double acc = 0, best = 1e-14, pk = 1e-9;
        for (size_t i = 0; i < m.size(); ++i) { acc += m[i] * m[i]; if (i >= (size_t) w) acc -= m[i - (size_t) w] * m[i - (size_t) w]; best = std::max(best, acc / w); pk = std::max(pk, std::fabs(m[i])); }
        if (pk < 1e-7) return;
        const double g = dbToGain(db) * 0.2 / std::max(std::sqrt(best), pk * 0.13);
        ApDelay a1, a2; a1.init(R.irange(97, 331), 0.6); a2.init(R.irange(353, 911), 0.55);
        Buf& L = stL[(size_t) stem]; Buf& Q = stR[(size_t) stem]; const long s0 = std::lround(at * sr);
        for (size_t i = 0; i < m.size(); ++i)
        {
            const double d = a2.tick(a1.tick(m[i])); const long k = s0 + (long) i; if (k < 0 || (size_t) k >= L.size()) continue;
            const double th = (clampd(panAt((double) k / sr) * panScale, -1, 1) + 1.0) * 0.25 * kPi, v = m[i] * g, x = d * g * width * 0.75;
            L[(size_t) k] += v * std::cos(th) * 1.41421356 * (1 - 0.25 * width) + x; Q[(size_t) k] += v * std::sin(th) * 1.41421356 * (1 - 0.25 * width) - x;
        }
    }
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
        ApDelay d[6]; const int ln[6] = { 1009, 1567, 2203, 2887, 3469, 4513 }; for (int k = 0; k < 6; ++k) d[k].init((int) (ln[k] * sr / 48000.0), 0.68);
        OnePole f; f.setLP(lp, sr); std::vector<double> cb((size_t) (0.083 * sr), 0.0); size_t w = 0;
        for (auto& v : b) { double x = v + cb[w] * 0.55; for (auto& q : d) x = q.tick(x); x = f.lp(x); cb[w] = x; w = (w + 1) % cb.size(); v = x; }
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
        if (C > 0.6) { const double r0 = R.range(44, 62); lay(ST_BODY, G.pad(D, { r0, r0 * 1.0595, r0 * 1.414 }, 18, 260, 0.1, 0.1, Z), -20 + 14 * (C - 0.6) / 0.4, FOLLOW, 0.6, 0.3); }
    }

    // =================================================================== FIRE: burning wood, torn flame, embers
    void fire()
    {
        const int kind = R.irange(0, 3); // 0 torch swing, 1 bonfire flare, 2 inferno, 3 embers
        // few, big, dry pops say "wood"; a slow deep flapping roar says "flame"; hiss alone says "gas", so it stays far behind
        const double pr = (kind == 3 ? 20 : kind == 1 ? 15 : 10) * (1 + 0.4 * U);
        lay(ST_BODY, P.pops(D, live(pr * 0.4, pr * 1.3), 900, 7000, Z), kind == 3 ? 2 : amt(-1, 1), AIR, 0.7, 0.6);
        lay(ST_BODY, tex(T_FireRoar, R.range(1.0, 1.4), 1.0, R.range(0.9, 1.4), 90), kind == 3 ? -8 : (kind == 2 ? -1 : amt(-5, -3)), FOLLOW, 0.5);
        lay(ST_BODY, P.flame(D, [this](double t) { return 0.25 + 0.9 * env(t); }, R.range(3.2, 7.5), R.range(0.4, 0.8), Z), kind == 0 ? -2 : amt(-11, -6), FOLLOW, 0.4);
        lay(ST_BODY, tex(T_Flame, R.range(0.9, 1.3), 1.1, 1.0, 120), amt(-13, -7), FOLLOW, 0.6);
        lay(ST_BODY, tex(T_FireCrackle, R.range(0.85, 1.25), 1.15, 1.2, 400), kind == 3 || kind == 1 ? -4 : amt(-13, -8), AIR, 0.8, 0.6);
        lay(ST_CHARGE, P.pops(D, [this](double t) { return 4 + 34 * std::pow(clampd(t / tr, 0, 1), 2.0); }, 1100, 8000, Z), amt(-9, -4), GATHER, 0.8);
        if (kind != 3) lay(ST_CAST, tex(T_FireRoar, R.range(1.4, 2.2), 1.0, 2.0, 180), amt(-13, -8), LETGO, 0.4);
        if (ch(0.6)) lay(ST_CAST, P.pops(D, [this](double t) { return 70 * roleEnv(LETGO, t); }, 1000, 7500, Z), amt(-6, -1), LETGO, 0.9);
        if (ch(0.4)) rush(amt(-13, -8), 340, 1100, 0.9, 0.05);
        if (ch(0.25)) lay(ST_TAIL, tex(T_Sizzle, 1.0, 1.0, 1.0, 2500), amt(-19, -13), AFTER, 0.9);
        if (ch(0.15)) lay(ST_BODY, tex(T_Lava, 1.6, 1.2, 1.0, 120), amt(-13, -9), FOLLOW, 0.4);
        if (ch(0.10 + 0.3 * U)) { const double f = R.range(38, 60) * K; lay(ST_BODY, P.throat(D, [this, f](double t) { return f * (0.7 + 0.6 * env(t)); }, 1, 0, 1.25, 1.0, 1.1, Z), amt(-11, -7), FOLLOW, 0.4); }
        lay(ST_TAIL, P.pops(D, [this](double t) { return 20 * roleEnv(AFTER, t) + 2; }, 1200, 8000, Z), amt(-6, -2), AFTER, 0.9);
        lowSwell(kind == 3 ? -18 : -14, 120);
        if (U > 0) lay(ST_BODY, tex(T_FireRoar, 0.95, 1.1, 0.9, 80, 1500), -6, FOLLOW, 0.6);
    }

    // =================================================================== LIGHTNING: arcs, snaps, static. No lasers
    void lightning()
    {
        const int kind = R.irange(0, 3); // 0 angry arc, 1 chain of snaps, 2 tesla buzz, 3 static storm
        const double f = R.range(105, 200) * std::sqrt(K), chaos = kind == 2 ? R.range(0.22, 0.34) : R.range(0.28, 0.48), up = R.range(0.8, 2.2);
        lay(ST_BODY, P.arc(D, [this, f, up](double t) { return f * (0.7 + up * 0.5 * env(t)); }, chaos, kind == 3 ? 0.45 : 0.2, R.range(0.6, 1.0), Z), kind == 1 ? -2 : 1, FOLLOW, 0.3);
        lay(ST_BODY, P.arc(D, c(f * R.range(0.55, 0.8)), 0.9, 0.45, 1.0, Z), kind == 3 ? -1 : amt(-7, -4), AIR, 0.7, -1.0); // the wild one: strikes, dies, strikes again
        lay(ST_BODY, P.arc(D, live(f * 0.35, f * 0.65), 0.28, 0.2, 0.8, Z), amt(-7, -3), FOLLOW, 0.3);
        if (kind == 3 || ch(0.35)) lay(ST_BODY, P.arc(D, c(f * R.range(1.5, 2.2)), 0.7, 0.5, 1.0, Z), amt(-10, -5), AIR, 0.9, 0.8);
        lay(ST_BODY, tex(T_Spark, R.range(1.0, 1.4), 1.1, 1.2, 1800), amt(-15, -10), AIR, 0.9, 0.6);
        const double f2 = f * 0.5; lay(ST_CHARGE, P.arc(D, [this, f2](double t) { return f2 * (0.5 + 3.5 * std::pow(clampd(t / tr, 0, 1), 1.6)); }, 0.6, 0.45, 1.0, Z), amt(-9, -4), GATHER, 0.6);
        // the discharge itself: snaps around the moment the spell is let go
        const int ns = shape == 7 ? 0 : (kind == 1 ? R.irange(4, 8) : R.irange(1, 3)) + (int) (U * R.irange(2, 5)) + (tier == LONG ? 2 : 0);
        for (int k = 0; k < ns; ++k)
        {
            const double u = R.uni(), v = R.uni(), ln = R.range(0.14, 0.42) * (k == 0 ? 1.3 : 1.0), dbv = R.range(-7, 0);
            double at = k == 0 ? tr - 0.004 : (kind == 1 ? lerp(tr * 0.6, D * 0.86, (k + 0.6 * u) / ns) : tr + (D * 0.75 - tr) * u * u + 0.03 * v); at = clampd(at, 0.0, std::max(0.0, D - ln));
            Buf s = P.snap(ln, R.range(0.75, 1.0), Z); const double e = 0.4 + 0.6 * env(at + 0.02); for (auto& x : s) x *= e;
            layRaw(k == 0 ? ST_CAST : (at > tr + 0.4 * (D - tr) ? ST_TAIL : ST_BODY), s, (k == 0 ? 3.0 : dbv), R.bi() * 0.7, 0.35, at);
        }
        if (kind == 2 || ch(0.2)) lay(ST_BODY, P.hum(D, (ch(0.5) ? 50 : 60) * R.range(1.0, 2.0), R.range(0.5, 1.0), Z), amt(-16, -10), FOLLOW, 0.4);
        if (ch(0.2)) lay(ST_BODY, tex(T_Short, 1.1, 1.0, 1.0, 1500), amt(-16, -11), AIR, 0.9);
        if (ch(0.25)) lay(ST_TAIL, tex(T_Tesla, 1.2, 1.0, 1.0, 1500), amt(-15, -10), AFTER, 0.9);
        lay(ST_TAIL, P.arc(D, c(R.range(30, 60)), 0.6, 0.6, 1.0, Z), amt(-10, -5), AFTER, 0.9);
        if (ch(0.2 + 0.6 * U)) lay(ST_TAIL, tex(T_Thunder, 0.9, 1.1, 1.0, 0, 1200), amt(-8, -3) + 2 * U, AFTER, 0.7, 0.4);
        lowSwell(-19, 110);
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

    // =================================================================== ICE: cracking, freezing, frost and dry cold air. No glass, no bells
    void ice()
    {
        const int kind = R.irange(0, 3); // 0 freezing over, 1 cracking sheet, 2 frost breath, 3 crushed ice
        lay(ST_BODY, tex(T_IceCrack, ch(0.5) ? R.range(0.5, 0.75) : R.range(0.9, 1.35), 1.1, R.range(1.0, 1.8), 180), kind == 1 ? 1 : amt(-5, -1), FOLLOW, 0.7, 0.7);
        lay(ST_BODY, tex(T_Bones, R.range(1.1, 1.5), 1.1, R.range(1.0, 1.7), 350), kind == 2 ? -6 : amt(-4, 0), FOLLOW, 0.7, 0.8);   // the crunch
        lay(ST_BODY, tex(T_Chains, R.range(0.75, 1.0), 0.9, 1.5, 1800), kind == 2 ? -4 : amt(-6, -2), FOLLOW, 0.8);                    // the crisp edge of frost
        if (ch(0.7)) lay(ST_BODY, tex(T_Concrete, R.range(1.1, 1.5), 1.1, 1.3, 220), amt(-7, -2), FOLLOW, 0.6);
        if (kind == 1 || ch(0.5)) lay(ST_BODY, P.iceRun(D, live(3, kind == 1 ? 34 : 18), R.range(0.8, 1.3) / K, Z), kind == 1 ? -3 : amt(-11, -7), AIR, 0.7, 0.7);
        if (kind == 3 || ch(0.35)) lay(ST_BODY, tex(T_Snow, R.range(1.0, 1.5), 1.15, R.range(1.2, 2.2), 500), kind == 3 ? -3 : amt(-14, -9), FOLLOW, 0.6);
        // frost creeping: thousands of dry ticks, faster and faster
        const double fr = R.range(180, 520); lay(ST_CHARGE, G.grains(D, [this, fr](double t) { return 12 + fr * std::pow(clampd(t / tr, 0, 1), 2.2); }, 2600, 10500, 0.0003, 0.0014, 0.9, 1.4, Z), amt(-7, -2), GATHER, 0.9);
        lay(ST_BODY, G.grains(D, live(60, 700), 2200, 11000, 0.0003, 0.0016, 0.9, 1.3, Z), kind == 0 ? -1 : amt(-11, -5), FOLLOW, 0.9);
        // cold air
        { Buf w = tex(T_ColdWind, R.range(2.0, 3.4), 1.0, 0.8, 500); lay(ST_BODY, w, kind == 2 ? -10 : amt(-24, -17), FOLLOW, 0.8); }
        if (kind == 2 || ch(0.6)) { Buf h = tex(T_Sizzle, 1.15, 0.7, 0.8, 3200); lay(ST_BODY, h, kind == 2 ? -4 : amt(-16, -11), AIR, 0.9); }
        lay(ST_CAST, tex(T_IceCrack, R.range(1.0, 1.5), 1.3, 2.0), amt(-3, 1), LETGO, 0.8);
        if (ch(0.5)) lay(ST_CAST, tex(T_Bones, 1.25, 1.0, 1.4, 600), amt(-9, -4), LETGO, 0.7);
        if (ch(0.4)) rush(amt(-17, -11), 1400, 5200, 0.7, 0.7);
        if (ch(0.25 + 0.45 * U)) lay(ST_BODY, tex(T_IceCrack, 0.5, 1.1, 0.8, 120), amt(-11, -6), FOLLOW, 0.5);                      // the deep sheet groans
        lay(ST_TAIL, P.iceRun(D, [this](double t) { return 1 + 14 * roleEnv(AFTER, t); }, 0.8, Z), amt(-10, -5), AFTER, 0.9);
        if (ch(0.4)) lay(ST_TAIL, G.grains(D, c(90), 3500, 11000, 0.0003, 0.001, 0.9, 1.4, Z), amt(-14, -9), AFTER, 1.0);
        lowSwell(-20, 120);
        if (U > 0) { lay(ST_BODY, tex(T_IceCrack, 0.7, 1.1, 1.0, 160), -5, FOLLOW, 0.7); lay(ST_BODY, tex(T_ColdWind, 2.0, 1.2, 0.8, 400), -16, FOLLOW, 0.8); }
    }

    // =================================================================== EARTH: stone moving on stone
    void earth()
    {
        const int kind = R.irange(0, 3); // 0 landslide, 1 grinding slab, 2 deep quake, 3 sand and grit
        lay(ST_BODY, tex(T_Quake, R.range(1.3, 2.0), 1.0, 1.2), (kind == 2 ? 0 : -6) + lerp(-3, 3, W), FOLLOW, 0.4, 0.3);
        lay(ST_BODY, tex(T_Gravel, R.range(0.6, 1.0), 1.1, R.range(1.0, 1.7)), kind == 3 ? 0 : -3, FOLLOW, 0.8, 0.7);
        if (kind == 0 || ch(0.45)) lay(ST_BODY, tex(T_Slide, R.range(0.8, 1.3), 1.1, 1.2), kind == 0 ? 0 : amt(-8, -4), FOLLOW, 0.7);
        if (kind == 1 || ch(0.4)) { Buf s = tex(T_Scrape, R.range(0.45, 0.85), 1.1, 1.0); G.tremolo(s, R.range(7, 18), 0.6, Z); lay(ST_BODY, s, kind == 1 ? 0 : amt(-8, -4), FOLLOW, 0.5); }
        if (ch(0.45)) lay(ST_BODY, tex(T_Concrete, R.range(0.5, 0.9), 1.2, 1.3), amt(-8, -3), FOLLOW, 0.7);
        lay(ST_CHARGE, G.grains(D, [this](double t) { return 6 + 130 * std::pow(clampd(t / tr, 0, 1), 2); }, 500, 4200, 0.002, 0.009, 2, 1.6, Z, 3.0), amt(-9, -5), GATHER, 0.9);
        rush(amt(-5, -1), 120, 620, 0.8, 0.04);
        lay(ST_CAST, tex(T_Gravel, 0.8, 1.3, 1.8), amt(-5, -1), LETGO, 0.9);
        lay(ST_TAIL, G.grains(D, [this](double t) { return 3 + 60 * roleEnv(AFTER, t); }, 600, 5200, 0.002, 0.012, 2.5, 1.6, Z, 2.0), amt(-10, -6), AFTER, 0.9);
        if (kind == 3 || ch(0.25)) { Buf s = G.rumble(D, 6500, 6, 0.4, Z); G.highpass(s, 900); lay(ST_BODY, s, kind == 3 ? -8 : amt(-18, -12), AIR, 0.9); }
        if (ch(0.15 + 0.35 * U)) { const double f = R.range(28, 42) * K; lay(ST_BODY, P.throat(D, [f](double) { return f; }, 1, 2, 1.6, 1.0, 0.8, Z), amt(-9, -5), FOLLOW, 0.4); }
        lowSwell(-7, 85);
    }

    // =================================================================== DARK: whispers, throats, things that should stay asleep
    void dark()
    {
        const int kind = R.irange(0, 4); // 0 whispering crowd, 1 beast, 2 ghosts, 3 dying breath, 4 the grave opens
        const double rf = R.range(41, 58) * K, back = kind == 0 ? -6.0 : 0.0;
        if (kind == 0 || ch(0.7)) { const int n = kind == 0 ? 3 : 1 + R.irange(0, 1); for (int k = 0; k < n; ++k) { const double sz = R.range(0.95, 1.45), rt = R.range(4.2, 7.5); Buf w = P.whisper(D, rt, sz, Z); if (k > 0 ? ch(0.5) : ch(0.25)) Gen::reverse(w); if (k > 0 && ch(0.6)) w = smear(w, true, 6000); lay(k == 1 ? ST_CHARGE : ST_BODY, w, (kind == 0 ? 3 : 0) - 1.5 * k, kind == 0 || k != 1 ? AIR : (shape == 7 ? AIR : GATHER), 0.7, k == 0 ? 1.0 : (k == 1 ? -2.2 : 2.2)); } }
        if (kind == 1 || kind == 4 || ch(0.35)) { const double f = R.range(33, 62) * K, sz = R.range(1.15, 1.6) * std::sqrt(1 / K); const int v0 = R.irange(0, 2); lay(ST_BODY, P.throat(D, [this, f](double t) { return f * (0.65 + 0.75 * env(t)); }, v0, (v0 + 1) % 3, sz, R.range(0.8, 1.0), R.range(0.4, 1.0), Z), kind == 1 ? 4 : amt(-4, 0) + back, FOLLOW, 0.4); }
        if (kind == 3 || ch(0.3)) { const double f = R.range(75, 125) * K, dn = R.range(0.55, 0.85); lay(ST_BODY, P.throat(D, [this, f, dn](double t) { return f * lerp(1.0, dn, t / D); }, R.irange(0, 2), 2, R.range(1.05, 1.3), R.range(0.3, 0.55), R.range(0.35, 0.8), Z), kind == 3 ? 3 : amt(-5, -1) + back, FOLLOW, 0.5, -1.0); }
        if (kind == 2 || ch(0.3)) { const int n = kind == 2 ? R.irange(2, 3) : 1; for (int k = 0; k < n; ++k) { const double f = R.range(210, 480) * K, fall = R.range(-9, 4); lay(k ? ST_TAIL : ST_BODY, smear(P.ghost(D, f, fall, R.range(0.95, 1.25), Z), ch(0.5), 4200), (kind == 2 ? 0 : -6 + back) - 2.5 * k, k ? AIR : FOLLOW, 0.8, k ? -1.5 : 1.0); } }
        if (kind == 4 || ch(0.25)) lay(ST_BODY, tex(T_Bones, R.range(0.6, 1.0), 1.1, R.range(1.2, 2.4)), kind == 4 ? -1 : amt(-9, -5), FOLLOW, 0.7);
        if (kind == 4 || ch(0.15)) lay(ST_BODY, tex(T_Gore, R.range(0.5, 0.8), 1.0, 1.0), amt(-8, -4), FOLLOW, 0.5);
        if (ch(0.4)) lay(ST_BODY, tex(T_Chains, R.range(0.55, 0.9), 1.0, 1.0), amt(-9, -3), AIR, 0.8);
        // the dark itself: a crawling cluster and a pull of air backwards
        { Buf dr = G.pad(D, { rf, rf * 1.0595, rf * 1.414, rf * 2.12 }, 22, 240 + 260 * R.uni(), 0.05, 0.05, Z); G.tremolo(dr, R.range(1.5, 5), 0.5, Z); lay(ST_BODY, dr, amt(-12, -8), FOLLOW, 0.6, 0.3); }
        if (ch(0.6)) { Buf rv = G.burst(D, 3800, 300, D * 0.3, 0.0, true, Z); Gen::reverse(rv); lay(ST_CHARGE, rv, amt(-12, -7) + back, shape == 7 ? FOLLOW : GATHER, 0.7); }
        if (ch(0.3)) lay(ST_TAIL, tex(T_Breath, 0.8, 0.9, 1.0), amt(-10, -6), AFTER, 0.7);
        if (ch(0.25)) rush(amt(-17, -12), 180, 700, 0.9, 0.05);
        lowSwell(-5, 75);
        if (U > 0) { const double f = R.range(28, 40) * K; lay(ST_BODY, P.throat(D, [this, f](double t) { return f * (0.8 + 0.5 * env(t)); }, 1, 0, 1.6, 1.0, 0.7, Z), 0, FOLLOW, 0.6, -0.6); lay(ST_BODY, G.pad(D, { rf * 0.5, rf * 0.53 }, 14, 200, 0.1, 0.1, Z), -10, FOLLOW, 0.4, 0.2); }
    }

    // =================================================================== NATURE: leaves, wind through trees, warm growth. No creaking wood
    void nature()
    {
        const double f = R.range(300, 470) * std::sqrt(K); const auto sc = scale(f, ch(0.6) ? 8 : R.irange(0, 3)); const int kind = R.irange(0, 3); // 0 leaves, 1 bloom, 2 forest wind, 3 spring water
        { Buf lv = G.grains(D, live(150, 900), 2200, 8500, 0.0007, 0.004, 1.3, 1.8, Z, 4.0); G.tremolo(lv, R.range(4, 8), 0.5, Z); lay(ST_BODY, lv, kind == 0 ? 0 : amt(-7, -3), FOLLOW, 1.0, 0.7); }
        lay(ST_BODY, tex(T_Leaves, R.range(0.85, 1.2), 1.0, R.range(1.0, 1.8)), kind == 0 ? -1 : amt(-8, -4), FOLLOW, 0.9, 0.7);
        { Buf t = tex(T_Trees, R.range(0.9, 1.6), 1.2, 0.8, 250); lay(ST_BODY, t, kind == 2 ? -4 : amt(-17, -11), FOLLOW, 0.8); }
        if (kind == 1 || ch(0.7)) lay(ST_BODY, G.pad(D, { sc[0], sc[2], sc[3] }, 7, R.range(1600, 3800), 0.1, 0.1, Z), kind == 1 ? 0 : amt(-7, -3), FOLLOW, 0.9, 0.4);
        if (kind == 3 || ch(0.15)) lay(ST_BODY, tex(T_Stream, R.range(1.0, 1.4), 1.1, 1.0), kind == 3 ? -3 : amt(-12, -8), AIR, 0.8);
        const int lead = R.irange(0, 5);
        if (lead == 0) { const int n = R.irange(3, 8); const double st = R.range(0.05, 0.14); for (int k = 0; k < n; ++k) layRaw(ST_CAST, G.pluck(1.4, sc[(size_t) R.irange(0, (int) sc.size() - 1)] * 2, 0.55, 1.1, Z), -11 - 0.5 * k, R.bi() * 0.7, 0.3, std::min(D * 0.8, std::max(0.0, tr - 0.04) + k * st)); }
        if (lead == 1) { const double q = sc[(size_t) R.irange(0, 2)] * 2; Buf b = morph({ q, q * 2.0 }, 0.35, 0.5); Buf a = G.whoosh(D, q, q, 9.0, 0.5, 0, Z); Gen::normPeak(b, 0.6); Gen::normPeak(a, 0.8); for (size_t i = 0; i < b.size() && i < a.size(); ++i) b[i] += a[i]; lay(ST_BODY, b, -8, FOLLOW, 0.6); } // breathy pipe
        if (lead == 2 || lead == 3) lay(lead == 2 ? ST_TAIL : ST_BODY, G.twinkles(D, c(R.range(6, 20)), 1000, 4800, 0.08, 0.4, &sc, Z), amt(-11, -7), lead == 2 ? AFTER : AIR, 1.0);
        if (lead == 4) lay(ST_BODY, choir({ sc[0], sc[2] }, 2, 1, 0.9, 0.5), -9, FOLLOW, 0.9);
        lay(ST_CHARGE, G.grains(D, [this](double t) { return 20 + 600 * std::pow(clampd(t / tr, 0, 1), 1.8); }, 2600, 10000, 0.0004, 0.002, 1.2, 1.7, Z, 3.0), amt(-9, -5), GATHER, 1.0);
        lay(ST_CAST, tex(T_Leaves, 1.0, 1.25, 1.8), amt(-9, -4), LETGO, 0.9);
        rush(amt(-14, -8), 450, 1900, 1.0, 0.3);
        if (ch(0.3 + 0.4 * U)) lay(ST_BODY, tex(T_Gravel, R.range(0.45, 0.65), 1.1, 1.4), amt(-13, -8), FOLLOW, 0.7); // roots in soil
        if (ch(0.12)) lay(ST_BODY, tex(T_Swarm, 1.2, 1.0, 1.0), amt(-16, -11), AIR, 0.9);
        lowSwell(-18, 110);
        if (U > 0) { lay(ST_BODY, tex(T_Trees, 0.6, 1.2, 0.8), -9, FOLLOW, 0.8); lay(ST_BODY, G.pad(D, { sc[0] * 0.5, sc[2] * 0.5, sc[0] }, 6, 1300, 0.1, 0.1, Z), -6, FOLLOW, 0.8, 0.3); }
    }

    // a finished little sound placed at its own time (snaps, notes): only levelled, not shaped
    void layRaw(int stem, const Buf& m, double db, double pan, double width, double at)
    {
        if (shape == 7) at = std::fmod(at, std::max(0.1, D - 0.7));
        if (micro > 0) { db += 1.6 * Z.bi(); at = std::max(0.0, at + 0.012 * Z.bi()); }
        const int w = std::max(1, (int) (0.08 * sr)); double acc = 0, best = 1e-14, pk = 1e-9;
        for (size_t i = 0; i < m.size(); ++i) { acc += m[i] * m[i]; if (i >= (size_t) w) acc -= m[i - (size_t) w] * m[i - (size_t) w]; best = std::max(best, acc / w); pk = std::max(pk, std::fabs(m[i])); }
        const double g = dbToGain(db) * 0.2 / std::max(std::sqrt(best), pk * 0.13), th = (clampd(pan, -1, 1) + 1) * 0.25 * kPi; ApDelay a1, a2; a1.init(R.irange(97, 331), 0.6); a2.init(R.irange(353, 911), 0.55);
        Buf& L = stL[(size_t) stem]; Buf& Q = stR[(size_t) stem]; const size_t s0 = (size_t) std::lround(at * sr);
        for (size_t i = 0; i < m.size() && s0 + i < L.size(); ++i) { const double v = m[i] * g, x = a2.tick(a1.tick(m[i])) * g * width * 0.75; L[s0 + i] += v * std::cos(th) * 1.41421356 + x; Q[s0 + i] += v * std::sin(th) * 1.41421356 - x; }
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
                sm += (std::min(1.0, slow * 1.9 / (fast + 1e-9)) - sm) * std::min(1.0, ks); L[i] *= sm; Q[i] *= sm;
            }
        }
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
