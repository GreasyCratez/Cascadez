// cz_engine.h - Cascadez: a reverb that pours into a fuzz with a dying supply. All the sound, no SDK.
//
// input -> pre-delay -> REVERB (Hall | Spring | Lofi) -> clean mix (Level) --+-----------------------> Mix -> Amp -> Volume
//                                                                           +-> FUZZ (Drive, Sag) --^
//
// Hall   8-line feedback network with four input diffusers a side and a slow, independent drift on every line.
// Spring three springs a side: a delay and a chain of stretched all-passes in a loop, so every click says "boing".
// Lofi   a clocked bucket line at about 14 kHz: companded, three taps, a warbling clock.
// Fuzz   4x oversampled, anti-derivative anti-aliased, asymmetric. Sag lowers and shifts the supply and opens a soft
//        dead zone, so quiet tails break up into sputter instead of muting.
//
// Nothing is allocated after prepare(). MIT, (c) 2026 GreasyCratez.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <vector>

namespace cz {

enum Mode { Hall, Spring, Lofi };
enum Amp { Clean, Dark, Raw };
enum Shape { Sine, Triangle, Square, Random };
enum Target { ToSag, ToDrive, ToMix, ToDecay, ToTone };
enum Tail { Forward, Chop, Reverse };

struct Settings {
    float volume = 1;                                   // linear output gain
    int mode = Hall, amp = Clean;
    float mix = .5f, sag = .3f, decay = .55f, drive = .45f, level = .45f;      // 0..1
    bool on = true, freeze = false;
    float pre = .012f;                                  // s
    float tone = .55f, lowKeep = 0, duck = 0, width = 1, drift = .4f;          // width 0..2
    float rate = .4f, depth = 0, env = 0, attack = .01f, release = .25f;       // Hz, 0..1, -1..1, s, s
    int shape = Sine, target = ToSag;
    float battery = 0, kick = 0, leak = 0, loop = 0, bias = 0, relay = 0;      // BENT (all 0 = stock)
    int tail = Forward;
};

// Decay knob -> seconds to fall 60 dB.
// Nine points at Decay 0, 12.5 .. 100, joined on a log scale
inline float atDecay(const float (&t)[9], float d)
{
    const float p = std::max(0.f, std::min(1.f, d)) * 8.f;
    const int i = std::min(7, int(p));
    return t[i] * std::pow(t[i + 1] / t[i], p - float(i));
}
// Seconds to -60 dB, as the screen says them. Hall and Spring run 0.3 / 0.55 to 20 s; the bucket line is shorter and says so.
inline float rt60Of(int mode, float d)
{
    static const float lofi[9] = {.44f, .65f, .75f, 1.29f, 2.25f, 3.87f, 6.69f, 11.6f, 17.5f};
    return mode == Spring ? .55f * std::pow(36.4f, d) : mode == Lofi ? atDecay(lofi, d) : .3f * std::pow(66.7f, d);
}
// What the loops must be set to so that they measure as rt60Of says (damping, diffusion and dispersion all shorten a tail):
// fitted by measurement, tests/engine_test.cpp holds it to 15 %.
inline float rtDriveOf(int mode, float d)
{
    static const float fit[3][9] = {{.953f, 1.048f, 1.009f, 1.017f, 1.030f, 1.051f, 1.100f, 1.111f, 1.148f},
                                    {1.035f, 1.014f, 1.025f, 1.122f, 1.169f, 1.195f, 1.262f, 1.360f, 1.571f},
                                    {2.515f, 1.635f, 1.339f, 1.085f, 1.168f, 1.278f, 1.390f, 1.559f, 1.613f}};
    const float base = mode == Lofi ? .25f * std::pow(80.f, d) : rt60Of(mode, d);
    return base * atDecay(fit[mode == Spring ? 1 : mode == Lofi ? 2 : 0], d);
}

constexpr int kLatency = 12;                            // samples: the fuzz's two filters; the clean side waits for it

static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float tiny(float x) { return std::fabs(x) < 1e-18f ? 0.f : x; }
static inline float onePole(float hz, float sr) { return 1.f - std::exp(-6.2831853f * hz / sr); }
static inline float soft(float x) { return x / std::sqrt(1.f + x * x); }
static inline float sinT(float ph) { const float x = 2.f * ph - 1.f, y = 4.f * x * (1.f - std::fabs(x)); return -(y * (.775f + .225f * std::fabs(y))); }  // sin(2 pi ph), ph 0..1

struct Rng {
    uint32_t s = 0x1234567u;
    float uni() { s = s * 1664525u + 1013904223u; return float(s >> 8) * (1.f / 16777216.f); }
    float bi() { return uni() * 2.f - 1.f; }
};

// A circular delay line with a power-of-two size.
struct Line {
    std::vector<float> b; uint32_t mask = 0, w = 0;
    void assign(int n) { uint32_t p = 16; while (p < uint32_t(n + 8)) p <<= 1; b.assign(p, 0.f); mask = p - 1; w = 0; }
    void push(float x) { b[w & mask] = x; ++w; }
    float at(int d) const { return b[(w - uint32_t(d)) & mask]; }                     // d >= 1: the d-th last pushed
    float frac(float d) const {                                                        // cubic (Hermite), d >= 2
        const int i = int(d); const float t = d - float(i);
        const float a = at(i - 1), b0 = at(i), c = at(i + 1), e = at(i + 2);
        const float c1 = .5f * (c - a), c2 = a - 2.5f * b0 + 2.f * c - .5f * e, c3 = .5f * (e - a) + 1.5f * (b0 - c);
        return ((c3 * t + c2) * t + c1) * t + b0;
    }
};

struct Diffuser {                                       // Schroeder all-pass
    Line d; int n = 1;
    void assign(int len) { n = std::max(1, len); d.assign(n + 2); }
    float run(float x, float g) { const float z = d.at(n), v = tiny(x - g * z); d.push(v); return z + g * v; }
};

struct Biq {                                            // 2-pole low- or high-pass (transposed form II)
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    void set(bool high, float hz, float q, float sr) {
        const float w = 6.2831853f * clampf(hz, 10.f, .45f * sr) / sr, c = std::cos(w), al = std::sin(w) / (2 * q), n = 1.f / (1 + al);
        b0 = (high ? (1 + c) : (1 - c)) * .5f * n; b1 = (high ? -(1 + c) : (1 - c)) * n; b2 = b0; a1 = -2 * c * n; a2 = (1 - al) * n;
    }
    struct State { float z1 = 0, z2 = 0; };
    float run(State& s, float x) const { const float y = b0 * x + s.z1; s.z1 = tiny(b1 * x - a1 * y + s.z2); s.z2 = tiny(b2 * x - a2 * y); return y; }
};

// ------------------------------------------------------------------------------------------------------------------ Hall
struct HallVerb {
    static constexpr int N = 8;
    Line line[N]; Diffuser dif[2][4];
    float len[N]{}, lp[N]{}, hp[N]{}, g[N]{}, pos[N]{}, step[N]{}, ph[N]{};
    float damp = .5f, hpc = .002f, sr = 44100, makeup = 1;
    void prepare(float rate) {
        sr = rate; const float k = rate / 44100.f;
        static const int L[N] = {1553, 1867, 2161, 2411, 2689, 3001, 3301, 3671}, A[2][4] = {{229, 173, 613, 443}, {241, 181, 601, 461}};
        for (int i = 0; i < N; i++) { len[i] = L[i] * k; line[i].assign(int(len[i] + 420 * k)); }
        for (int c = 0; c < 2; c++) for (int s = 0; s < 4; s++) dif[c][s].assign(int(A[c][s] * k));
        damp = onePole(6200.f, rate); hpc = onePole(20.f, rate);
        const std::complex<float> z1 = std::polar(1.f, -6.2831853f * 400.f / rate);
        const float lpAt = std::abs(damp / (1.f - (1.f - damp) * z1)), hpAt = std::abs((1.f - hpc) * (1.f - z1) / (1.f - (1.f - hpc) * z1));
        makeup = 1.f / (lpAt * hpAt);
        clearState();
    }
    void clearState() { for (int i = 0; i < N; i++) { lp[i] = hp[i] = 0; pos[i] = len[i]; step[i] = 0; ph[i] = i * .137f; line[i].w = 0; } for (auto& c : dif) for (auto& a : c) a.d.w = 0; }
    int buffers(std::vector<float>** out) { int n = 0; for (auto& l : line) out[n++] = &l.b; for (auto& c : dif) for (auto& a : c) out[n++] = &a.d.b; return n; }
    // called every 32 samples
    void control(float rt60, float drift, float freeze) {
        const float depth = drift * 150.f * (sr / 44100.f);
        static const float hz[N] = {.11f, .163f, .217f, .289f, .347f, .419f, .503f, .577f};
        for (int i = 0; i < N; i++) {
            g[i] = std::min(.998f, makeup * std::pow(10.f, -3.f * len[i] / (rt60 * sr))); g[i] += (1.f - g[i]) * freeze;
            ph[i] += hz[i] * 32.f / sr; if (ph[i] >= 1) ph[i] -= 1;
            float want = len[i] + depth * sinT(ph[i]) * (1.f - freeze) * (.5f + .5f * (i & 1 ? 1.f : .7f));
            if (freeze > .999f) want = std::floor(len[i] + .5f);            // whole samples: nothing is lost going round
            step[i] = clampf((want - pos[i]) / 32.f, -.02f, .02f);
            if (freeze > .999f && std::fabs(want - pos[i]) < .02f) { pos[i] = want; step[i] = 0; }
        }
    }
    void run(float inL, float inR, float& outL, float& outR, float freeze) {
        const float open = 1.f - freeze;
        inL *= open; inR *= open;
        for (int s = 0; s < 4; s++) { const float k = s < 2 ? .72f : .62f; inL = dif[0][s].run(inL, k); inR = dif[1][s].run(inR, k); }
        float v[N];
        for (int i = 0; i < N; i++) {
            pos[i] += step[i];
            float x = step[i] == 0 && freeze > .999f ? line[i].at(int(pos[i])) : line[i].frac(pos[i]);
            lp[i] = tiny(lp[i] + damp * (x - lp[i])); x += (lp[i] - x) * open;
            hp[i] = tiny(hp[i] + hpc * (x - hp[i])); x -= hp[i] * open;
            v[i] = x;
        }
        outL = .44f * (v[0] - v[1] + v[2] - v[3] + v[4] - v[5] + v[6] - v[7]);
        outR = .44f * (v[0] + v[1] - v[2] - v[3] + v[4] + v[5] - v[6] - v[7]);
        for (int i = 0; i < N; i++) v[i] *= g[i];
        for (int h = 1; h < N; h <<= 1) for (int i = 0; i < N; i += h << 1) for (int j = i; j < i + h; j++) { const float a = v[j], b = v[j + h]; v[j] = a + b; v[j + h] = a - b; }
        for (int i = 0; i < N; i++) line[i].push(tiny(v[i] * .35355339f + (i & 1 ? inR : inL) * (i & 2 ? -.5f : .5f)));
    }
};

// ------------------------------------------------------------------------------------------------------------------ Spring
struct SpringVerb {
    static constexpr int kSprings = 3, kLanes = 8, kStages = 40, kMaxK = 16;    // lanes 0..2 left, 3..5 right, 2 spare
    Line d[6]; float len[6]{}, g[6]{};
    float z[kStages][kMaxK][kLanes]{}; int zi = 0, K = 5;
    float a[kLanes]{};
    Diffuser splash[2];
    Biq lp, hp; Biq::State l1[6], in1[2]; float dcz[6]{}; float sr = 44100, makeup = 1, dck = .006f;
    float ph = 0, wobStep = 0, wobNow = 0, shelfk = .2f, shelf[2]{};
    void prepare(float rate) {
        sr = rate; const float k = rate / 44100.f;
        static const int L[6] = {1327, 1621, 1949, 1381, 1567, 2017};
        K = std::max(1, std::min(kMaxK, int(rate / 9200.f + .5f)));
        for (int i = 0; i < 6; i++) { len[i] = std::floor(L[i] * k + .5f); d[i].assign(int(len[i] + 64)); a[i] = .68f - .03f * (i % 3); }
        splash[0].assign(int(97 * k)); splash[1].assign(int(83 * k));
        lp.set(false, 5500.f, .6f, rate); shelfk = onePole(1700.f, rate); hp.set(true, 110.f, .7f, rate); dck = onePole(30.f, rate);
        const std::complex<float> z1 = std::polar(1.f, -6.2831853f * 600.f / rate);
        makeup = 1.f / std::abs((lp.b0 + lp.b1 * z1 + lp.b2 * z1 * z1) / (1.f + lp.a1 * z1 + lp.a2 * z1 * z1));
        clearState();
    }
    void clearState() { std::memset(z, 0, sizeof z); zi = 0; for (int i = 0; i < 6; i++) { l1[i] = {}; dcz[i] = 0; d[i].w = 0; } in1[0] = {}; in1[1] = {}; shelf[0] = shelf[1] = 0; for (auto& s : splash) s.d.w = 0; ph = 0; wobNow = wobStep = 0; }
    int buffers(std::vector<float>** out) { int n = 0; for (auto& l : d) out[n++] = &l.b; for (auto& s : splash) out[n++] = &s.d.b; return n; }
    void control(float rt60, float drift, float freeze) {
        for (int i = 0; i < 6; i++) {
            const float T = (len[i] + 70.f * sr / 44100.f) / sr;
            g[i] = std::min(.996f, makeup * std::pow(10.f, -3.f * T / rt60)); g[i] += (1.f - g[i]) * freeze;
        }
        ph += .9f * 32.f / sr; if (ph >= 1) ph -= 1;
        const float want = sinT(ph) * drift * 5.f * (1.f - freeze);
        wobStep = (want - wobNow) / 32.f;
    }
    void run(float inL, float inR, float& outL, float& outR, float freeze) {
        wobNow += wobStep;
        const float open = 1.f - freeze;
        const float in[2] = {hp.run(in1[0], splash[0].run(inL, .5f)), hp.run(in1[1], splash[1].run(inR, .5f))};
        float x[kLanes];
        for (int i = 0; i < 6; i++) x[i] = freeze > .999f ? d[i].at(int(len[i])) : d[i].frac(len[i] + wobNow * (i % 3 == 1 ? -1.f : 1.f));
        x[6] = x[7] = 0;
        for (int j = 0; j < kStages; j++) {
            float* zz = z[j][zi];
            for (int n = 0; n < kLanes; n++) { const float s = zz[n], v = x[n] - a[n] * s; zz[n] = v; x[n] = s + a[n] * v; }
        }
        zi = zi + 1 >= K ? 0 : zi + 1;
        for (int i = 0; i < 6; i++) {
            float y = x[i];
            if (freeze <= .999f) { y = lp.run(l1[i], x[i]); dcz[i] = tiny(dcz[i] + dck * (y - dcz[i])); y -= dcz[i]; y += (x[i] - y) * freeze; }
            d[i].push(tiny(y * g[i] + in[i / 3] * open * .6f));
        }
        float o[2] = {(x[0] - x[1] + x[2]) * .55f, (x[3] - x[4] + x[5]) * .55f};
        for (int c = 0; c < 2; c++) { shelf[c] = tiny(shelf[c] + shelfk * (o[c] - shelf[c])); o[c] += .85f * (o[c] - shelf[c]); }       // the splash
        outL = o[0]; outR = o[1];
    }
};

// ------------------------------------------------------------------------------------------------------------------ Lofi
struct LofiVerb {
    struct Ch {
        std::vector<float> b; int w = 0; float ph = 0, hold = 0, fblp = 0; Biq::State a1, a2, r1, r2;
    } ch[2];
    Biq aa, rc1, rc2;
    float sr = 44100, clk = .32f, g = .5f, wob = 0, wobStep = 0, l1 = 0, l2 = 0, rnd = 0, rndTo = 0;
    int t[2][3]{};
    Rng rng;
    static constexpr float kClock = 14000.f;
    void prepare(float rate) {
        sr = rate;
        for (auto& c : ch) c.b.assign(8192, 0.f);
        static const float main[2] = {.2310f, .1870f};
        for (int c = 0; c < 2; c++) { t[c][2] = int(main[c] * kClock); t[c][1] = int(main[c] * .63f * kClock); t[c][0] = int(main[c] * .36f * kClock); }
        aa.set(false, 3900.f, .75f, rate); rc1.set(false, 4100.f, .54f, rate); rc2.set(false, 4100.f, 1.2f, rate);
        clearState();
    }
    void clearState() { for (auto& c : ch) { c.w = 0; c.ph = 0; c.hold = 0; c.fblp = 0; c.a1 = {}; c.a2 = {}; c.r1 = {}; c.r2 = {}; } l1 = l2 = rnd = rndTo = 0; wob = wobStep = 0; rng.s = 99; }
    int buffers(std::vector<float>** out) { out[0] = &ch[0].b; out[1] = &ch[1].b; return 2; }
    void control(float rt60, float drift, float freeze, float leak) {
        g = std::pow(10.f, -3.f * .231f / rt60); g = std::min(g, .95f); g += (1.f - g) * freeze;
        l1 += .83f * 32.f / sr; if (l1 >= 1) l1 -= 1;
        l2 += 5.3f * 32.f / sr; if (l2 >= 1) l2 -= 1;
        if (rng.uni() < 6.f * 32.f / sr) rndTo = rng.bi();
        rnd += (rndTo - rnd) * .02f;
        float want = drift * (.011f * sinT(l1) + .0022f * sinT(l2) + .008f * rnd);
        if (leak > 0) want -= leak * .22f * std::max(0.f, rnd);                // the clock starves and drops
        wobStep = (want * (1.f - freeze) - wob) / 32.f;
    }
    static float enc(float x) { const float a = std::sqrt(std::fabs(x)), q = float(int(a * 700.f + .5f)) * (1.f / 700.f); return x < 0 ? -q : q; }
    static float dec(float v) { return v * std::fabs(v); }
    void run(float inL, float inR, float& outL, float& outR, float freeze) {
        wob += wobStep;
        float out[2];
        for (int c = 0; c < 2; c++) {
            Ch& h = ch[c];
            float in = aa.run(h.a1, c ? inR : inL);
            h.ph += kClock / sr * (1.f + wob * (c ? -.8f : 1.f));
            while (h.ph >= 1.f) {
                h.ph -= 1.f;
                const int w = h.w;
                const float vT = h.b[(w - t[c][2]) & 8191], vM = h.b[(w - t[c][1]) & 8191], vS = h.b[(w - t[c][0]) & 8191];
                if (freeze > .999f) h.b[w & 8191] = vT;                          // the buckets go round as they are
                else {
                    const float fb = .84f * dec(vT) + .16f * dec(vM);
                    h.fblp = tiny(h.fblp + .75f * (fb - h.fblp));
                    const float u = in * (1.f - freeze) + g * (h.fblp + (fb - h.fblp) * freeze);
                    h.b[w & 8191] = enc(soft(u * .9f) * 1.11f);
                }
                h.w = (w + 1) & 8191;
                h.hold = .95f * dec(vT) + .62f * dec(vM) + .5f * dec(vS);
            }
            float y = rc1.run(h.r1, h.hold); y = rc2.run(h.r2, y);
            out[c] = y;
        }
        outL = out[0]; outR = out[1];
    }
};

// ------------------------------------------------------------------------------------------------------------------ Fuzz
struct Oversample {                                     // 4x up and down with one 49-tap filter
    static constexpr int N = 49;
    float h[N]{};
    void design() {
        auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 24; k++) { t *= x * x / (4.0 * k * k); s += t; } return s; };
        double sum = 0;
        for (int n = 0; n < N; n++) {
            const double m = n - 24, fc = .118, r = m / 24.0;
            const double s = m == 0 ? 2 * fc : std::sin(6.283185307 * fc * m) / (3.141592653589793 * m);
            h[n] = float(s * i0(6.5 * std::sqrt(std::max(0.0, 1 - r * r))) / i0(6.5)); sum += h[n];
        }
        for (float& v : h) v = float(v / sum);
        for (int p = 0; p < 4; p++) for (int k = 0; k < 16; k++) ph[p][15 - k] = p + 4 * k < N ? 4.f * h[p + 4 * k] : 0.f;    // one phase, oldest first
    }
    float ph[4][16]{};
};

struct FuzzCh {
    float up[64]{}, down[128]{}; int u = 0, v = 0;
    float z1 = 0, F1 = 0, Vp1 = 1, Vn1 = 1, hp = 0, dc = 0, dcx = 0, t1 = 0, t2 = 0, lk1 = 0, lk2 = 0;
    float draw = 0, charge = 0, lvl = 0;
    void clear() { *this = FuzzCh(); }
    static float F(float z, float V) { const float q = z / V; return V * V * (q * q / (std::sqrt(1.f + q * q) + 1.f)); }
    // one host sample in, one out. G gain, th dead zone, b bias, Vp / Vn the rails
    float run(const Oversample& os, float x, float G, float th, float b, float Vp, float Vn) {
        up[u & 31] = up[(u & 31) + 32] = x;
        const float* hist = &up[(u & 31) + 32 - 15];
        const float th2 = th * th, th4 = th2 * th2 + 1e-12f;
        const float zb = b * b * b * b * b / (b * b * b * b + th4);                              // where the output rests
        const float rest = zb >= 0 ? Vp * soft(zb / Vp) : Vn * soft(zb / Vn);
        float F0 = F(z1, z1 >= 0 ? Vp : Vn);
        for (int p = 0; p < 4; p++) {
            float acc[4] = {0, 0, 0, 0};
            for (int k = 0; k < 16; k += 4) for (int j = 0; j < 4; j++) acc[j] += os.ph[p][k + j] * hist[k + j];
            const float w = (acc[0] + acc[1] + acc[2] + acc[3]) * G + b;
            const float w2 = w * w, w4 = w2 * w2, z = w4 * w / (w4 + th4);
            const float Fz = F(z, z >= 0 ? Vp : Vn), d = z - z1;
            float y = std::fabs(d) > 2e-3f ? (Fz - F0) / d : (z + z1 >= 0 ? Vp * soft(.5f * (z + z1) / Vp) : Vn * soft(.5f * (z + z1) / Vn));
            z1 = z; F0 = Fz;
            down[v & 63] = down[(v & 63) + 64] = y - rest; ++v;
        }
        ++u;
        // phase 0 of this input sample sits three places back from the newest: that keeps the delay a whole number
        const float* s = &down[((v - 4 - (Oversample::N - 1)) & 63)];
        float acc[4] = {0, 0, 0, 0};
        for (int i = 0; i < 48; i += 4) for (int j = 0; j < 4; j++) acc[j] += os.h[i + j] * s[i + j];
        return acc[0] + acc[1] + acc[2] + acc[3] + os.h[48] * s[48];
    }
};

// ------------------------------------------------------------------------------------------------------------------ the pedal
class Engine {
public:
    void prepare(float rate) {
        sr = clampf(rate, 8000.f, 192000.f);
        hall.prepare(sr); spring.prepare(sr); lofi.prepare(sr); os.design();
        for (auto& p : preL) p.assign(int(.3f * sr) + 16);
        for (auto& p : revBuf) p.assign(int(.62f * sr) + 16);
        kf = onePole(28.f, sr); lkc = onePole(150.f, sr); hpF = onePole(55.f, sr); dcR = 1.f - onePole(18.f, sr);
        darkLp.set(false, 1900.f, .8f, sr); rawHp.set(true, 65.f, .7f, sr);
        reset();
    }
    void reset() {
        hall.clearState(); spring.clearState(); lofi.clearState();
        for (int m = 0; m < 3; m++) { wipe(m); dirty[m] = false; }
        for (auto& p : preL) { std::fill(p.b.begin(), p.b.end(), 0.f); p.w = 0; }
        for (auto& p : revBuf) { std::fill(p.b.begin(), p.b.end(), 0.f); p.w = 0; }
        for (auto& f : fz) f.clear();
        std::memset(clean, 0, sizeof clean); std::memset(low, 0, sizeof low);
        cw = 0; ctl = 0; first = true; cur = 0; gate = 1; flushing = false; wipeAt = 0; wipeBuf = 0;
        inEnv = modEnv = duckEnv = slowEnv = fastEnv = tailEnv = 0; lfo = 0; lfoRnd = lfoFrom = 0; sputPh[0] = 0; sputPh[1] = .37f;
        ampW[0] = 1; ampW[1] = ampW[2] = 0; dk = {}; rh = {}; dk2 = {}; rh2 = {};
        fbL = fbR = 0; frz = 0; relayG = 0; relayT = 0; relayLeft = 0; chopOpen = true; leakPh = 0; frozenComp = 1; preNow = 0; brown = brownT = 0; kickEnv = 0; kickPh = 0; chopPh = 0; chopG = 1; revPos = 0;
        rng.s = 0x5eed; sm = Sm(); mod = 0;
    }
    void flush() { if (!first) flushing = true; }       // a program was picked: fade, empty, fade back in
    float modulation() const { return mod; }

    void process(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n) {
        for (int i = 0; i < n; i++) {
            float xl = inL[i], xr = inR[i];
            if (!(std::fabs(xl) < 32.f)) xl = 0;
            if (!(std::fabs(xr) < 32.f)) xr = 0;
            if (ctl == 0) control(s);
            ctl = (ctl + 1) & 31;

            // glides
            sm.vol += kf * (t.vol - sm.vol); sm.mix += kf * (t.mix - sm.mix); sm.dg += kf * (t.dg - sm.dg); sm.wg += kf * (t.wg - sm.wg);
            sm.lg += kf * (t.lg - sm.lg); sm.th += kf * (t.th - sm.th); sm.sag += kf * (t.sag - sm.sag); sm.mk += kf * (t.mk - sm.mk);
            sm.keep += kf * (t.keep - sm.keep); sm.width += kf * (t.width - sm.width); sm.tone += kf * (t.tone - sm.tone);
            sm.on = clampf(sm.on + (s.on ? onStep : -onStep), 0.f, 1.f);
            const float fzT = s.freeze && !flushing ? 1.f : 0.f;
            frz = clampf(frz + (fzT > frz ? onStep : -onStep) * .25f, 0.f, 1.f);
            const float feed = sm.on;                  // what goes into the pedal fades with the switch

            const float mono = std::max(std::fabs(xl), std::fabs(xr)) * feed;
            inEnv += (mono > inEnv ? .02f : .0006f) * (mono - inEnv); inEnv = tiny(inEnv);
            modEnv += (mono > modEnv ? atk : rel) * (mono - modEnv); modEnv = tiny(modEnv);
            slowEnv += (mono > slowEnv ? .01f : .000012f) * (mono - slowEnv); slowEnv = tiny(slowEnv);

            // ---- into the reverb ----
            preL[0].push(xl * feed); preL[1].push(xr * feed);
            preNow += .0005f * (t.pre - preNow);
            float rl = preL[0].frac(preNow + 2.f) + sm.loop * fbL * std::min(1.f, slowEnv * 6.f);
            float rr = preL[1].frac(preNow + 2.f) + sm.loop * fbR * std::min(1.f, slowEnv * 6.f);
            if (s.kick > 0) {
                fastEnv += (mono > fastEnv ? .05f : .002f) * (mono - fastEnv);
                if (kickEnv < .002f && fastEnv > .06f && rng.uni() < s.kick * .0004f) kickEnv = std::min(1.f, fastEnv * 2.f);
                if (kickEnv > 1e-4f) {
                    kickPh += 74.f / sr; if (kickPh >= 1) kickPh -= 1;
                    const float k = (sinT(kickPh) * .6f + rng.bi() * .5f) * kickEnv * s.kick * 1.3f;
                    rl += k; rr -= k * .8f; kickEnv *= .9985f;
                } else kickEnv = 0;
            }

            float wl = 0, wr = 0;
            if (!dirty[cur]) {
                if (cur == Hall) hall.run(rl, rr, wl, wr, frz);
                else if (cur == Spring) spring.run(rl, rr, wl, wr, frz);
                else lofi.run(rl, rr, wl, wr, frz);
            }
            // fade out for a change of tank, empty it, fade back in
            const bool leaving = s.mode != cur || flushing;
            gate = clampf(gate + (leaving || dirty[cur] ? -gateStep : gateStep), 0.f, 1.f);
            if (gate <= 0.f && leaving) { dirty[cur] = true; cur = std::max(0, std::min(2, s.mode)); flushing = false; wipeBuf = 0; wipeAt = 0; }
            wl *= gate; wr *= gate;

            // ---- bends on the tail ----
            revBuf[0].push(wl); revBuf[1].push(wr);
            if (s.tail == Reverse) {
                const float L = .28f * sr;
                revPos += 1.f; if (revPos >= L) revPos -= L;
                const float p2 = revPos + .5f * L >= L ? revPos - .5f * L : revPos + .5f * L;
                const float a = revPos / L, b = p2 / L, ga = std::min(1.f, 12.f * std::min(a, 1.f - a)), gb = std::min(1.f, 12.f * std::min(b, 1.f - b));
                const float wa = a < .5f ? 2 * a : 2 * (1 - a), wbb = 1.f - wa;
                wl = revBuf[0].at(2 + int(2.f * revPos)) * ga * wa + revBuf[0].at(2 + int(2.f * p2)) * gb * wbb;
                wr = revBuf[1].at(2 + int(2.f * revPos)) * ga * wa + revBuf[1].at(2 + int(2.f * p2)) * gb * wbb;
                wl *= 1.5f; wr *= 1.5f;
            } else if (s.tail == Chop) {
                chopPh += 9.f / sr; if (chopPh >= 1) { chopPh -= 1; chopOpen = rng.uni() > .25f; }
                chopG += .01f * ((chopPh < .5f && chopOpen ? 1.f : 0.f) - chopG);
                wl *= chopG * 1.4f; wr *= chopG * 1.4f;
            }

            // ---- width, duck, clean mix ----
            duckEnv += (mono > duckEnv ? .01f : .00012f) * (mono - duckEnv); duckEnv = tiny(duckEnv);
            const float duck = 1.f - s.duck * std::min(1.f, duckEnv * 7.f);
            const float mid = .5f * (wl + wr), side = .5f * (wl - wr) * sm.width;
            wl = (mid + side) * sm.wg * duck; wr = (mid - side) * sm.wg * duck;

            const float c[2] = {xl * sm.dg + wl, xr * sm.dg + wr};

            // ---- the fuzz on its sagging supply ----
            float d[2];
            for (int k = 0; k < 2; k++) {
                FuzzCh& f = fz[k];
                f.lk1 = tiny(f.lk1 + lkc * (c[k] - f.lk1)); f.lk2 = tiny(f.lk2 + lkc * (f.lk1 - f.lk2));
                float x = c[k] - sm.keep * f.lk2;
                f.hp = tiny(f.hp + hpF * (x - f.hp)); x -= f.hp;
                const float ax = std::min(1.f, std::fabs(x) * 2.5f);
                f.lvl += (std::fabs(x) > f.lvl ? .006f : .000045f) * (std::fabs(x) - f.lvl); f.lvl = tiny(f.lvl);
                f.draw += (ax > f.draw ? .012f : .00035f) * (ax - f.draw); f.draw = tiny(f.draw);
                f.charge += (ax > f.charge ? .002f : .00012f) * (ax - f.charge); f.charge = tiny(f.charge);
                const float S = sm.sag, bias = k ? s.bias : 0.f;
                float V = (1.f - .68f * S) * (1.f - .55f * S * f.draw) * (1.f - brown);
                // a flat battery motor-boats: the supply stutters while there is still something to play
                if (S > .35f) { const float m = (S - .35f) * 1.54f; V *= 1.f - .75f * m * m * std::max(0.f, sinT(sputPh[k])) * std::max(0.f, 1.f - f.draw * 1.4f);
                               sputPh[k] += (17.f + 60.f * f.draw) / sr; if (sputPh[k] >= 1) sputPh[k] -= 1; }
                V = std::max(.05f, V);
                const float th = sm.th * (1.f + 1.6f * f.charge) * (1.f + 2.5f * bias);
                float y = f.run(os, x, sm.lg, th, V * (.1f + .2f * S + .55f * bias) + sm.lg * (.005f + .017f * S) * (1.f - .76f * S * S), V, .68f * V);
                const float o = y - f.dcx + dcR * f.dc; f.dcx = y; f.dc = tiny(o); y = o;
                f.t1 = tiny(f.t1 + sm.tone * (y - f.t1)); f.t2 = tiny(f.t2 + sm.tone * (f.t1 - f.t2));
                d[k] = f.t2 * sm.mk * clampf(std::sqrt(f.lvl * 4.f), .92f, 1.28f);      // the fuzz follows what goes in
            }
            fbL = soft(d[0] * 1.5f); fbR = soft(d[1] * 1.5f);

            // ---- the clean side waits for the fuzz, then Mix ----
            clean[0][cw & 31] = c[0] - sm.keep * fz[0].lk2; clean[1][cw & 31] = c[1] - sm.keep * fz[1].lk2;
            low[0][cw & 31] = sm.keep * fz[0].lk2; low[1][cw & 31] = sm.keep * fz[1].lk2;
            float mixNow = sm.mix;
            if (s.relay > 0) {
                if (--relayLeft <= 0) { relayLeft = int(sr * (.012f + .22f * rng.uni() * (1.1f - s.relay))); relayT = rng.uni() < s.relay * .75f ? (mixNow > .5f ? -1.f : 1.f) : 0.f; }
                relayG += .02f * (relayT - relayG);
                mixNow = clampf(mixNow + relayG, 0.f, 1.f);
            }
            float m[2];
            const uint32_t back = uint32_t(cw - kLatency) & 31u;
            for (int k = 0; k < 2; k++) m[k] = clean[k][back] * (1.f - mixNow) + d[k] * mixNow + low[k][back];
            ++cw;

            // ---- the leaking clock ----
            tailEnv += (std::fabs(wl) + std::fabs(wr) > tailEnv ? .01f : .0003f) * (std::fabs(wl) + std::fabs(wr) - tailEnv); tailEnv = tiny(tailEnv);
            if (s.leak > 0) {
                leakPh += 3150.f * (1.f + lofi.wob * 8.f) / sr; if (leakPh >= 1) leakPh -= 1;
                const float w = sinT(leakPh) * s.leak * std::min(.09f, tailEnv * .5f);
                m[0] += w; m[1] += w;
            }

            // ---- the preamp over everything ----
            for (int a = 0; a < 3; a++) ampW[a] = clampf(ampW[a] + (s.amp == a ? gateStep : -gateStep), 0.f, 1.f);
            float o[2];
            const float sumW = std::max(1e-3f, ampW[0] + ampW[1] + ampW[2]);
            for (int k = 0; k < 2; k++) {
                float y = ampW[0] * m[k];
                if (ampW[1] > 0 || ampW[2] > 0) {
                    float u = m[k];
                    AmpCh& A = k ? rh2 : dk2;
                    A.env += (std::fabs(u) > A.env ? .01f : .0004f) * (std::fabs(u) - A.env); A.env = tiny(A.env);
                    // "dust": a little crackle that lives only where the tail is quiet
                    float dust = 0;
                    if (A.env > .0008f && A.env < .05f && rng.uni() < .006f) dust = rng.bi() * A.env * 1.6f;
                    if (ampW[1] > 0) {
                        const float a = (u + dust) * 7.f, z = a * a * a / (a * a + .012f);
                        float q = shape(A.z1, A.F1, z);
                        q = darkLp.run(k ? rh : dk, q);
                        y += ampW[1] * q * .215f;
                    }
                    if (ampW[2] > 0) {
                        float h = rawHp.run(k ? rawR : rawL, u + dust);
                        const float a = h * 8.f + .12f, z = a * a * a / (a * a + .02f);
                        const float rest = .12f * .12f * .12f / (.12f * .12f + .02f);
                        float q = shape(A.z2, A.F2, z) - soft(rest);
                        y += ampW[2] * q * .27f;
                    }
                }
                o[k] = y / sumW * sm.vol;
                const float av = std::fabs(o[k]);
                if (av > .82f) { const float e = (av - .82f) / .17f; o[k] = std::copysign(.82f + .17f * soft(e), o[k]); }
            }

            if (sm.on <= 0.f) { outL[i] = inL[i]; outR[i] = inR[i]; }
            else if (sm.on >= 1.f) { outL[i] = o[0]; outR[i] = o[1]; }
            else { outL[i] = xl + sm.on * (o[0] - xl); outR[i] = xr + sm.on * (o[1] - xr); }
        }
    }

private:
    struct AmpCh { float env = 0, z1 = 0, F1 = 0, z2 = 0, F2 = 0; };
    struct Sm { float vol = 0, mix = 0, dg = 1, wg = 0, lg = 1, th = 0, sag = 0, mk = 0, keep = 0, width = 1, tone = .5f, on = 1, loop = 0; };
    // soft clip with its anti-derivative: the value between this sample and the last
    static float shape(float& z1, float& F1, float z) {
        const float F = z * z / (std::sqrt(1.f + z * z) + 1.f), d = z - z1;
        const float y = std::fabs(d) > 2e-3f ? (F - F1) / d : soft(.5f * (z + z1));
        z1 = z; F1 = F;
        return y;
    }

    void wipe(int m) { std::vector<float>* b[24]; const int n = buffersOf(m, b); for (int i = 0; i < n; i++) std::fill(b[i]->begin(), b[i]->end(), 0.f); }
    int buffersOf(int m, std::vector<float>** b) { return m == Hall ? hall.buffers(b) : m == Spring ? spring.buffers(b) : lofi.buffers(b); }
    // empties tanks left behind, a slice at a time
    void sweep() {
        int m = -1;
        if (dirty[cur]) m = cur; else for (int k = 0; k < 3; k++) if (dirty[k]) { m = k; break; }
        if (m < 0) return;
        if (m != wipeMode) { wipeMode = m; wipeBuf = 0; wipeAt = 0; }
        std::vector<float>* b[24]; const int n = buffersOf(m, b);
        size_t left = 4096;
        while (left > 0 && wipeBuf < n) {
            const size_t take = std::min(left, b[wipeBuf]->size() - wipeAt);
            std::fill(b[wipeBuf]->begin() + long(wipeAt), b[wipeBuf]->begin() + long(wipeAt + take), 0.f);
            wipeAt += take; left -= take;
            if (wipeAt >= b[wipeBuf]->size()) { ++wipeBuf; wipeAt = 0; }
        }
        if (wipeBuf >= n) {
            if (m == Hall) hall.clearState(); else if (m == Spring) spring.clearState(); else lofi.clearState();
            dirty[m] = false; wipeMode = -1; wipeBuf = 0; wipeAt = 0;
        }
    }

    void control(const Settings& s) {
        if (first) { cur = std::max(0, std::min(2, s.mode)); gate = 1; }
        sweep();
        onStep = 1.f / (.008f * sr); gateStep = 1.f / (.018f * sr);
        atk = 1.f - std::exp(-1.f / (clampf(s.attack, .001f, 2.f) * sr));
        rel = 1.f - std::exp(-1.f / (clampf(s.release, .005f, 4.f) * sr));

        // ---- the modulation: one LFO and one envelope follower, to one place ----
        lfo += clampf(s.rate, .01f, 40.f) * 32.f / sr;
        if (lfo >= 1) { lfo -= std::floor(lfo); lfoFrom = lfoRnd; lfoRnd = rng.bi(); }
        float w = 0;
        if (s.shape == Sine) w = sinT(lfo);
        else if (s.shape == Triangle) w = 1.f - 4.f * std::fabs(lfo - .5f);
        else if (s.shape == Square) w = clampf(sinT(lfo) * 8.f, -1.f, 1.f);
        else { const float u = std::min(1.f, lfo * 4.f); w = lfoFrom + (lfoRnd - lfoFrom) * u * u * (3 - 2 * u); }
        const float e = std::min(1.f, modEnv * 3.f);
        mod = clampf(s.depth * w + s.env * e, -1.f, 1.f);
        float sag = s.sag, drive = s.drive, mix = s.mix, decay = s.decay, tone = s.tone;
        if (s.target == ToSag) sag += .55f * mod; else if (s.target == ToDrive) drive += .55f * mod; else if (s.target == ToMix) mix += .6f * mod;
        else if (s.target == ToDecay) decay += .4f * mod; else tone += .55f * mod;
        sag = clampf(sag, 0.f, 1.f); drive = clampf(drive, 0.f, 1.f); mix = clampf(mix, 0.f, 1.f); decay = clampf(decay, 0.f, 1.f); tone = clampf(tone, 0.f, 1.f);

        // ---- the bent battery ----
        if (s.battery > 0) { if (rng.uni() < 5.f * 32.f / sr) brownT = rng.uni(); brown += (s.battery * (.45f + .5f * brownT) - brown) * .08f; sag = std::min(1.f, sag + s.battery * .45f); }
        else brown = 0;

        const float rt = rt60Of(cur, decay), run = rtDriveOf(cur, decay);
        const float drift = clampf(s.drift, 0.f, 1.f);
        if (!dirty[cur]) {
            if (cur == Hall) hall.control(run, drift, frz);
            else if (cur == Spring) spring.control(run, drift, frz);
            else lofi.control(run, drift, frz, s.leak);
        }

        t.vol = s.volume;
        t.mix = mix;
        const float a = s.level * 1.5707963f;
        // long tails pile up: trim them so Decay changes the length more than the loudness
        static const float trim[3] = {1.25f, 1.08f, 1.28f};
        const float comp = cur == Lofi ? 1.f / (1.f + .5f * decay * decay) : 1.f / std::sqrt(.55f + .28f * std::min(rt, 9.f));
        if (frz < .001f) frozenComp = comp;                        // a frozen tail keeps its level whatever Decay does
        t.dg = s.level >= .999f ? 0.f : std::cos(a);
        t.wg = std::sin(a) * trim[cur] * frozenComp;
        t.lg = 1.4f * std::pow(110.f, drive);
        t.sag = sag;
        t.th = std::pow(sag, 1.6f) * (.016f + .036f * sag) * t.lg;
        // the fuzz is loud whatever the knobs say: bring it to the level of what went in
        t.mk = .232f * (1.f + .55f * sag * sag) / (1.f - .42f * sag) * (1.f + .35f * std::max(0.f, .35f - drive) * 3.f) / (1.f + .18f * drive);
        t.tone = onePole(900.f * std::pow(16.f, tone), sr);
        t.keep = clampf(s.lowKeep, 0.f, 1.f);
        t.width = clampf(s.width, 0.f, 2.f);
        t.pre = clampf(s.pre, 0.f, .25f) * sr;
        sm.loop = s.loop * .9f;
        if (first) { sm = Sm(); sm.vol = t.vol; sm.mix = t.mix; sm.dg = t.dg; sm.wg = t.wg; sm.lg = t.lg; sm.th = t.th; sm.sag = t.sag; sm.mk = t.mk; sm.keep = t.keep;
                     sm.width = t.width; sm.tone = t.tone; sm.on = s.on ? 1.f : 0.f; sm.loop = s.loop * .9f; preNow = t.pre; frz = s.freeze ? 1.f : 0.f;
                     for (int k = 0; k < 3; k++) ampW[k] = s.amp == k ? 1.f : 0.f; first = false; }
    }

    struct Targets { float vol = 1, mix = .5f, dg = 1, wg = 0, lg = 1, th = 0, sag = 0, mk = 1, keep = 0, width = 1, tone = .5f, pre = 0; };
    float sr = 44100;
    HallVerb hall; SpringVerb spring; LofiVerb lofi;
    Oversample os; FuzzCh fz[2];
    Line preL[2], revBuf[2];
    Biq darkLp, rawHp; Biq::State dk, rh, rawL, rawR; AmpCh dk2, rh2;
    Targets t; Sm sm; Rng rng;
    float clean[2][32]{}, low[2][32]{}; uint32_t cw = 0;
    float kf = .005f, lkc = .02f, hpF = .007f, dcR = .997f, onStep = .002f, gateStep = .001f, atk = .01f, rel = .001f;
    int ctl = 0, cur = 0; bool first = true, flushing = false, dirty[3]{}; float gate = 1;
    int wipeMode = -1, wipeBuf = 0; size_t wipeAt = 0;
    float inEnv = 0, modEnv = 0, duckEnv = 0, slowEnv = 0, fastEnv = 0, tailEnv = 0, lfo = 0, lfoRnd = 0, lfoFrom = 0, mod = 0;
    float ampW[3]{1, 0, 0}, sputPh[2]{0, .37f};
    float fbL = 0, fbR = 0, frz = 0, frozenComp = 1, preNow = 0;
    float relayG = 0, relayT = 0, brown = 0, brownT = 0, kickEnv = 0, kickPh = 0, chopPh = 0, chopG = 1, revPos = 0, leakPh = 0;
    int relayLeft = 0; bool chopOpen = true;
};

} // namespace cz
