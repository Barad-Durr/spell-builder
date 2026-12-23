#pragma once
// Spell Builder: living textures. Noise in 26 bands, each band moving the way the real material moves (see TexTables.h).
#include "SpellDsp.h"
#include "TexTables.h"

namespace sb
{
constexpr int kTexBands = 26;
inline double texFc(int b) { return 45.0 * std::pow(15000.0 / 45.0, (double) b / (kTexBands - 1)); }

struct TexOpt
{
    double pitch = 1.0;                              // moves all bands up / down
    double speed = 1.0;                              // how fast the material moves
    double depth = 1.0;                              // 1 = as measured, more = more contrast (sparser, snappier)
    double lo = 0.0, hi = 1.0e9;                     // only these bands (Hz)
    std::function<double(double)> tilt;              // dB per octave around 1 kHz, over time
    std::function<double(double)> stir;              // -1..1 pushes the liveliness (density) over time
};

inline Buf texture(double sr, double len, int id, const TexOpt& o, Rng& g)
{
    const TexData& D = texData(id);
    const int n = std::max(8, (int) std::lround(len * sr));
    const double cr = 1000.0; const int hop = std::max(1, (int) std::lround(sr / cr)); const int m = n / hop + 3;
    static const double me[11] = { 0.5, 1, 2, 4, 8, 16, 32, 64, 128, 256, 500 };
    // one smooth random process with the given modulation spectrum
    auto process = [&](const float* mod, bool own)
    {
        std::vector<double> z((size_t) m, 0.0); double tot = 0; const int kn = own ? 5 : 10; for (int k = 0; k < kn; ++k) tot += mod[k]; // a band on its own may only drift slowly: fast flutter belongs to all bands together, or it chirps
        for (int k = 0; k < kn; ++k)
        {
            const double rate = std::min(cr * 0.9, std::sqrt(me[k] * me[k + 1]) * 2.2 * o.speed), a = std::sqrt(mod[k] / std::max(1e-6, tot)) * 1.18;
            double p0 = g.gauss(), p1 = g.gauss(), p2 = g.gauss(), p3 = g.gauss(), ph = g.uni();
            for (int i = 0; i < m; ++i)
            {
                ph += rate / cr; while (ph >= 1.0) { ph -= 1.0; p0 = p1; p1 = p2; p2 = p3; p3 = g.gauss(); }
                const double t = ph, t2 = t * t, t3 = t2 * t;
                z[(size_t) i] += a * 0.5 * (2 * p1 + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (3 * p1 - p0 - 3 * p2 + p3) * t3);
            }
        }
        return z;
    };
    static const double zq[7] = { -1.645, -0.674, 0.0, 0.674, 1.282, 1.881, 2.576 };
    std::vector<double> sh[3]; for (auto& s : sh) s = process(D.mod[1], false);
    Buf out((size_t) n, 0.0);
    std::vector<double> env((size_t) m);
    for (int b = 0; b < kTexBands; ++b)
    {
        const double fc = texFc(b) * o.pitch;
        if (fc > sr * 0.42 || fc < 25 || fc < o.lo || fc > o.hi || D.lev[b] < -58) continue;
        double res = 1.0; for (int k = 0; k < 3; ++k) res -= D.load[b][k] * D.load[b][k];
        res = std::sqrt(std::max(0.02, res));
        const auto own = process(D.mod[b < 9 ? 0 : (b < 18 ? 1 : 2)], true);
        const double oct = std::log2(fc / 1000.0); double pw = 0;
        for (int i = 0; i < m; ++i)
        {
            const double t = i / cr;
            double z = res * own[(size_t) i]; for (int k = 0; k < 3; ++k) z += D.load[b][k] * sh[k][(size_t) i];
            if (o.stir) z += 1.3 * o.stir(t);
            double q; const float* Q = D.q[b];
            if (z <= zq[0]) q = Q[0] + (z - zq[0]) * 8.0;
            else if (z >= zq[6]) q = Q[6] + (z - zq[6]) * std::max(2.0, (Q[6] - Q[5]) / (zq[6] - zq[5]));
            else { int k = 0; while (z > zq[k + 1]) ++k; q = Q[k] + (Q[k + 1] - Q[k]) * (z - zq[k]) / (zq[k + 1] - zq[k]); }
            env[(size_t) i] = dbToGain(std::min(26.0, q * o.depth)); pw += env[(size_t) i] * env[(size_t) i];
        }
        const double lev = dbToGain(D.lev[b]) / std::sqrt(pw / m + 1e-12);
        if (o.tilt) for (int i = 0; i < m; ++i) env[(size_t) i] *= dbToGain(clampd(o.tilt(i / cr) * oct, -48.0, 30.0));
        Svf f1, f2; f1.init(sr, fc, 3.6); f2.init(sr, fc, 3.6);
        const double norm = lev * 3.6 * 0.42 / std::sqrt(fc / 1000.0) * std::sqrt(sr / 48000.0);
        for (int w = 0; w < 400; ++w) f2.bpf(f1.bpf(g.bi()));
        for (int i = 0; i < n; ++i)
        {
            const int c = i / hop; const double fr = (double) (i - c * hop) / hop;
            out[(size_t) i] += f2.bpf(f1.bpf(g.bi())) * (env[(size_t) c] + (env[(size_t) c + 1] - env[(size_t) c]) * fr) * norm;
        }
    }
    return out;
}
} // namespace sb
