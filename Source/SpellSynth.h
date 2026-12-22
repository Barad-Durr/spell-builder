#pragma once
// Spell Builder: the spell synthesizer. One call makes one finished spell sound (stereo) plus its four phase stems.
// school x form x strength (tier) x WEIGHT x CHARACTER x seed. Same request = same sound.
#include "SpellGen.h"
#include <array>

namespace sb
{
enum School { FIRE = 0, LIGHTNING, ARCANE, HOLY, ICE, EARTH, DARK, NATURE, NumSchools };
enum Form { PROJECTILE = 0, INSTANT, NOVA, BEAM, AURA, SUMMON, NumForms };
enum Tier { QUICK = 0, NORMAL, ULTIMATE, NumTiers };
enum Stem { ST_CHARGE = 0, ST_CAST, ST_TRAVEL, ST_IMPACT, NumStems };

struct SpellRequest
{
    int school = FIRE, form = PROJECTILE, tier = NORMAL;
    double weight = 0.5, character = 0.5;
    uint64_t seed = 1;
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
    explicit SpellRenderer(double samplerate = 48000) : sr(samplerate), G(samplerate) {}

    SpellSound render(const SpellRequest& q)
    {
        NoDenormals nd;
        setup(q);
        compose();
        return finish(false);
    }

    // a seamless loop of the sustained part (for BEAM / AURA, or the flight of a PROJECTILE)
    SpellSound renderLoop(const SpellRequest& q, double loopSeconds)
    {
        NoDenormals nd;
        setup(q);
        const double xf = 0.35;
        const double L = loopSeconds + xf;
        alloc(L + 0.1);
        if (form == AURA) sustain(0.0, L, 1, true);
        else if (form == BEAM) sustain(0.0, L, 0, true);
        else travel(0.0, L, 0.0, 0.0, true);
        SpellSound s = finish(true);
        // crossfade the end into the start (equal power) -> seamless
        const int n = (int) std::lround(loopSeconds * sr), x = (int) std::lround(xf * sr);
        if ((int) s.L.size() < n + x) return s;
        SpellSound o; o.sr = sr; o.L.assign(s.L.begin(), s.L.begin() + n); o.R.assign(s.R.begin(), s.R.begin() + n);
        for (int i = 0; i < x; ++i)
        {
            const double u = (double) i / x, a = std::sin(0.5 * kPi * u), b = std::cos(0.5 * kPi * u);
            o.L[(size_t) i] = (float) (s.L[(size_t) i] * a + s.L[(size_t) (n + i)] * b);
            o.R[(size_t) i] = (float) (s.R[(size_t) i] * a + s.R[(size_t) (n + i)] * b);
        }
        return o;
    }

    static const char* schoolName(int s) { static const char* n[] = { "Fire", "Lightning", "Arcane", "Holy", "Ice", "Earth", "Necromancy", "Nature" }; return n[std::max(0, std::min(7, s))]; }
    static const char* formName(int f) { static const char* n[] = { "Projectile", "Instant", "Nova", "Beam", "Aura", "Summon" }; return n[std::max(0, std::min(5, f))]; }
    static const char* tierName(int t) { static const char* n[] = { "Quick", "Normal", "Ultimate" }; return n[std::max(0, std::min(2, t))]; }
    static const char* spellName(int s, int f)
    {
        static const char* n[8][6] = {
            { "Fireball", "Fire Strike", "Fire Nova", "Flame Beam", "Fire Shield", "Fire Elemental" },
            { "Lightning Bolt", "Thunder Strike", "Static Nova", "Storm Beam", "Static Shield", "Storm Spirit" },
            { "Arcane Missile", "Arcane Blast", "Arcane Nova", "Arcane Beam", "Mana Shield", "Familiar" },
            { "Holy Lance", "Smite", "Holy Nova", "Beam of Light", "Divine Shield", "Guardian Angel" },
            { "Frost Bolt", "Ice Spike", "Frost Nova", "Frost Beam", "Ice Armor", "Ice Golem" },
            { "Boulder", "Earth Spike", "Quake", "Sandstorm", "Stone Skin", "Stone Golem" },
            { "Soul Bolt", "Death Strike", "Bone Nova", "Drain Life", "Curse", "Raise Dead" },
            { "Thorn Shot", "Entangle", "Spore Nova", "Life Beam", "Regrowth", "Treant" } };
        return n[std::max(0, std::min(7, s))][std::max(0, std::min(5, f))];
    }

private:
    double sr; Gen G; Rng R { 1 };
    int school = 0, form = 0, tier = 1; double W = 0.5, C = 0.5, S = 0.5, P = 1.0, lowDb = 0.0, D = 2.0;
    std::array<Buf, NumStems> stL, stR;
    double rootA = 220, rootH = 247, rootD = 65, rootN = 440;

    // ------------------------------------------------------------------ setup
    void setup(const SpellRequest& q)
    {
        school = std::max(0, std::min(7, q.school)); form = std::max(0, std::min(5, q.form)); tier = std::max(0, std::min(2, q.tier));
        W = clampd(q.weight, 0.0, 1.0); C = clampd(q.character, 0.0, 1.0);
        R.seedWith(q.seed * 1000003ull + (uint64_t) (school * 131 + form * 17 + tier * 3 + 7));
        const double tierSize[3] = { 0.22, 0.55, 0.95 };
        S = clampd(tierSize[tier] * (0.85 + 0.3 * W), 0.0, 1.0);
        P = lerp(1.18, 0.82, W) * R.range(0.94, 1.06);
        lowDb = lerp(-4.0, 3.0, W);
        const double lo[3] = { 0.5, 1.6, 3.2 }, hi[3] = { 1.3, 3.2, 6.8 }, bLo[3] = { 0.4, 1.5, 3.0 }, bHi[3] = { 1.5, 3.5, 8.0 };
        const double formScale[6] = { 1.0, 0.85, 1.0, 1.2, 1.25, 1.3 };
        D = R.range(lo[tier], hi[tier]) * formScale[form] * lerp(0.9, 1.12, W);
        D = clampd(D, bLo[tier], bHi[tier]);
        rootA = R.range(190.0, 300.0) * P;
        rootH = R.range(196.0, 294.0) * std::sqrt(P);
        rootD = R.range(52.0, 78.0) * P;
        rootN = R.range(330.0, 520.0) * std::sqrt(P);
    }
    void alloc(double seconds)
    {
        const size_t n = (size_t) std::lround((seconds + 2.5) * sr);
        for (int s = 0; s < NumStems; ++s) { stL[(size_t) s].assign(n, 0.0); stR[(size_t) s].assign(n, 0.0); }
    }

    // ------------------------------------------------------------------ placing a mono layer into a stem (pan glides p0 -> p1, width spreads it)
    void put(int stem, double t0, const Buf& m, double gainDb, double p0 = 0.0, double p1 = 0.0, double width = 0.0)
    {
        if (m.empty()) return;
        Buf& L = stL[(size_t) stem]; Buf& Rr = stR[(size_t) stem];
        const double pk = Gen::peak(m);
        if (!(pk > 1e-9)) return;
        const double g = dbToGain(gainDb) / pk;
        const int start = (int) std::lround(t0 * sr);
        // decorrelated copy for width: two diffusers with seed-picked lengths
        Buf d;
        if (width > 0.01)
        {
            ApDelay a1, a2; a1.init(R.irange(97, 331), 0.6); a2.init(R.irange(353, 911), 0.55);
            d.resize(m.size()); for (size_t i = 0; i < m.size(); ++i) d[i] = a2.tick(a1.tick(m[i]));
        }
        const size_t n = m.size();
        for (size_t i = 0; i < n; ++i)
        {
            const long idx = (long) start + (long) i;
            if (idx < 0) continue;
            if ((size_t) idx >= L.size()) break;
            const double u = (double) i / (double) n;
            const double pan = clampd(lerp(p0, p1, u), -1.0, 1.0);
            const double th = (pan + 1.0) * 0.25 * kPi;
            const double v = m[i] * g;
            double l = v * std::cos(th) * 1.41421356, r = v * std::sin(th) * 1.41421356;
            if (width > 0.01) { const double w = d[i] * g * width * 0.75; l = l * (1.0 - 0.25 * width) + w; r = r * (1.0 - 0.25 * width) - w; }
            L[(size_t) idx] += l; Rr[(size_t) idx] += r;
        }
    }
    double rp(double a = 0.5) { return R.bi() * a; } // random pan

    // ------------------------------------------------------------------ the shapes of the six forms
    void compose()
    {
        alloc(D + 1.5);
        switch (form)
        {
            case PROJECTILE:
            {
                const double ch = tier == QUICK ? R.range(0.05, 0.11) : D * R.range(0.13, 0.2);
                const double tr = tier == QUICK ? std::max(0.12, D * 0.28) : D * R.range(0.24, 0.32);
                const double ti = ch + tr;
                const double side = R.chance(0.5) ? 1.0 : -1.0;
                charge(0.0, ch, 0);
                release(ch, S);
                travel(ch, tr, -0.35 * side, 0.45 * side, false);
                impact(ti, S, std::max(0.3, D - ti), 0);
                break;
            }
            case INSTANT:
            {
                const double pre = tier == QUICK ? R.range(0.03, 0.07) : clampd(D * 0.07, 0.06, 0.3);
                charge(0.0, pre, 0);
                impact(pre, std::min(1.0, S * 1.1), std::max(0.3, D - pre), 0);
                break;
            }
            case NOVA:
            {
                const double in = tier == QUICK ? R.range(0.08, 0.16) : D * R.range(0.22, 0.3);
                charge(0.0, in, 1);
                release(in - 0.005, S * 0.8);
                impact(in, std::min(1.0, S * 1.05), std::max(0.3, D - in), 1);
                travel(in, std::max(0.2, (D - in) * 0.55), 0.0, 0.0, false); // the ring rolling outward
                break;
            }
            case BEAM:
            {
                const double st = clampd(D * 0.12, 0.05, 0.6), end = clampd(D * 0.14, 0.08, 0.9);
                const double body = std::max(0.2, D - st - end);
                charge(0.0, st, 0);
                release(st * 0.9, S * 0.7);
                sustain(st * 0.9, body + end * 0.4, 0, false);
                impact(st + body, S * 0.45, end + 0.3, 3);
                break;
            }
            case AURA:
            {
                const double sw = D * R.range(0.25, 0.33), rel = D * 0.22;
                charge(0.0, sw, 3);
                sustain(sw * 0.7, D - sw * 0.7 - rel * 0.2, 1, false);
                impact(sw * 0.92, S * 0.5, D - sw, 4); // the "shield up" moment, soft
                break;
            }
            case SUMMON:
            {
                const double bu = D * R.range(0.38, 0.48);
                charge(0.0, bu, 2);
                release(bu, S);
                impact(bu + D * R.range(0.04, 0.09), std::min(1.0, S * 1.1), std::max(0.4, D * 0.5), 2);
                break;
            }
            default: break;
        }
        characterLayer();
    }

    // ------------------------------------------------------------------ dispatch to the schools
    void charge(double t0, double len, int kind)
    {
        switch (school) { case FIRE: fireCharge(t0, len, kind); break; case LIGHTNING: ltnCharge(t0, len, kind); break; case ARCANE: arcCharge(t0, len, kind); break;
            case HOLY: holyCharge(t0, len, kind); break; case ICE: iceCharge(t0, len, kind); break; case EARTH: earthCharge(t0, len, kind); break;
            case DARK: darkCharge(t0, len, kind); break; default: natCharge(t0, len, kind); break; }
    }
    void release(double t, double s)
    {
        switch (school) { case FIRE: fireRelease(t, s); break; case LIGHTNING: ltnRelease(t, s); break; case ARCANE: arcRelease(t, s); break;
            case HOLY: holyRelease(t, s); break; case ICE: iceRelease(t, s); break; case EARTH: earthRelease(t, s); break;
            case DARK: darkRelease(t, s); break; default: natRelease(t, s); break; }
    }
    void travel(double t0, double len, double p0, double p1, bool loop)
    {
        switch (school) { case FIRE: fireTravel(t0, len, p0, p1, loop); break; case LIGHTNING: ltnTravel(t0, len, p0, p1, loop); break; case ARCANE: arcTravel(t0, len, p0, p1, loop); break;
            case HOLY: holyTravel(t0, len, p0, p1, loop); break; case ICE: iceTravel(t0, len, p0, p1, loop); break; case EARTH: earthTravel(t0, len, p0, p1, loop); break;
            case DARK: darkTravel(t0, len, p0, p1, loop); break; default: natTravel(t0, len, p0, p1, loop); break; }
    }
    void impact(double t, double s, double tail, int kind)
    {
        switch (school) { case FIRE: fireImpact(t, s, tail, kind); break; case LIGHTNING: ltnImpact(t, s, tail, kind); break; case ARCANE: arcImpact(t, s, tail, kind); break;
            case HOLY: holyImpact(t, s, tail, kind); break; case ICE: iceImpact(t, s, tail, kind); break; case EARTH: earthImpact(t, s, tail, kind); break;
            case DARK: darkImpact(t, s, tail, kind); break; default: natImpact(t, s, tail, kind); break; }
    }
    void sustain(double t0, double len, int kind, bool loop)
    {
        switch (school) { case FIRE: fireSustain(t0, len, kind, loop); break; case LIGHTNING: ltnSustain(t0, len, kind, loop); break; case ARCANE: arcSustain(t0, len, kind, loop); break;
            case HOLY: holySustain(t0, len, kind, loop); break; case ICE: iceSustain(t0, len, kind, loop); break; case EARTH: earthSustain(t0, len, kind, loop); break;
            case DARK: darkSustain(t0, len, kind, loop); break; default: natSustain(t0, len, kind, loop); break; }
    }

    // common helpers --------------------------------------------------
    Buf riseShape(Buf b, double curve = 2.0) { const double L = (double) b.size() / sr; G.shape(b, [&](double t) { return envRise(t, L, curve); }); G.fadeEdges(b, 2, 3); return b; }
    Buf asr(Buf b, double att, double rel) { const double L = (double) b.size() / sr; G.shape(b, [&](double t) { return envASR(t, L, att, rel); }); return b; }
    Buf decay(Buf b, double tau, double att = 0.002) { G.shape(b, [&](double t) { return envAD(t, att, tau); }); return b; }
    static std::function<double(double)> constRate(double r) { return [r](double) { return r; }; }
    std::function<double(double)> riseRate(double lo, double hi, double len, double curve = 2.0) const { return [=](double t) { return lo + (hi - lo) * std::pow(clampd(t / len, 0.0, 1.0), curve); }; }
    static std::function<double(double)> fallRate(double hi, double tau, double floor) { return [=](double t) { return floor + hi * std::exp(-t / tau); }; }
    void sub(int stem, double t, double f0, double f1, double dec, double db, double drive = 0.4)
    {
        put(stem, t, G.subDrop(dec * 5.0 + 0.1, f0 * P, f1 * P, std::max(0.02, dec * 0.25), dec, drive + 0.5 * C, R), db + lowDb);
    }
    Buf cluster(const std::vector<double>& ratios, double f, double len, double cents, double cutoff, double att, double rel)
    {
        std::vector<double> fs; for (double r : ratios) fs.push_back(f * r);
        return G.pad(len, fs, cents, cutoff, att, rel, R);
    }

    // =================================================================== FIRE
    void fireCharge(double t0, double L, int kind)
    {
        if (L < 0.2)
        {
            put(ST_CHARGE, t0, G.whoosh(L + 0.05, 300 * P, 1200 * P, 1.0, 0.85, 0.2, R), -8, -0.2, 0.0, 0.2);
            return;
        }
        put(ST_CHARGE, t0, G.whoosh(L, 250 * P, (kind == 3 ? 900 : 1500) * P, 0.9, 0.93, 0.3, R), kind == 3 ? -11 : -8, rp(0.3), 0.0, 0.5);
        put(ST_CHARGE, t0, riseShape(G.rumble(L, 380 * P, 9, 0.5, R), 1.6), -9, 0, 0, 0.4);
        put(ST_CHARGE, t0, G.grains(L, riseRate(3, 45 * (0.5 + S), L), 1200, 5000, 0.002, 0.012, 6, 1.5, R), -15, 0, 0, 0.8);
        if (kind == 2) // summoning a fire elemental: a deep roar gathers
        {
            put(ST_CHARGE, t0, riseShape(G.rumble(L, 160 * P, 4, 0.4, R), 2.2), -6, 0, 0, 0.3);
            put(ST_CHARGE, t0, riseShape(cluster({ 1.0, 1.5 }, 55 * P, L, 14, 450, 0.1, 0.05), 1.5), -13, 0, 0, 0.6);
        }
    }
    void fireRelease(double t, double s)
    {
        put(ST_CAST, t, G.burst(0.35 + 0.35 * s, 2600, 320, 0.07 + 0.12 * s, 0.004, true, R), -4, 0, 0, 0.3);
        put(ST_CAST, t, G.whoosh(0.22 + 0.25 * s, 320 * P, 1700 * P, 1.2, 0.35, 0.2, R), -7, -0.2, 0.2, 0.3);
        sub(ST_CAST, t, 110, 42, 0.12 + 0.2 * s, -7);
        put(ST_CAST, t, G.grains(0.45, fallRate(320, 0.08, 0), 900, 4500, 0.002, 0.008, 6, 1.5, R), -15, 0, 0, 0.7);
    }
    void fireTravel(double t0, double L, double p0, double p1, bool loop)
    {
        Buf roar = G.rumble(L, 950 * P, 12, 0.55, R); G.highpass(roar, 120);
        put(ST_TRAVEL, t0, loop ? roar : asr(roar, std::min(0.08, L * 0.3), L * 0.35), -7, p0, p1, 0.5);
        if (!loop) put(ST_TRAVEL, t0, G.whoosh(L, 360 * P, 950 * P, 0.8, 0.55, 0.15, R), -6, p0, p1, 0.3);
        put(ST_TRAVEL, t0, G.grains(L, constRate(18 + 20 * S), 1000, 5000, 0.002, 0.01, 6, 1.5, R), -16, p0, p1, 0.7);
        if (S > 0.6) put(ST_TRAVEL, t0, loop ? G.rumble(L, 260 * P, 6, 0.4, R) : asr(G.rumble(L, 260 * P, 6, 0.4, R), 0.05, L * 0.4), -9, p0, p1, 0.3);
    }
    void fireImpact(double t, double s, double tail, int kind)
    {
        if (kind == 3) // beam end: the flame chokes off
        {
            put(ST_IMPACT, t, G.burst(0.4, 1800, 250, 0.08, 0.002, true, R), -8, 0, 0, 0.3);
            put(ST_IMPACT, t, G.grains(0.5, fallRate(80, 0.12, 0), 900, 4500, 0.002, 0.008, 6, 1.5, R), -15, 0, 0, 0.8);
            return;
        }
        const double soft = kind == 4 ? 0.55 : 1.0;
        put(ST_IMPACT, t, G.click(2.5, 0.7, R), -7 - (1 - soft) * 12);
        put(ST_IMPACT, t, G.burst(0.6 + 1.2 * s, 7000 * soft, 250, (0.1 + 0.35 * s) * soft, 0.001, true, R), -2 - (1 - soft) * 8, 0, 0, kind == 1 ? 1.0 : 0.35);
        put(ST_IMPACT, t, G.burst(0.8 + 1.2 * s, 1100, 140, 0.25 + 0.5 * s, 0.003, true, R, 1.1), -6, 0, 0, 0.3);
        sub(ST_IMPACT, t, 90, 32, 0.18 + 0.45 * s, -3 - (1 - soft) * 10, 0.6);
        put(ST_IMPACT, t + 0.01, G.grains(tail, fallRate(120 * (0.5 + s), 0.25 + tail * 0.25, 2), 1000, 6000, 0.002, 0.01, 6, 1.4, R), -12, 0, 0, 0.9);
        put(ST_IMPACT, t, decay(G.rumble(tail, 520 * P, 7, 0.6, R), tail * 0.32, 0.04), -10, 0, 0, 0.7);
        Buf siz = G.burst(tail * 0.7, 11000, 6000, tail * 0.22, 0.03, false, R); G.highpass(siz, 4000);
        put(ST_IMPACT, t + 0.02, siz, -22, 0, 0, 0.9);
        if (kind == 1) // nova: the fire ring rushes out to both sides
        {
            put(ST_IMPACT, t, G.whoosh(0.5 + 0.4 * s, 2200 * P, 300 * P, 0.9, 0.15, 0.3, R), -6, -0.1, -0.9, 0.5);
            put(ST_IMPACT, t, G.whoosh(0.5 + 0.4 * s, 2000 * P, 280 * P, 0.9, 0.17, 0.3, R), -6, 0.1, 0.9, 0.5);
        }
        if (kind == 2) // the elemental arrives: a growl made of fire
        {
            put(ST_IMPACT, t + 0.05, G.voice(0.9 + 0.8 * s, [&](double tt) { return 75.0 * P * (1.0 - 0.15 * tt); }, 1, 0, 0.7, 0.6, 5, 30, R), -9, 0, 0, 0.4);
            sub(ST_IMPACT, t, 70, 26, 0.6 + 0.4 * s, -3, 0.8);
        }
        if (s > 0.75) // ultimate: a second blast, then a darker ethereal tail
        {
            const double t2 = t + R.range(0.12, 0.25);
            put(ST_IMPACT, t2, G.burst(0.9, 4000, 200, 0.25, 0.002, true, R), -6, rp(), 0, 0.6);
            sub(ST_IMPACT, t2, 70, 28, 0.5, -6, 0.6);
            Buf eth = G.pad(tail, { 55 * P, 82.4 * P, 110 * P * 1.0595 }, 12, 600, 0.3, tail * 0.7, R);
            G.tremolo(eth, 5.0, 0.35, R);
            put(ST_IMPACT, t + 0.1, eth, -14, 0, 0, 0.8);
        }
    }
    void fireSustain(double t0, double L, int kind, bool loop)
    {
        const double att = loop ? 0.0 : std::min(0.15, L * 0.2), rel = loop ? 0.0 : std::min(0.4, L * 0.25);
        if (kind == 0) // flamethrower
        {
            Buf a = G.rumble(L, 1500 * P, 14, 0.35, R); G.highpass(a, 300);
            put(ST_TRAVEL, t0, asr(a, att, rel), -5, -0.2, 0.2, 0.6);
            put(ST_TRAVEL, t0, asr(G.rumble(L, 320 * P, 7, 0.4, R), att, rel), -7, 0, 0, 0.4);
            put(ST_TRAVEL, t0, asr(G.grains(L, constRate(30), 1000, 5000, 0.002, 0.009, 6, 1.5, R), att, rel), -14, 0, 0, 0.9);
        }
        else // fire shield: low breathing flames
        {
            put(ST_TRAVEL, t0, asr(G.rumble(L, 650 * P, 5, 0.45, R), att, rel), -8, 0, 0, 0.8);
            put(ST_TRAVEL, t0, asr(G.grains(L, constRate(10), 1000, 5000, 0.002, 0.01, 6, 1.5, R), att, rel), -16, 0, 0, 0.9);
            put(ST_TRAVEL, t0, asr(cluster({ 1.0, 1.5 }, 55 * P, L, 10, 400, 0.01, 0.01), att, rel), -16, 0, 0, 0.6);
        }
    }

    // =================================================================== LIGHTNING
    void ltnCharge(double t0, double L, int kind)
    {
        put(ST_CHARGE, t0, G.grains(L, riseRate(10, 420 * (0.5 + S), L), 2500, 9500, 0.0005, 0.003, 3, 1.3, R), -7, 0, 0, 0.8);
        if (L < 0.15) return;
        Buf bz = G.buzz(L, [&](double t) { return (35.0 + 95.0 * std::pow(t / L, 1.5)) * P; }, 0.25, 0.6, R);
        put(ST_CHARGE, t0, riseShape(bz, 2.0), kind == 3 ? -14 : -12, 0, 0, 0.3);
        put(ST_CHARGE, t0, riseShape(G.zap(L, 1500 * P, 5200 * P, 100.0, 0.2, R), 2.5), -24, 0, 0, 0.2);
        if (kind == 2) put(ST_CHARGE, t0, riseShape(G.rumble(L, 140, 3, 0.6, R), 2.0), -8, 0, 0, 0.5);
    }
    void ltnRelease(double t, double s)
    {
        put(ST_CAST, t, G.click(1.2, 1.0, R), -3);
        Buf cr = G.burst(0.08, 13000, 2000, 0.015, 0, false, R); G.drive(cr, 0.5);
        put(ST_CAST, t, cr, -6, 0, 0, 0.3);
        put(ST_CAST, t, G.zap(0.12 + 0.1 * s, 6000 * P, 250 * P, 0.04, 0.6, R), -9, rp(0.3), 0, 0.2);
        put(ST_CAST, t, G.grains(0.3 + 0.2 * s, fallRate(800, 0.06, 0), 3000, 10000, 0.0004, 0.002, 3, 1.3, R), -8, 0, 0, 0.9);
        put(ST_CAST, t, decay(G.buzz(0.3 + 0.3 * s, constRate(95 * P), 0.3, 0.9, R), 0.07 + 0.1 * s, 0.001), -9, 0, 0, 0.3);
        sub(ST_CAST, t, 120, 50, 0.08 + 0.12 * s, -9);
    }
    void ltnTravel(double t0, double L, double p0, double p1, bool loop)
    {
        Buf arc = G.buzz(L, [&](double) { return 70.0 * P; }, 0.35, 0.8, R); G.tremolo(arc, 23, 0.45, R);
        put(ST_TRAVEL, t0, loop ? arc : asr(arc, 0.01, L * 0.25), -9, p0, p1, 0.4);
        put(ST_TRAVEL, t0, G.grains(L, constRate(160), 3000, 10000, 0.0005, 0.003, 3, 1.3, R), -8, p0, p1, 0.8);
        const int nz = R.irange(2, 5) + (int) (L * 3);
        for (int k = 0; k < nz; ++k) put(ST_TRAVEL, t0 + R.uni() * L * 0.9, G.zap(R.range(0.03, 0.08), R.range(3000, 7000) * P, R.range(200, 600) * P, 0.02, 0.5, R), -15, lerp(p0, p1, R.uni()), 0, 0.2);
        if (!loop) put(ST_TRAVEL, t0, G.whoosh(L, 1500, 4200, 0.7, 0.5, 0.5, R), -12, p0, p1, 0.3);
    }
    Buf thunder(double len, double s)
    {
        Buf th = G.rumble(len, 260 * P, 5, 0.5, R);
        const int bumps = 2 + (int) (4 * s);
        std::vector<std::pair<double, double>> bs;
        for (int k = 0; k < bumps; ++k) bs.push_back({ R.uni() * len * 0.5 * (k == 0 ? 0.0 : 1.0), R.range(0.4, 1.0) * (k == 0 ? 1.0 : 0.7) });
        G.shape(th, [&](double t) {
            double e = 0; for (auto& b : bs) e += b.second * envAD(t - b.first, 0.03, 0.25 + len * 0.18); return std::min(1.3, e) * std::exp(-t / (len * 0.55)); });
        return th;
    }
    void ltnImpact(double t, double s, double tail, int kind)
    {
        if (kind == 3)
        {
            put(ST_IMPACT, t, decay(G.buzz(0.4, constRate(80 * P), 0.4, 0.7, R), 0.12), -10, 0, 0, 0.3);
            put(ST_IMPACT, t, G.grains(0.4, fallRate(200, 0.1, 0), 3000, 9000, 0.0005, 0.003, 3, 1.3, R), -13, 0, 0, 0.8);
            return;
        }
        const double soft = kind == 4 ? 0.5 : 1.0;
        put(ST_IMPACT, t, G.click(1.0, 1.0, R), -1 - (1 - soft) * 12);
        Buf cr = G.burst(0.14, 14000, 1500, 0.02 + 0.01 * s, 0, false, R); G.drive(cr, 0.8);
        put(ST_IMPACT, t, cr, -4 - (1 - soft) * 10, 0, 0, 0.3);
        const int nz = 2 + (int) (3 * s);
        for (int k = 0; k < nz; ++k) put(ST_IMPACT, t + R.uni() * 0.06, G.zap(R.range(0.05, 0.14), R.range(4000, 8000) * P, R.range(150, 400) * P, 0.03, 0.6, R), -9, rp(0.5), 0, 0.2);
        sub(ST_IMPACT, t, 70, 33, 0.3 + 0.7 * s, -5 - (1 - soft) * 8, 0.5);
        put(ST_IMPACT, t + 0.005, thunder(std::max(0.6, tail), s), -6 - (1 - soft) * 8, 0, 0, 0.7);
        put(ST_IMPACT, t, G.grains(0.5 + 0.6 * s, fallRate(900, 0.1 + 0.12 * s, 0), 1200, 7500, 0.001, 0.004, 3, 1.3, R), -2, 0, 0, 0.8);
        put(ST_IMPACT, t, G.grains(0.6 + 1.0 * s, fallRate(600, 0.15 + 0.3 * s, 8), 3500, 11000, 0.0004, 0.002, 3, 1.3, R), -3, 0, 0, 1.0);
        put(ST_IMPACT, t, decay(G.buzz(0.5 + 0.6 * s, constRate(80 * P), 0.4, 0.7, R), 0.12 + 0.2 * s), -12, 0, 0, 0.3);
        if (kind == 1)
            put(ST_IMPACT, t, G.grains(0.7 + 0.5 * s, fallRate(900, 0.15, 5), 2500, 10000, 0.0005, 0.003, 3, 1.3, R), -8, 0, 0, 1.0);
        if (kind == 2) // a storm spirit: the thunder speaks
            put(ST_IMPACT, t + 0.08, G.voice(0.8 + 0.6 * s, [&](double) { return 90.0 * P; }, 0, 1, 0.75, 0.5, 4, 25, R), -12, 0, 0, 0.4);
        if (s > 0.75)
        {
            const int more = R.irange(1, 3);
            for (int k = 0; k < more; ++k)
            {
                const double tk = t + R.range(0.25, std::max(0.3, tail * 0.35));
                put(ST_IMPACT, tk, G.click(1.0, 1.0, R), -8, rp(0.7));
                put(ST_IMPACT, tk, G.zap(0.1, 7000 * P, 300 * P, 0.03, 0.6, R), -11, rp(0.7), 0, 0.2);
            }
        }
    }
    void ltnSustain(double t0, double L, int kind, bool loop)
    {
        const double att = loop ? 0.0 : std::min(0.1, L * 0.2), rel = loop ? 0.0 : std::min(0.3, L * 0.25);
        if (kind == 0)
        {
            Buf arc = G.buzz(L, [&](double) { return 85.0 * P; }, 0.3, 0.9, R); G.tremolo(arc, 17, 0.35, R);
            put(ST_TRAVEL, t0, asr(arc, att, rel), -7, 0, 0, 0.5);
            put(ST_TRAVEL, t0, asr(G.grains(L, constRate(220), 3000, 10000, 0.0005, 0.003, 3, 1.3, R), att, rel), -8, 0, 0, 0.9);
            put(ST_TRAVEL, t0, asr(G.zap(L, 4200 * P, 3900 * P, 100.0, 0.4, R), att, rel), -26, 0, 0, 0.4);
            put(ST_TRAVEL, t0, asr(G.rumble(L, 160, 4, 0.4, R), att, rel), -12, 0, 0, 0.4);
        }
        else
        {
            put(ST_TRAVEL, t0, asr(G.grains(L, constRate(40), 2500, 9000, 0.0005, 0.003, 3, 1.3, R), att, rel), -11, 0, 0, 1.0);
            Buf hum = G.buzz(L, [&](double) { return 50.0 * P; }, 0.15, 0.2, R); G.lowpass(hum, 900);
            put(ST_TRAVEL, t0, asr(hum, att, rel), -12, 0, 0, 0.6);
        }
    }

    // =================================================================== ARCANE
    std::vector<double> wholeTone(double f) const { std::vector<double> v; for (int k = 0; k < 6; ++k) v.push_back(f * std::pow(2.0, k / 6.0)); return v; }
    std::vector<Gen::Mode> glass(double f, double tau, double amp, double inharm = 1.0)
    {
        const double r[5] = { 1.0, 2.32, 4.25, 6.63, 9.38 }, a[5] = { 1.0, 0.55, 0.32, 0.2, 0.1 };
        std::vector<Gen::Mode> m;
        for (int k = 0; k < 5; ++k) { const double fr = f * (1.0 + (r[k] - 1.0) * inharm); m.push_back({ fr, tau / (1.0 + 0.6 * k), amp * a[k] }); m.push_back({ fr * 1.0035, tau / (1.0 + 0.6 * k), amp * a[k] * 0.5 }); }
        return m;
    }
    void arcCharge(double t0, double L, int kind)
    {
        const auto sc = wholeTone(rootA);
        put(ST_CHARGE, t0, G.twinkles(L, riseRate(3, 34, L), 1500, 6500, 0.05, 0.25, &sc, R), -12, 0, 0, 1.0);
        if (L < 0.2) { put(ST_CHARGE, t0, G.whoosh(L + 0.05, 1200, 4000, 1.2, 0.9, 0.3, R), -10); return; }
        Buf rev = G.modal(L, glass(rootA * 2.0, L * 0.6, 1.0), 0.0, R); Gen::reverse(rev); G.fadeEdges(rev, 20, 4);
        put(ST_CHARGE, t0, rev, -8, 0, 0, 0.6);
        put(ST_CHARGE, t0, riseShape(cluster({ 0.5, 0.707 }, rootA, L, 14, 900, L * 0.8, 0.02), 1.5), -16, 0, 0, 0.5);
        put(ST_CHARGE, t0, riseShape(G.swirl(L, 0.002, 0.009, 0.9 + 2.0 * S, 0.6, 3500, R), 2.0), -14, 0, 0, 0.8);
        if (kind == 2) put(ST_CHARGE, t0, riseShape(G.swirl(L, 0.004, 0.02, 0.4, 0.75, 1200, R), 1.3), -9, 0, 0, 0.9);
    }
    void arcRelease(double t, double s)
    {
        put(ST_CAST, t, G.modal(1.2 + s, glass(rootA * 2.0 * std::pow(2.0, R.irange(0, 5) / 6.0), 0.5 + 0.6 * s, 1.0), 0.5, R), -7, rp(0.2), 0, 0.5);
        put(ST_CAST, t, G.whoosh(0.3 + 0.2 * s, 900, 4600, 1.4, 0.3, 0.4, R), -8, 0, 0, 0.4);
        put(ST_CAST, t, G.twinkles(0.6 + 0.4 * s, fallRate(220, 0.12, 0), 2500, 8000, 0.03, 0.15, nullptr, R), -12, 0, 0, 1.0);
        sub(ST_CAST, t, 160, 70, 0.12, -15);
    }
    void arcTravel(double t0, double L, double p0, double p1, bool loop)
    {
        Buf hum = G.pad(L, { rootA, rootA * 1.0087, rootA * 2.0 }, 6, 1800, loop ? 0.0 : 0.04, loop ? 0.0 : 0.06, R);
        G.tremolo(hum, 10.0, 0.5, R);
        put(ST_TRAVEL, t0, hum, -12, p0, p1, 0.4);
        if (!loop) put(ST_TRAVEL, t0, G.whoosh(L, 900, 2600, 0.9, 0.5, 0.4, R), -9, p0, p1, 0.3);
        const auto sc = wholeTone(rootA);
        put(ST_TRAVEL, t0, G.twinkles(L, constRate(25), 2000, 7000, 0.04, 0.2, &sc, R), -14, p0, p1, 1.0);
    }
    void arcImpact(double t, double s, double tail, int kind)
    {
        if (kind == 3)
        {
            put(ST_IMPACT, t, G.modal(1.0, glass(rootA * 2.0, 0.4, 1.0), 0.5, R), -10, 0, 0, 0.5);
            put(ST_IMPACT, t, G.twinkles(0.8, fallRate(60, 0.2, 0), 2000, 7000, 0.04, 0.2, nullptr, R), -14, 0, 0, 1.0);
            return;
        }
        const double soft = kind == 4 ? 0.5 : 1.0;
        auto modes = glass(rootA, 0.6 + 2.0 * s, 1.0);
        auto m2 = glass(rootA * 1.414, 0.5 + 1.6 * s, 0.7); modes.insert(modes.end(), m2.begin(), m2.end());
        put(ST_IMPACT, t, G.modal(1.5 + 2.5 * s, modes, 0.3, R, 6), -5, 0, 0, 0.6);
        Buf bu = G.burst(0.4 + 0.4 * s, 9000, 1800, 0.06 + 0.1 * s, 0.001, false, R, 1.4); G.highpass(bu, 1000);
        put(ST_IMPACT, t, bu, -4 - (1 - soft) * 10, 0, 0, 0.6);
        put(ST_IMPACT, t, G.click(0.8, 0.9, R), -10 - (1 - soft) * 10);
        sub(ST_IMPACT, t, 120, 45, 0.15 + 0.3 * s, -14 - (1 - soft) * 8);
        const auto sc = wholeTone(rootA);
        put(ST_IMPACT, t + 0.02, G.twinkles(tail, fallRate(120 * (0.5 + s), 0.3 + 0.3 * tail, 4), 1800, 8000, 0.08, 0.5, &sc, R), -7, 0, 0, 1.0);
        if (kind == 1) put(ST_IMPACT, t, G.whoosh(0.6 + 0.4 * s, 4500, 600, 1.0, 0.1, 0.4, R), -7, 0, 0, 1.0);
        if (kind == 2) put(ST_IMPACT, t, decay(G.swirl(tail, 0.003, 0.012, 0.6, 0.7, 2500, R), tail * 0.4, 0.05), -9, 0, 0, 0.9);
        if (s > 0.75)
        {
            put(ST_IMPACT, t + 0.05, G.modal(tail, glass(rootA * 0.5, tail * 0.45, 1.0, 0.8), 0.5, R, 4), -9, 0, 0, 0.6);
            put(ST_IMPACT, t + 0.1, decay(G.swirl(tail, 0.002, 0.008, 0.7, 0.65, 4000, R), tail * 0.35, 0.1), -13, 0, 0, 0.9);
        }
    }
    void arcSustain(double t0, double L, int kind, bool loop)
    {
        const double att = loop ? 0.0 : std::min(0.15, L * 0.2), rel = loop ? 0.0 : std::min(0.4, L * 0.25);
        Buf hum = G.pad(L, { rootA * 0.5, rootA * 0.5 * 1.122, rootA }, 9, kind == 0 ? 2200 : 1200, att, rel, R);
        G.tremolo(hum, kind == 0 ? 12 : 4, 0.4, R);
        put(ST_TRAVEL, t0, hum, kind == 0 ? -10 : -12, 0, 0, 0.6);
        put(ST_TRAVEL, t0, asr(G.swirl(L, 0.002, 0.01, 0.5, 0.65, 3000, R), att, rel), -12, 0, 0, 0.9);
        const auto sc = wholeTone(rootA);
        put(ST_TRAVEL, t0, asr(G.twinkles(L, constRate(kind == 0 ? 30 : 14), 1800, 7000, 0.05, 0.3, &sc, R), att, rel), -13, 0, 0, 1.0);
    }

    // =================================================================== HOLY
    std::vector<double> chordH() const { return { rootH, rootH * 1.25, rootH * 1.5, rootH * 2.0, rootH * 2.25, rootH * 3.0 }; }
    Buf choir(double len, const std::vector<double>& notes, int v0, int v1, double att, double rel, double shift = 1.25)
    {
        Buf sum((size_t) G.N(len), 0.0);
        for (double f : notes)
        {
            Buf v = G.voice(len, [f](double) { return f; }, v0, v1, shift * R.range(0.97, 1.03), 0.12, R.range(4.6, 5.6), 16, R);
            for (size_t i = 0; i < v.size() && i < sum.size(); ++i) sum[i] += v[i];
        }
        G.shape(sum, [&](double t) { return envASR(t, len, att, rel, 1.6, 1.2); });
        return sum;
    }
    std::vector<Gen::Mode> bell(double f, double tau, double amp)
    {
        const double r[8] = { 0.5, 1.0, 1.2, 1.5, 2.0, 2.5, 3.0, 4.2 }, a[8] = { 0.5, 1.0, 0.8, 0.45, 0.9, 0.35, 0.3, 0.22 }, d[8] = { 1.8, 1.0, 0.8, 0.7, 0.6, 0.45, 0.4, 0.3 };
        std::vector<Gen::Mode> m; for (int k = 0; k < 8; ++k) { m.push_back({ f * r[k], tau * d[k], amp * a[k] }); m.push_back({ f * r[k] * 1.002, tau * d[k], amp * a[k] * 0.4 }); }
        return m;
    }
    void holyCharge(double t0, double L, int kind)
    {
        const auto ch = chordH();
        put(ST_CHARGE, t0, G.twinkles(L, riseRate(5, 50, L), 2000, 8500, 0.08, 0.3, &ch, R), -8, 0, 0, 1.0);
        if (L < 0.2) { put(ST_CHARGE, t0, G.whoosh(L + 0.05, 2000, 7000, 0.7, 0.9, 0.5, R), -11); return; }
        std::vector<double> notes = { rootH, rootH * 1.25, rootH * 1.5 };
        if (S > 0.5) notes.push_back(rootH * 2.0);
        put(ST_CHARGE, t0, choir(L, notes, 0, 1, L * 0.9, 0.03), kind == 3 ? -10 : -9, 0, 0, 0.9);
        put(ST_CHARGE, t0, G.whoosh(L, 2000, 6500, 0.6, 0.95, 0.5, R), -16, 0, 0, 0.7);
        if (kind == 2) put(ST_CHARGE, t0, riseShape(cluster({ 0.5, 0.75 }, rootH, L, 5, 1400, L * 0.7, 0.02), 1.4), -12, 0, 0, 0.6);
    }
    void holyRelease(double t, double s)
    {
        std::vector<Gen::Mode> hi;
        const double r[5] = { 1.0, 2.0, 3.0, 4.2, 5.4 };
        for (int k = 0; k < 5; ++k) hi.push_back({ rootH * 4.0 * r[k] / 2.0, (0.25 + 0.5 * s) / (1.0 + 0.4 * k), 1.0 / (1.0 + k) });
        put(ST_CAST, t, G.modal(1.0 + s, hi, 0.3, R), -8, 0, 0, 0.6);
        const auto ch = chordH();
        const int notes = 5 + (int) (4 * s);
        for (int k = 0; k < notes; ++k)
        {
            const double f = ch[(size_t) (k % ch.size())] * (k >= (int) ch.size() ? 2.0 : 1.0) * 2.0;
            put(ST_CAST, t + k * 0.028, G.pluck(1.2, f, 0.85, 1.4, R), -9 - k * 0.4, -0.5 + k * 1.0 / notes, 0, 0.2);
        }
        put(ST_CAST, t, G.whoosh(0.35, 1500, 7500, 0.7, 0.4, 0.6, R), -12, 0, 0, 0.6);
    }
    void holyTravel(double t0, double L, double p0, double p1, bool loop)
    {
        put(ST_TRAVEL, t0, choir(L, { rootH * 2.0, rootH * 2.5 }, 2, 1, loop ? 0.0 : 0.05, loop ? 0.0 : L * 0.3, 1.3), -12, p0, p1, 0.8);
        const auto ch = chordH();
        put(ST_TRAVEL, t0, G.twinkles(L, constRate(40), 2500, 9000, 0.05, 0.25, &ch, R), -9, p0, p1, 1.0);
        if (!loop) put(ST_TRAVEL, t0, G.whoosh(L, 1200, 3500, 0.8, 0.5, 0.5, R), -12, p0, p1, 0.4);
    }
    void holyImpact(double t, double s, double tail, int kind)
    {
        const auto ch = chordH();
        if (kind == 3)
        {
            put(ST_IMPACT, t, G.modal(1.5, bell(rootH * 2.0, 0.6, 1.0), 0.5, R), -11, 0, 0, 0.6);
            put(ST_IMPACT, t, G.twinkles(1.0, fallRate(50, 0.3, 0), 2500, 8000, 0.05, 0.3, &ch, R), -14, 0, 0, 1.0);
            return;
        }
        const double soft = kind == 4 ? 0.6 : 1.0;
        put(ST_IMPACT, t, G.modal(std::max(1.5, tail + 0.5), bell(rootH * 2.0, 0.7 + 1.6 * s, 1.0), 0.8, R, 3), -5 - (1 - soft) * 4, 0, 0, 0.6);
        std::vector<double> notes = { rootH, rootH * 1.25, rootH * 1.5, rootH * 2.0 };
        if (s > 0.6) { notes.push_back(rootH * 2.5); notes.push_back(rootH * 3.0); }
        put(ST_IMPACT, t, choir(std::max(0.8, tail * 0.85), notes, 0, 1, 0.04, tail * 0.6), -10, 0, 0, 0.9);
        put(ST_IMPACT, t + 0.01, G.twinkles(tail, fallRate(200 * (0.4 + s), 0.25 + tail * 0.2, 6), 2500, 10000, 0.05, 0.35, &ch, R), -5, 0, 0, 1.0);
        { Buf sh = G.burst(std::max(0.6, tail * 0.7), 12000, 6000, tail * 0.3, 0.02, false, R); G.highpass(sh, 4500); put(ST_IMPACT, t, sh, -15, 0, 0, 1.0); }
        Buf air = G.burst(0.3, 9000, 3000, 0.08, 0.002, false, R); G.highpass(air, 2000);
        put(ST_IMPACT, t, air, -12 - (1 - soft) * 8, 0, 0, 0.8);
        put(ST_IMPACT, t, asr(cluster({ 0.5, 0.75 }, rootH, tail, 4, 900, 0.05, tail * 0.7), 0.05, tail * 0.7), -17, 0, 0, 0.6);
        if (kind == 1) put(ST_IMPACT, t, G.whoosh(0.7, 6000, 900, 0.8, 0.1, 0.5, R), -9, 0, 0, 1.0);
        if (kind == 2) // a guardian descends: wings of air and a low warm swell
        {
            put(ST_IMPACT, t, G.whoosh(0.9 + 0.5 * s, 300, 1500, 0.8, 0.3, 0.3, R), -9, -0.3, 0.3, 0.6);
            put(ST_IMPACT, t + 0.35, G.whoosh(0.9 + 0.5 * s, 300, 1400, 0.8, 0.3, 0.3, R), -10, 0.3, -0.3, 0.6);
        }
        if (s > 0.75)
        {
            for (int k = 0; k < 10; ++k)
                put(ST_IMPACT, t + 0.08 + k * 0.045, G.pluck(1.6, ch[(size_t) (k % ch.size())] * 2.0 * (k >= 6 ? 2.0 : 1.0), 0.7, 1.6, R), -14, -0.7 + 0.14 * k, 0, 0.2);
        }
    }
    void holySustain(double t0, double L, int kind, bool loop)
    {
        const double att = loop ? 0.0 : std::min(0.3, L * 0.25), rel = loop ? 0.0 : std::min(0.5, L * 0.3);
        put(ST_TRAVEL, t0, choir(L, { rootH, rootH * 1.5, rootH * 2.0 }, kind == 0 ? 0 : 1, kind == 0 ? 1 : 2, att, rel), kind == 0 ? -10 : -11, 0, 0, 0.9);
        put(ST_TRAVEL, t0, asr(cluster({ 1.0, 1.5, 2.0 }, rootH, L, 5, 1600, 0.01, 0.01), att, rel), -14, 0, 0, 0.6);
        const auto ch = chordH();
        put(ST_TRAVEL, t0, asr(G.twinkles(L, constRate(kind == 0 ? 45 : 25), 2500, 9500, 0.05, 0.3, &ch, R), att, rel), -9, 0, 0, 1.0);
    }

    // =================================================================== ICE
    Buf iceCrack(double s)
    {
        Buf c = G.click(1.0, 1.0, R);
        Buf d = G.disperse(0.18 + 0.15 * s, R.range(0.62, 0.8), R.irange(60, 120), 300, R);
        Buf o(std::max(c.size(), d.size()), 0.0);
        for (size_t i = 0; i < c.size(); ++i) o[i] += c[i] * 0.8;
        const double pd = Gen::peak(d); for (size_t i = 0; i < d.size(); ++i) o[i] += d[i] / std::max(1e-9, pd) * 0.6;
        return o;
    }
    void iceCharge(double t0, double L, int kind)
    {
        put(ST_CHARGE, t0, G.grains(L, riseRate(5, 160 * (0.5 + S), L), 2500, 9000, 0.001, 0.006, 8, 1.5, R), -10, 0, 0, 0.9);
        if (L < 0.2) { put(ST_CHARGE, t0, G.whoosh(L + 0.05, 2000, 7000, 0.8, 0.9, 0.7, R), -9); return; }
        put(ST_CHARGE, t0, G.whoosh(L, 700 * P, 2300 * P, 6.0, 0.9, 0.3, R), -10, rp(0.3), 0, 0.4);
        put(ST_CHARGE, t0, G.twinkles(L, riseRate(3, 26, L), 3000, 9500, 0.03, 0.15, nullptr, R), -13, 0, 0, 1.0);
        if (kind == 2) put(ST_CHARGE, t0, riseShape(G.rumble(L, 180, 3, 0.5, R), 2.0), -13, 0, 0, 0.5);
    }
    void iceRelease(double t, double s)
    {
        put(ST_CAST, t, G.twinkles(0.35 + 0.2 * s, fallRate(420, 0.06, 0), 3500, 10500, 0.01, 0.05, nullptr, R), -8, 0, 0, 0.9);
        put(ST_CAST, t, G.whoosh(0.3 + 0.2 * s, 1500, 6500, 0.8, 0.35, 0.8, R), -8, 0, 0, 0.5);
        put(ST_CAST, t, G.disperse(0.25, 0.7, 80, 300, R), -11, rp(0.3), 0, 0.2);
        Buf sn = G.burst(0.08, 12000, 4000, 0.015, 0, false, R); G.highpass(sn, 1500);
        put(ST_CAST, t, sn, -9, 0, 0, 0.3);
    }
    void iceTravel(double t0, double L, double p0, double p1, bool loop)
    {
        Buf wh = G.whoosh(L, 1200 * P, 2600 * P, 4.0, 0.5, 0.3, R);
        if (loop) { wh = G.rumble(L, 2400, 6, 0.4, R); G.bandpass(wh, 1800 * P, 3.0); }
        put(ST_TRAVEL, t0, wh, -11, p0, p1, 0.4);
        if (!loop) put(ST_TRAVEL, t0, G.whoosh(L, 2500, 7500, 0.7, 0.5, 0.8, R), -9, p0, p1, 0.5);
        put(ST_TRAVEL, t0, G.twinkles(L, constRate(30), 3000, 9500, 0.02, 0.12, nullptr, R), -14, p0, p1, 1.0);
        put(ST_TRAVEL, t0, G.grains(L, constRate(40), 2500, 9000, 0.001, 0.005, 8, 1.5, R), -15, p0, p1, 0.8);
    }
    void iceImpact(double t, double s, double tail, int kind)
    {
        if (kind == 3)
        {
            put(ST_IMPACT, t, iceCrack(0.3), -9, rp(0.4));
            put(ST_IMPACT, t, G.twinkles(0.7, fallRate(200, 0.12, 0), 3000, 10000, 0.01, 0.06, nullptr, R), -11, 0, 0, 1.0);
            return;
        }
        const double soft = kind == 4 ? 0.5 : 1.0;
        put(ST_IMPACT, t, G.twinkles(std::max(0.5, tail * 0.6), fallRate(2200 * (0.4 + s) * soft, 0.08 + 0.05 * s, 15), 3000, 12000, 0.005, 0.06, nullptr, R), -3, 0, 0, 1.0);
        Buf gl = G.burst(0.5, 14000, 3000, 0.05 + 0.1 * s, 0, false, R); G.highpass(gl, 2000);
        put(ST_IMPACT, t, gl, -4 - (1 - soft) * 10, 0, 0, 0.7);
        put(ST_IMPACT, t, iceCrack(s), -6 - (1 - soft) * 8);
        const int pews = 1 + (int) (2 * s);
        for (int k = 0; k < pews; ++k) put(ST_IMPACT, t + R.range(0.0, 0.12), G.disperse(0.25 + 0.2 * s, R.range(0.6, 0.8), R.irange(60, 130), 300, R), -10, rp(0.6), 0, 0.2);
        sub(ST_IMPACT, t, 140, 60, 0.08 + 0.15 * s, -17 - (1 - soft) * 6);
        put(ST_IMPACT, t + 0.01, G.grains(0.6 + 0.8 * s, fallRate(420, 0.12 + 0.15 * s, 2), 2500, 9000, 0.001, 0.004, 2, 1.5, R, 1.0), -10, 0, 0, 0.9);
        put(ST_IMPACT, t + 0.05, decay(G.whoosh(tail, 3200, 1500, 0.7, 0.08, 0.6, R), tail * 0.4, 0.05), -18, 0, 0, 1.0);
        if (kind == 1)
        {
            put(ST_IMPACT, t, G.whoosh(0.6 + 0.4 * s, 7000, 1200, 0.8, 0.1, 0.8, R), -7, -0.2, -0.9, 0.6);
            put(ST_IMPACT, t, G.whoosh(0.6 + 0.4 * s, 6500, 1100, 0.8, 0.12, 0.8, R), -7, 0.2, 0.9, 0.6);
        }
        if (kind == 2) // an ice golem stomps in
        {
            put(ST_IMPACT, t, G.disperse(0.9, 0.86, 220, 60, R), -8, 0, 0, 0.3);
            sub(ST_IMPACT, t, 80, 30, 0.5 + 0.4 * s, -5, 0.6);
            put(ST_IMPACT, t, G.modal(1.2, { { 95 * P, 0.25, 1.0 }, { 170 * P, 0.18, 0.6 }, { 260 * P, 0.12, 0.4 } }, 0.0, R), -8);
        }
        if (s > 0.75) // the frozen lake booms, then glitter hangs in the air
        {
            put(ST_IMPACT, t + 0.06, G.disperse(1.0 + 0.5 * s, 0.85, 200, 70, R), -9, 0, 0, 0.4);
            sub(ST_IMPACT, t, 90, 34, 0.4 + 0.4 * s, -7, 0.5);
            put(ST_IMPACT, t + 0.2, G.twinkles(tail, fallRate(60, tail * 0.4, 4), 3500, 10500, 0.05, 0.3, nullptr, R), -14, 0, 0, 1.0);
        }
    }
    void iceSustain(double t0, double L, int kind, bool loop)
    {
        const double att = loop ? 0.0 : std::min(0.15, L * 0.2), rel = loop ? 0.0 : std::min(0.4, L * 0.25);
        Buf wind = G.rumble(L, 3000, 5, 0.5, R); G.bandpass(wind, (kind == 0 ? 2000 : 1100) * P, kind == 0 ? 3.5 : 2.0);
        put(ST_TRAVEL, t0, asr(wind, att, rel), -8, 0, 0, 0.8);
        put(ST_TRAVEL, t0, asr(G.grains(L, constRate(kind == 0 ? 60 : 25), 2500, 9000, 0.001, 0.005, 8, 1.5, R), att, rel), -13, 0, 0, 0.9);
        put(ST_TRAVEL, t0, asr(G.twinkles(L, constRate(kind == 0 ? 40 : 18), 3000, 10000, 0.03, 0.2, nullptr, R), att, rel), -14, 0, 0, 1.0);
        if (kind == 0) put(ST_TRAVEL, t0, asr(G.zap(L, 3300 * P, 3100 * P, 100.0, 0.15, R), att, rel), -24, 0, 0, 0.5);
    }

    // =================================================================== EARTH
    std::vector<Gen::Mode> rock(double s)
    {
        std::vector<Gen::Mode> m; const double base[6] = { 55, 95, 140, 210, 330, 520 };
        for (int k = 0; k < 6; ++k) m.push_back({ base[k] * P * R.range(0.9, 1.12), (0.08 + 0.25 * s) / (1.0 + 0.5 * k), 1.0 / (1.0 + 0.35 * k) });
        return m;
    }
    void earthCharge(double t0, double L, int kind)
    {
        if (L < 0.2) { put(ST_CHARGE, t0, G.whoosh(L + 0.05, 150 * P, 600 * P, 0.8, 0.85, 0.05, R), -8); put(ST_CHARGE, t0, G.grains(L + 0.05, constRate(40), 600, 4000, 0.002, 0.01, 3, 1.6, R, 3.0), -15); return; }
        put(ST_CHARGE, t0, riseShape(G.rumble(L, 150, 4, 0.5, R), 1.6), -6 + lowDb, 0, 0, 0.5);
        put(ST_CHARGE, t0, G.grains(L, riseRate(5, 90 * (0.5 + S), L), 600, 4000, 0.002, 0.01, 3, 1.6, R, 3.0), -12, 0, 0, 0.9);
        Buf scr = G.whoosh(L, 300 * P, 950 * P, 1.5, 0.85, 0.1, R); G.tremolo(scr, 18, 0.7, R);
        put(ST_CHARGE, t0, scr, -12, rp(0.3), 0, 0.4);
        if (kind == 2) put(ST_CHARGE, t0, riseShape(G.rumble(L, 80, 2.5, 0.4, R), 2.0), -4 + lowDb, 0, 0, 0.4);
    }
    void earthRelease(double t, double s)
    {
        put(ST_CAST, t, G.whoosh(0.35 + 0.3 * s, 120 * P, 620 * P, 0.8, 0.4, 0.0, R), -5, 0, 0, 0.3);
        put(ST_CAST, t, G.click(2.0, 0.5, R), -9);
        put(ST_CAST, t, G.burst(0.18, 5000, 800, 0.03, 0.0005, false, R), -8, 0, 0, 0.3);
        put(ST_CAST, t, G.grains(0.4, fallRate(160, 0.1, 0), 500, 4000, 0.002, 0.01, 3, 1.6, R, 2.0), -14, 0, 0, 0.8);
        sub(ST_CAST, t, 90, 45, 0.1 + 0.1 * s, -7);
    }
    void earthTravel(double t0, double L, double p0, double p1, bool loop)
    {
        put(ST_TRAVEL, t0, loop ? G.rumble(L, 500 * P, 4, 0.3, R) : G.whoosh(L, 150 * P, 520 * P, 0.7, 0.5, 0.05, R), -5, p0, p1, 0.3);
        Buf rot = G.rumble(L, 260, 5, 0.6, R); G.tremolo(rot, 4.0 + 2.0 * (1.0 - W), 0.6, R);
        put(ST_TRAVEL, t0, loop ? rot : asr(rot, 0.05, L * 0.3), -9 + lowDb, p0, p1, 0.4);
        put(ST_TRAVEL, t0, G.grains(L, constRate(20), 500, 4000, 0.002, 0.01, 3, 1.6, R, 2.0), -16, p0, p1, 0.8);
    }
    void earthImpact(double t, double s, double tail, int kind)
    {
        if (kind == 3)
        {
            put(ST_IMPACT, t, G.modal(0.6, rock(0.3), 0.0, R), -8);
            put(ST_IMPACT, t, G.grains(0.8, fallRate(150, 0.2, 0), 500, 4000, 0.002, 0.012, 3, 1.6, R, 2.0), -12, 0, 0, 0.8);
            return;
        }
        const double soft = kind == 4 ? 0.55 : 1.0;
        put(ST_IMPACT, t, G.modal(0.6 + 0.8 * s, rock(s), 0.0, R), -3 - (1 - soft) * 8, 0, 0, 0.2);
        put(ST_IMPACT, t, G.click(3.0, 0.6, R), -3 - (1 - soft) * 10);
        put(ST_IMPACT, t, G.burst(0.3, 9000, 900, 0.05 + 0.06 * s, 0.0005, false, R), -3 - (1 - soft) * 10, 0, 0, 0.3);
        sub(ST_IMPACT, t, 75, 30, 0.2 + 0.5 * s, -2 - (1 - soft) * 8, 0.5);
        put(ST_IMPACT, t + 0.02, G.grains(std::max(0.6, tail * 0.8), fallRate(380 * (0.4 + s), 0.25 + 0.4 * s, 3), 800, 6500, 0.002, 0.02, 3, 1.6, R, 2.0), -6, 0, 0, 0.9);
        put(ST_IMPACT, t, G.burst(tail, 1300, 300, tail * 0.33, 0.05, true, R), -13, 0, 0, 0.7);
        put(ST_IMPACT, t, decay(G.rumble(tail, 120, 3, 0.6, R), tail * 0.4, 0.05), -10 + lowDb, 0, 0, 0.5);
        if (kind == 1)
        {
            put(ST_IMPACT, t, G.whoosh(0.7 + 0.4 * s, 900, 140, 0.8, 0.1, 0.1, R), -6, -0.2, -0.9, 0.5);
            put(ST_IMPACT, t, G.whoosh(0.7 + 0.4 * s, 850, 130, 0.8, 0.12, 0.1, R), -6, 0.2, 0.9, 0.5);
        }
        if (kind == 2) // the golem lands
        {
            const double t2 = t + R.range(0.35, 0.6);
            put(ST_IMPACT, t2, G.modal(0.9, rock(1.0), 0.0, R), -4, rp(0.3), 0, 0.2);
            sub(ST_IMPACT, t2, 60, 26, 0.5, -3, 0.6);
            put(ST_IMPACT, t + 0.1, G.voice(1.0, [&](double tt) { return 60.0 * P * (1.0 - 0.1 * tt); }, 1, 2, 0.6, 0.7, 3, 20, R), -12, 0, 0, 0.3);
        }
        if (s > 0.75) // earthquake keeps rolling
        {
            put(ST_IMPACT, t + 0.1, decay(G.rumble(tail, 90, 2.5, 0.5, R), tail * 0.55, 0.2), -5 + lowDb, 0, 0, 0.5);
            const double t2 = t + R.range(0.2, 0.4);
            put(ST_IMPACT, t2, G.modal(0.7, rock(0.8), 0.0, R), -7, rp(0.5), 0, 0.3);
        }
    }
    void earthSustain(double t0, double L, int kind, bool loop)
    {
        const double att = loop ? 0.0 : std::min(0.2, L * 0.2), rel = loop ? 0.0 : std::min(0.5, L * 0.25);
        if (kind == 0) // sandstorm: hiss and grit
        {
            Buf sand = G.rumble(L, 6000, 6, 0.5, R); G.highpass(sand, 700);
            put(ST_TRAVEL, t0, asr(sand, att, rel), -8, 0, 0, 0.9);
            put(ST_TRAVEL, t0, asr(G.grains(L, constRate(300), 1500, 8000, 0.0008, 0.003, 2, 1.8, R, 1.0), att, rel), -12, 0, 0, 1.0);
            put(ST_TRAVEL, t0, asr(G.rumble(L, 140, 3, 0.4, R), att, rel), -9 + lowDb, 0, 0, 0.4);
        }
        else // stone skin: grinding, settling
        {
            Buf scr = G.whoosh(L, 250 * P, 500 * P, 1.6, 0.5, 0.05, R); G.tremolo(scr, 9, 0.7, R);
            put(ST_TRAVEL, t0, asr(scr, att, rel), -9, 0, 0, 0.5);
            put(ST_TRAVEL, t0, asr(G.rumble(L, 120, 2.5, 0.5, R), att, rel), -8 + lowDb, 0, 0, 0.4);
            put(ST_TRAVEL, t0, asr(G.grains(L, constRate(25), 500, 4000, 0.002, 0.01, 3, 1.6, R, 2.0), att, rel), -14, 0, 0, 0.9);
        }
    }

    // =================================================================== DARK (necromancy)
    void darkCharge(double t0, double L, int kind)
    {
        if (L < 0.2)
        {
            Buf r = G.burst(L + 0.05, 2500, 300, 0.05, 0.0, true, R); Gen::reverse(r); G.fadeEdges(r, 3, 2);
            put(ST_CHARGE, t0, r, -9); return;
        }
        put(ST_CHARGE, t0, riseShape(G.whisper(L, 6.5, 0.92, R), 1.3), -7, -0.6, -0.2, 0.6);
        put(ST_CHARGE, t0, riseShape(G.whisper(L, 5.5, 0.85, R), 1.3), -8, 0.6, 0.2, 0.6);
        Buf rv = G.burst(L * 0.8, 3000, 400, L * 0.3, 0.0, true, R); Gen::reverse(rv); G.fadeEdges(rv, 10, 3);
        put(ST_CHARGE, t0 + L * 0.2, rv, -10, 0, 0, 0.6);
        put(ST_CHARGE, t0, riseShape(cluster({ 1.0, 1.0595, 1.414 }, rootD, L, 18, 300 + 300 * C, L * 0.9, 0.02), 1.3), -12, 0, 0, 0.5);
        put(ST_CHARGE, t0 + std::max(0.0, L - 0.8), G.whoosh(std::min(L, 0.8), 500, 2500, 0.7, 0.95, 0.4, R), -14, 0, 0, 0.3);
        if (kind == 2) put(ST_CHARGE, t0, riseShape(G.rumble(L, 120, 2, 0.5, R), 1.8), -8 + lowDb, 0, 0, 0.4);
    }
    void darkRelease(double t, double s)
    {
        sub(ST_CAST, t, 100, 35, 0.15 + 0.2 * s, -5, 0.7);
        Buf sn = G.burst(0.25, 4000, 600, 0.06, 0.0, true, R); Gen::reverse(sn); G.fadeEdges(sn, 2, 2);
        put(ST_CAST, t - 0.25 < 0 ? 0 : t - 0.25, sn, -9, 0, 0, 0.4);
        put(ST_CAST, t, G.voice(0.5 + 0.3 * s, [&](double tt) { return (420.0 - 170.0 * std::min(1.0, tt / 0.4)) * P; }, 1, 2, 0.9, 0.25, 6, 40, R), -12, rp(0.3), 0, 0.5);
        put(ST_CAST, t, G.whoosh(0.35 + 0.2 * s, 200 * P, 800 * P, 0.8, 0.35, 0.1, R), -9, 0, 0, 0.4);
    }
    void darkTravel(double t0, double L, double p0, double p1, bool loop)
    {
        const double gl = R.range(-0.15, 0.15);
        put(ST_TRAVEL, t0, G.voice(L, [&](double tt) { return 260.0 * P * (1.0 + gl * tt / std::max(0.1, L)); }, 1, 2, 0.9, 0.3, 5.5, 45, R), -9, p0, p1, 0.5);
        put(ST_TRAVEL, t0, G.whisper(L, 7.0, 0.95, R), -9, p0, p1, 0.8);
        Buf dr = cluster({ 1.0, 1.0595 }, rootD * 2.0, L, 14, 500, loop ? 0.0 : 0.05, loop ? 0.0 : 0.1); G.tremolo(dr, 3.0, 0.5, R);
        put(ST_TRAVEL, t0, dr, -13, p0, p1, 0.4);
        if (!loop) put(ST_TRAVEL, t0, G.whoosh(L, 250 * P, 700 * P, 0.8, 0.5, 0.1, R), -10, p0, p1, 0.3);
    }
    void darkImpact(double t, double s, double tail, int kind)
    {
        if (kind == 3)
        {
            put(ST_IMPACT, t, G.whisper(0.8, 6, 0.9, R), -12, 0, 0, 0.7);
            sub(ST_IMPACT, t, 80, 35, 0.2, -10);
            return;
        }
        const double soft = kind == 4 ? 0.5 : 1.0;
        put(ST_IMPACT, t, G.grains(0.25 + 0.15 * s, fallRate(380 * soft, 0.05, 0), 900, 5000, 0.002, 0.008, 4, 1.2, R, 1.5), -4 - (1 - soft) * 8, 0, 0, 0.4);
        put(ST_IMPACT, t, G.click(1.5, 0.8, R), -8 - (1 - soft) * 10);
        sub(ST_IMPACT, t, 70, 26, 0.3 + 0.7 * s, 0 - (1 - soft) * 8, 0.8);
        Buf stab = cluster({ 2.0, 2.0 * 1.0595, 2.0 * 1.414, 3.0 * 1.0595 }, rootD, 0.6 + 1.0 * s, 25, 1400, 0.005, 0.3);
        G.shape(stab, [&](double tt) { return envAD(tt, 0.004, 0.18 + 0.4 * s); }); G.drive(stab, 0.4 + 0.5 * C);
        G.highpass(stab, 120);
        put(ST_IMPACT, t, stab, -12 - (1 - soft) * 6, 0, 0, 0.6);
        put(ST_IMPACT, t + 0.02, G.voice(0.6 + 0.6 * s, [&](double tt) { return (700.0 * std::exp(-tt / 0.35) + 180.0) * P; }, 0, 1, 1.0, 0.35, 7, 60, R), -11, rp(0.4), 0, 0.5);
        put(ST_IMPACT, t, G.whisper(std::max(0.6, tail * 0.5), 8, 0.9, R), -9, 0, 0, 0.9);
        put(ST_IMPACT, t, asr(cluster({ 1.0, 1.0595, 1.5 }, rootD, tail, 16, 500, 0.08, tail * 0.75), 0.08, tail * 0.75), -14, 0, 0, 0.6);
        if (kind == 1)
            put(ST_IMPACT, t, G.grains(0.8 + 0.4 * s, fallRate(500, 0.2, 5), 700, 4500, 0.002, 0.01, 4, 1.2, R, 1.5), -8, 0, 0, 1.0);
        if (kind == 2) // the dead rise: groan + bones knitting together
        {
            put(ST_IMPACT, t + 0.2, G.voice(1.2 + 0.6 * s, [&](double tt) { return 95.0 * P * (1.0 + 0.1 * std::sin(tt * 3.0)); }, 1, 2, 0.75, 0.5, 3.5, 30, R), -9, 0, 0, 0.4);
            put(ST_IMPACT, t + 0.1, G.grains(1.0 + 0.5 * s, constRate(60), 900, 4000, 0.002, 0.008, 4, 1.2, R, 1.5), -12, 0, 0, 0.8);
        }
        if (s > 0.75) // a choir of the dead, and a heartbeat
        {
            for (int k = 0; k < 3; ++k)
                put(ST_IMPACT, t + 0.05 * k, G.voice(tail * 0.8, [&, k](double tt) { return (300.0 + 70.0 * k) * P * (1.0 - 0.15 * tt / tail); }, 1, 2, 0.9, 0.3, 5 + k, 50, R), -14, -0.6 + 0.6 * k, 0, 0.5);
            const double hb = t + tail * R.range(0.45, 0.6);
            sub(ST_IMPACT, hb, 70, 40, 0.12, -8); sub(ST_IMPACT, hb + 0.22, 65, 38, 0.15, -10);
        }
    }
    void darkSustain(double t0, double L, int kind, bool loop)
    {
        const double att = loop ? 0.0 : std::min(0.3, L * 0.25), rel = loop ? 0.0 : std::min(0.5, L * 0.3);
        Buf dr = cluster({ 1.0, 1.0595, 1.414 }, rootD, L, 18, kind == 0 ? 600 : 400, att, rel); G.tremolo(dr, kind == 0 ? 2.2 : 1.2, 0.45, R);
        put(ST_TRAVEL, t0, dr, -11, 0, 0, 0.6);
        put(ST_TRAVEL, t0, asr(G.whisper(L, 6.5, 0.9, R), att, rel), -8, -0.4, 0.4, 0.8);
        put(ST_TRAVEL, t0, asr(G.whisper(L, 5.0, 0.85, R), att, rel), -9, 0.4, -0.4, 0.8);
        if (kind == 0)
        {
            Buf gr = G.voice(L, [&](double) { return 62.0 * P; }, 1, 2, 0.7, 0.6, 2.0, 20, R); G.drive(gr, 0.4);
            put(ST_TRAVEL, t0, asr(gr, att, rel), -12, 0, 0, 0.3);
        }
    }

    // =================================================================== NATURE
    std::vector<double> penta() const { return { rootN, rootN * 9 / 8.0, rootN * 5 / 4.0, rootN * 3 / 2.0, rootN * 5 / 3.0, rootN * 2.0 }; }
    std::vector<double> woodModes(double f) const { return { f, f * 2.4, f * 4.2 }; }
    void natCharge(double t0, double L, int kind)
    {
        put(ST_CHARGE, t0, G.grains(L, riseRate(30, 800 * (0.5 + S), L), 3000, 11000, 0.0005, 0.003, 1.5, 1.8, R, 4.0), -6, 0, 0, 1.0);
        if (L < 0.2) { put(ST_CHARGE, t0, G.whoosh(L + 0.05, 600, 2500, 1.2, 0.85, 0.3, R), -10); return; }
        put(ST_CHARGE, t0, G.creak(L, riseRate(35, 160, L, 1.0), 0.25, woodModes(480 * P), R), -14, rp(0.4), 0, 0.3);
        put(ST_CHARGE, t0, G.whoosh(L, 800, 3200, 0.6, 0.9, 0.4, R), -15, 0, 0, 0.7);
        if (kind == 2) put(ST_CHARGE, t0, G.creak(L, riseRate(12, 30, L, 1.0), 0.3, woodModes(110 * P), R), -9, 0, 0, 0.3);
    }
    void natRelease(double t, double s)
    {
        put(ST_CAST, t, G.whoosh(0.18 + 0.15 * s, 400 * P, 1500 * P, 1.5, 0.45, 0.2, R), -6, -0.2, 0.2, 0.2);
        put(ST_CAST, t, G.grains(0.4 + 0.2 * s, fallRate(2000, 0.08, 0), 2500, 9500, 0.0005, 0.003, 1.5, 1.8, R, 3.0), -9, 0, 0, 1.0);
        put(ST_CAST, t, G.click(1.5, 0.7, R), -11);
        put(ST_CAST, t, G.modal(0.3, { { 700 * P, 0.04, 1.0 }, { 1600 * P, 0.025, 0.6 }, { 2900 * P, 0.015, 0.4 } }, 0.0, R), -10);
    }
    void natTravel(double t0, double L, double p0, double p1, bool loop)
    {
        Buf leaves = G.grains(L, constRate(650), 3000, 11000, 0.0005, 0.003, 1.5, 1.8, R, 4.0); G.tremolo(leaves, 6, 0.6, R);
        put(ST_TRAVEL, t0, leaves, -6, p0, p1, 1.0);
        if (!loop) put(ST_TRAVEL, t0, G.whoosh(L, 1100, 3200, 1.0, 0.5, 0.5, R), -10, p0, p1, 0.3);
        else { Buf a = G.rumble(L, 2500, 4, 0.5, R); G.highpass(a, 500); put(ST_TRAVEL, t0, a, -14, 0, 0, 0.9); }
        const auto pt = penta();
        put(ST_TRAVEL, t0, G.twinkles(L, constRate(14), 1500, 5000, 0.1, 0.4, &pt, R), -11, p0, p1, 1.0);
    }
    void natImpact(double t, double s, double tail, int kind)
    {
        const auto pt = penta();
        if (kind == 3)
        {
            put(ST_IMPACT, t, G.grains(0.6, fallRate(800, 0.15, 0), 3000, 10000, 0.0005, 0.003, 1.5, 1.8, R, 3.0), -10, 0, 0, 1.0);
            put(ST_IMPACT, t, G.twinkles(0.8, fallRate(20, 0.3, 0), 1200, 4000, 0.1, 0.5, &pt, R), -15, 0, 0, 1.0);
            return;
        }
        const double soft = kind == 4 ? 0.5 : 1.0;
        put(ST_IMPACT, t, G.click(2.0, 0.8, R), -5 - (1 - soft) * 12);
        std::vector<Gen::Mode> wood; const double wf[5] = { 320, 700, 1400, 2300, 3600 };
        for (int k = 0; k < 5; ++k) wood.push_back({ wf[k] * P * R.range(0.9, 1.1), (0.03 + 0.12 * s) / (1.0 + 0.4 * k), 1.0 / (1.0 + 0.3 * k) });
        put(ST_IMPACT, t, G.modal(0.6 + 0.4 * s, wood, 0.0, R), -5 - (1 - soft) * 10, 0, 0, 0.2);
        put(ST_IMPACT, t, G.grains(0.3 + 0.2 * s, fallRate(600, 0.05, 0), 1500, 6000, 0.001, 0.005, 3, 1.5, R, 2.0), -8 - (1 - soft) * 8, 0, 0, 0.5);
        sub(ST_IMPACT, t, 110, 55, 0.12 + 0.2 * s, -18 - (1 - soft) * 6);
        put(ST_IMPACT, t, G.grains(0.6 + 0.6 * s, fallRate(1800, 0.15 + 0.12 * s, 12), 3000, 11000, 0.0005, 0.003, 1.5, 1.8, R, 3.0), -4, 0, 0, 1.0);
        put(ST_IMPACT, t + 0.1, G.creak(std::max(0.4, tail * 0.6), [&](double tt) { return 35.0 - 18.0 * std::min(1.0, tt / tail); }, 0.3, woodModes(420 * P), R), -16, rp(0.4), 0, 0.3);
        for (int k = 0; k < 3 + (int) (4 * s); ++k)
            put(ST_IMPACT, t + 0.08 + k * R.range(0.06, 0.12), G.pluck(1.5, pt[(size_t) R.irange(0, 5)] * 4.0, 0.75, 1.2, R), -10 - k * 0.5, rp(0.7), 0, 0.3);
        put(ST_IMPACT, t + 0.05, asr(cluster({ 2.0, 3.0, 4.5 }, rootN, tail, 8, 4500, 0.2, tail * 0.6), 0.2, tail * 0.6), -17, 0, 0, 0.8);
        for (int k = 0; k < 2 + (int) (3 * s); ++k)
            put(ST_IMPACT, t + R.range(0.2, std::max(0.3, tail * 0.7)), G.zap(0.035, R.range(800, 1200), R.range(2000, 3200), 0.012, 0.0, R), -19, rp(0.7));
        if (kind == 1)
        {
            put(ST_IMPACT, t, G.whoosh(0.6 + 0.3 * s, 3000, 700, 0.9, 0.1, 0.5, R), -8, -0.2, -0.9, 0.6);
            put(ST_IMPACT, t, G.whoosh(0.6 + 0.3 * s, 2800, 650, 0.9, 0.12, 0.5, R), -8, 0.2, 0.9, 0.6);
        }
        if (kind == 2 || s > 0.75) // a great tree groans
        {
            put(ST_IMPACT, t + 0.05, G.creak(std::max(0.8, tail * 0.7), [&](double tt) { return 16.0 + 12.0 * std::sin(tt * 1.7); }, 0.35, woodModes(95 * P), R), -8, 0, 0, 0.3);
            sub(ST_IMPACT, t, 70, 40, 0.3 + 0.3 * s, -9);
        }
    }
    void natSustain(double t0, double L, int kind, bool loop)
    {
        const double att = loop ? 0.0 : std::min(0.2, L * 0.2), rel = loop ? 0.0 : std::min(0.5, L * 0.25);
        put(ST_TRAVEL, t0, asr(G.grains(L, constRate(kind == 0 ? 800 : 450), 3000, 11000, 0.0005, 0.003, 1.5, 1.8, R, 4.0), att, rel), -6, 0, 0, 1.0);
        put(ST_TRAVEL, t0, asr(G.creak(L, [&](double tt) { return 30.0 + 15.0 * std::sin(tt * 2.1); }, 0.3, woodModes(300 * P), R), att, rel), -16, 0, 0, 0.4);
        put(ST_TRAVEL, t0, asr(cluster({ 2.0, 3.0, 4.5 }, rootN * (kind == 0 ? 1.0 : 0.5), L, 7, 4000, 0.01, 0.01), att, rel), kind == 0 ? -14 : -13, 0, 0, 0.8);
        const auto pt = penta();
        put(ST_TRAVEL, t0, asr(G.twinkles(L, constRate(kind == 0 ? 14 : 7), 1200, 4000, 0.1, 0.4, &pt, R), att, rel), -15, 0, 0, 1.0);
    }

    // =================================================================== CHARACTER: from clean to dark
    void characterLayer()
    {
        if (C <= 0.55) return;
        const double k = (C - 0.55) / 0.45; // 0..1
        // an undertone: low dissonant shadow under the whole spell
        Buf sh = cluster({ 1.0, 1.0595, 1.414 }, std::max(40.0, rootD * 0.75), D, 20, 260, D * 0.2, D * 0.45);
        G.drive(sh, 0.5);
        put(ST_IMPACT, 0.0, sh, -24 + 10 * k, 0, 0, 0.5);
    }

    // =================================================================== finishing: clean, glue, level, limit
    SpellSound finish(bool keepLength)
    {
        const size_t n = stL[0].size();
        if (!keepLength) // the strength decides the length: everything fades out by the planned end
        {
            const double extra[3] = { 0.25, 0.45, 0.8 };
            const double E = D + extra[tier], F = std::max(0.15, 0.3 * D);
            for (int s = 0; s < NumStems; ++s)
                for (size_t i = 0; i < n; ++i)
                {
                    const double t = (double) i / sr;
                    if (t < E - F) continue;
                    const double k = t >= E ? 0.0 : std::pow(0.5 + 0.5 * std::cos(kPi * (t - (E - F)) / F), 1.5);
                    stL[(size_t) s][i] *= k; stR[(size_t) s][i] *= k;
                }
        }
        Buf L(n, 0.0), Rr(n, 0.0);
        for (int s = 0; s < NumStems; ++s) for (size_t i = 0; i < n; ++i) { L[i] += stL[(size_t) s][i]; Rr[i] += stR[(size_t) s][i]; }
        // high-pass 28 Hz (two poles), DC
        auto hp = [&](Buf& b) { Svf a, c; a.init(sr, 28, 0.6); c.init(sr, 28, 0.6); for (auto& v : b) v = c.hpf(a.hpf(v)); };
        hp(L); hp(Rr);
        // tone: darker character rolls off the top
        const double lpF = lerp(19000.0, 7500.0, clampd((C - 0.4) / 0.6, 0.0, 1.0));
        if (lpF < 18000) { OnePole a, b; a.setLP(lpF, sr); b.setLP(lpF, sr); for (size_t i = 0; i < n; ++i) { L[i] = lerp(L[i], a.lp(L[i]), 0.6); Rr[i] = lerp(Rr[i], b.lp(Rr[i]), 0.6); } }
        // pre-level to a working peak, then saturation (more with darker character)
        double pk = 1e-9; for (size_t i = 0; i < n; ++i) pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(Rr[i])));
        const double pre = 0.7 / pk;
        const double drv = 0.6 + 2.2 * C, nrm = 1.0 / std::tanh(drv * 0.7);
        for (size_t i = 0; i < n; ++i)
        {
            const double l = L[i] * pre, r = Rr[i] * pre;
            L[i] = lerp(l, std::tanh(l * drv) * nrm * 0.7, 0.35 + 0.4 * C);
            Rr[i] = lerp(r, std::tanh(r * drv) * nrm * 0.7, 0.35 + 0.4 * C);
        }
        // loudness: the loudest 150 ms should sit at a target level; then a look-ahead limiter at -1 dBFS
        const int win = std::max(1, (int) (0.15 * sr));
        double acc = 0, best = 1e-12; std::vector<double> sq(n);
        for (size_t i = 0; i < n; ++i) { sq[i] = 0.5 * (L[i] * L[i] + Rr[i] * Rr[i]); acc += sq[i]; if (i >= (size_t) win) acc -= sq[i - (size_t) win]; best = std::max(best, acc / win); }
        const double targetDb[3] = { -11.0, -12.0, -12.5 };
        double g = dbToGain(targetDb[tier]) / std::sqrt(best);
        for (size_t i = 0; i < n; ++i) { L[i] *= g; Rr[i] *= g; }
        limit(L, Rr, 0.891);
        // stems get the same treatment level, softly clipped so they never go over
        SpellSound out; out.sr = sr;
        const double stemG = pre * g;
        for (int s = 0; s < NumStems; ++s)
        {
            auto& a = out.sL[(size_t) s]; auto& b = out.sR[(size_t) s];
            a.resize(n); b.resize(n);
            Buf l = stL[(size_t) s], r = stR[(size_t) s]; hp(l); hp(r);
            for (size_t i = 0; i < n; ++i) { a[i] = (float) (std::tanh(l[i] * stemG / 0.891) * 0.891); b[i] = (float) (std::tanh(r[i] * stemG / 0.891) * 0.891); }
        }
        // trim the silent end, fade the last bit
        size_t last = n;
        if (!keepLength)
        {
            double pmax = 1e-9; for (size_t i = 0; i < n; ++i) pmax = std::max(pmax, std::max(std::fabs(L[i]), std::fabs(Rr[i])));
            const double thr = pmax * dbToGain(-55.0);
            while (last > 1 && std::fabs(L[last - 1]) < thr && std::fabs(Rr[last - 1]) < thr) --last;
            last = std::min(n, last + (size_t) (0.02 * sr));
        }
        const size_t fade = std::min(last / 4, (size_t) (0.03 * sr));
        out.L.resize(last); out.R.resize(last);
        for (size_t i = 0; i < last; ++i)
        {
            double f = 1.0; if (!keepLength && i + fade >= last) f = 0.5 + 0.5 * std::cos(kPi * (double) (i + fade - last) / (double) std::max<size_t>(1, fade));
            out.L[i] = (float) (L[i] * f); out.R[i] = (float) (Rr[i] * f);
        }
        for (int s = 0; s < NumStems; ++s) { out.sL[(size_t) s].resize(last); out.sR[(size_t) s].resize(last); }
        return out;
    }
    void limit(Buf& L, Buf& Rr, double ceil)
    {
        const size_t n = L.size(); const int la = std::max(1, (int) (0.003 * sr));
        std::vector<double> need(n, 1.0);
        for (size_t i = 0; i < n; ++i) { const double a = std::max(std::fabs(L[i]), std::fabs(Rr[i])); need[i] = a > ceil ? ceil / a : 1.0; }
        // minimum over the look-ahead window (so gain is already down when the peak comes), then smooth release
        std::vector<double> gmin(n, 1.0);
        for (size_t i = 0; i < n; ++i) { if (need[i] < 1.0) { const size_t s0 = i >= (size_t) la ? i - (size_t) la : 0; for (size_t k = s0; k <= i; ++k) gmin[k] = std::min(gmin[k], need[i]); } }
        double gcur = 1.0; const double rel = std::exp(-1.0 / (0.08 * sr)), att = std::exp(-1.0 / (0.0007 * sr));
        for (size_t i = 0; i < n; ++i)
        {
            const double tgt = gmin[i];
            gcur = tgt < gcur ? tgt + (gcur - tgt) * att : tgt + (gcur - tgt) * rel;
            const double gg = std::min(gcur, tgt);
            L[i] = clampd(L[i] * gg, -ceil, ceil); Rr[i] = clampd(Rr[i] * gg, -ceil, ceil);
        }
    }
};
} // namespace sb
