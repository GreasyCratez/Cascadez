// Cascadez engine measurements: python tools/run_tests.py. Prints what it measures and fails on what must hold.
#include "../src/cz_engine.h"
#include <chrono>
#include <cstdio>
#include <functional>
#include <vector>
using namespace cz;
using V = std::vector<float>;
static const float SR = 44100;
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; }
struct Out { V l, r; };
static Out run(Engine& e, const Settings& s, const V& x, int block = 128, std::function<void(size_t, Settings&)> move = nullptr, const V* xr = nullptr)
{
    Out o; o.l.resize(x.size()); o.r.resize(x.size());
    Settings now = s;
    for (size_t at = 0; at < x.size(); at += size_t(block)) { const int n = int(std::min(x.size() - at, size_t(block))); if (move) move(at, now); e.process(now, &x[at], xr ? &(*xr)[at] : &x[at], &o.l[at], &o.r[at], n); }
    return o;
}
static size_t S(float t) { return size_t(t * SR); }
static float rms(const V& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; i++) s += double(x[i]) * x[i]; return float(std::sqrt(s / double(b - a))); }
static float peak(const V& x, size_t a, size_t b) { float m = 0; for (size_t i = a; i < b; i++) m = std::max(m, std::fabs(x[i])); return m; }
static float db(double x) { return float(20 * std::log10(std::max(x, 1e-12))); }
static double amp(const V& x, double f, size_t a, size_t b) { double c = 0, s = 0, w = 0; for (size_t i = a; i < b; i++) { const double p = 6.283185307179586 * f * double(i) / SR, h = .5 - .5 * std::cos(6.283185307179586 * double(i - a) / double(b - a)); c += h * x[i] * std::cos(p); s += h * x[i] * std::sin(p); w += h; } return 2 * std::sqrt(c * c + s * s) / w; }
static V tone(float f, float a, float sec, float total) { V x(S(total), 0.f); for (size_t i = 0; i < S(sec); i++) { const float t = i / SR; x[i] = a * float(std::sin(6.283185307179586 * f * double(i) / SR)) * std::min(1.f, std::min(t, sec - t) / .005f); } return x; }
static V burst(float total, float len = .05f, float a = .3f) { V x(S(total), 0.f); uint32_t q = 3; for (size_t i = 0; i < S(len); i++) { q = q * 1664525u + 1013904223u; x[i] = a * float(int32_t(q)) / 2147483648.f * std::min(1.f, std::min(float(i), float(S(len) - i)) / 100.f); } return x; }
static V click(float total, float a = .5f) { V x(S(total), 0.f); for (int i = 0; i < 24; i++) x[100 + i] = a * std::sin(3.14159f * i / 24); return x; }
static V drums(float total)
{
    V x(S(total), 0.f); uint32_t q = 5; auto noise = [&] { q = q * 1664525u + 1013904223u; return float(int32_t(q)) / 2147483648.f; };
    const float beat = 60.f / 90;
    for (int k = 0; k * beat * .5f < total; k++)
    {
        const size_t at = S(k * beat * .5f);
        float ph = 0, z = 0;
        for (size_t i = 0; i < S(.25f) && at + i < x.size(); i++)
        {
            const float t = i / SR, n = noise();
            if (k % 8 == 0 || k % 8 == 5) { ph += (48 + 110 * std::exp(-t * 32)) / SR; x[at + i] += .55f * std::sin(6.2832f * ph) * std::exp(-t * 11); }
            if (k % 4 == 2) x[at + i] += .24f * n * std::exp(-t * 22) + .22f * std::sin(6.2832f * 190 * t) * std::exp(-t * 28);
            x[at + i] += .06f * (n - z) * std::exp(-t * 90); z = n;
        }
    }
    return x;
}
// RT60 from the slope of the energy decay curve (Schroeder), between -5 and -25 dB
static float rt60(const V& x, size_t from)
{
    std::vector<double> e(x.size() + 1, 0);
    for (size_t i = x.size(); i-- > from;) e[i] = e[i + 1] + double(x[i]) * x[i];
    size_t a = from, b = from;
    while (a < x.size() && 10 * std::log10(e[a] / e[from] + 1e-30) > -5) a++;
    b = a;
    while (b < x.size() && 10 * std::log10(e[b] / e[from] + 1e-30) > -25) b++;
    return float(b - a) / SR * 3;
}
static Settings wetOnly(int mode) { Settings s; s.mode = mode; s.mix = 0; s.level = 1; s.pre = 0; s.sag = 0; s.tone = .5f; s.drift = .4f; return s; }

int main()
{
    Engine e; e.prepare(SR);
    const char* M[3] = {"Hall", "Spring", "Lofi"};

    std::printf("engage off and dry\n");
    { const V x = drums(2), z = tone(331, .3f, 2, 2); Settings s; s.on = false; e.prepare(SR); Out o = run(e, s, x, 128, nullptr, &z); float m = 0; for (size_t i = 0; i < x.size(); i++) m = std::max({m, std::fabs(o.l[i] - x[i]), std::fabs(o.r[i] - z[i])}); check(m == 0, "switched off: the input, bit for bit");
      s = Settings(); s.mix = 0; s.level = 0; e.prepare(SR); o = run(e, s, x); m = 0; for (size_t i = kLatency; i < x.size(); i++) m = std::max(m, std::fabs(o.l[i] - x[i - kLatency])); std::printf("  dry path: %d samples late, largest difference %.6f\n", kLatency, m); check(m < 1e-3f, "Level 0, Mix 0: the dry signal"); }

    std::printf("the fuzz's delay matches the clean side's\n");
    { const V x = tone(1000, .002f, 1, 1); Settings s; s.level = 0; s.sag = 0; s.drive = 0; s.tone = 1; s.mix = 1; e.prepare(SR); Out o = run(e, s, x); double best = -1e9; int lag = 0; for (int d = 0; d < 40; d++) { double c = 0; for (size_t i = S(.3f); i < S(.6f); i++) c += o.l[i] * x[i - d]; if (c > best) { best = c; lag = d; } } std::printf("  1 kHz through the fuzz: %d samples\n", lag); check(std::abs(lag - kLatency) <= 4, "close to the clean side (the tone filter adds a little)"); }

    std::printf("decay: seconds to -60 dB after a noise burst (setting 0 / 25 / 56 / 80 / 100)\n");
    for (int m = 0; m < 3; m++)
    {
        std::printf("  %-6s", M[m]); bool mono = true; float prev = 0, top = 0, lo = 0;
        for (float d : {0.f, .25f, .56f, .8f, 1.f}) { Settings s = wetOnly(m); s.decay = d; e.prepare(SR); Out o = run(e, s, burst(std::max(4.f, rt60Of(m, d) * 1.2f))); Biq lp, hp; Biq::State a1, a2, b1, b2; lp.set(false, 1400, .7f, SR); hp.set(true, 250, .7f, SR); V y(o.l.size()); for (size_t i = 0; i < y.size(); i++) y[i] = hp.run(b2, hp.run(b1, lp.run(a2, lp.run(a1, o.l[i])))); const float t = rt60(y, S(.05f)); std::printf(" %5.2f (%4.1f)", t, rt60Of(m, d)); mono = mono && t > prev; prev = t; if (d == 0) lo = t; top = t; }
        std::printf("\n"); check(mono && top > 12 && top < 27 && lo < 1.0f, "rises with Decay, short at 0, about 20 s at full");
    }
    std::printf("decay: the screen's seconds against what is measured (at Decay 0 / 25 / 50 / 75 / 100)\n");
    for (int m = 0; m < 3; m++)
    {
        std::printf("  %-6s", M[m]); float worst = 0;
        for (float d : {0.f, .25f, .5f, .75f, 1.f}) { Settings s = wetOnly(m); s.decay = d; e.prepare(SR); Out o = run(e, s, burst(std::max(4.f, rt60Of(m, d) * 1.3f))); Biq lp, hp; Biq::State a1, a2, b1, b2; lp.set(false, 1400, .7f, SR); hp.set(true, 250, .7f, SR); V y(o.l.size()); for (size_t i = 0; i < y.size(); i++) y[i] = hp.run(b2, hp.run(b1, lp.run(a2, lp.run(a1, o.l[i])))); const float t = rt60(y, S(.05f)); worst = std::max(worst, std::fabs(t / rt60Of(m, d) - 1.f)); std::printf("  %.2f/%.2f", t, rt60Of(m, d)); }
        std::printf("   worst %.0f %%\n", worst * 100); check(worst <= .15f, "within 15 % of the screen");
        if (m != Lofi) check(rt60Of(m, 1) > 19.9f, "the screen says 20 s at full");
    }

    std::printf("echo density (share of samples over the local rms; 0.32 = dense noise) at 0.1 / 0.5 / 1.5 s\n");
    for (int m = 0; m < 3; m++) { Settings s = wetOnly(m); e.prepare(SR); Out o = run(e, s, click(3)); std::printf("  %-6s", M[m]); float last = 0; for (float at : {.1f, .5f, 1.5f}) { const size_t a = S(at), b = a + S(.05f); const float r = rms(o.l, a, b); int n = 0; for (size_t i = a; i < b; i++) n += std::fabs(o.l[i]) > r; last = float(n) / (b - a); std::printf(" %.3f", last); } std::printf("\n"); if (m == Hall) check(last > .2f, "the hall ends up dense"); }

    std::printf("stereo: correlation of the two tails\n");
    for (int m = 0; m < 3; m++) { Settings s = wetOnly(m); e.prepare(SR); Out o = run(e, s, burst(2)); double a = 0, b = 0, c = 0; for (size_t i = S(.2f); i < S(1.5f); i++) { a += o.l[i] * o.l[i]; b += o.r[i] * o.r[i]; c += o.l[i] * o.r[i]; } const float r = float(c / std::sqrt(a * b)); std::printf("  %-6s %.2f\n", M[m], r); check(r < .6f, "wide from a mono source"); }

    std::printf("drift: how far a 1 kHz tone is bent in the wet, cents (Drift 0 / 40 / 100)\n");
    for (int m = 0; m < 3; m++)
    {
        std::printf("  %-6s", M[m]); float got[3]; int k = 0;
        for (float d : {0.f, .4f, 1.f})
        {
            Settings s = wetOnly(m); s.drift = d; s.decay = m == Lofi ? 0 : .3f; e.prepare(SR); Out o = run(e, s, tone(1000, .2f, 9.5f, 10));
            // spread of the tone's energy: rms frequency offset in cents over half-second windows
            double worst = 0;
            for (float at = 3; at < 8.5f; at += .5f)
            { double num = 0, den = 0; for (double c = -60; c <= 60; c += 2) { const double a = amp(o.l, 1000 * std::pow(2.0, c / 1200), S(at), S(at + .5f)); num += c * c * a * a * a * a; den += a * a * a * a; } worst = std::max(worst, std::sqrt(num / den)); }
            got[k++] = float(worst); std::printf(" %5.1f", worst);
        }
        std::printf("\n"); check(got[2] > got[0] + 2, "Drift bends the pitch");
    }

    std::printf("spring chirp: when each band of a click first arrives, ms\n");
    { Settings s = wetOnly(Spring); s.decay = .3f; e.prepare(SR); Out o = run(e, s, click(1)); float at[4]; int k = 0;
      for (float f : {400.f, 1500.f, 2800.f, 3800.f}) { Biq b; Biq::State z1, z2; b.set(false, f * 1.12f, 4, SR); Biq h; h.set(true, f / 1.12f, 4, SR); V y(o.l.size()); for (size_t i = 0; i < y.size(); i++) y[i] = h.run(z2, b.run(z1, o.l[i])); const float pk = peak(y, 0, S(.09f)); size_t i = 0; while (i < y.size() && std::fabs(y[i]) < pk * .6f) i++; at[k++] = i / SR * 1000; std::printf("  %4.0f Hz %5.1f", f, at[k - 1]); }
      std::printf("\n"); check(at[3] > at[0] + 4, "the highs arrive after the lows"); }

    std::printf("tone of the wet: dB against 500 Hz at 100 / 2k / 4k / 8k Hz (a burst, first second)\n");
    for (int m = 0; m < 3; m++) { Settings s = wetOnly(m); e.prepare(SR); Out o = run(e, s, burst(1.5f, .3f, .2f)); auto band = [&](double f) { double acc = 0; for (int k = -8; k <= 8; k++) { const double a = amp(o.l, f * (1 + k * .012), 0, S(1.2f)); acc += a * a; } return std::sqrt(acc); }; const double ref = band(500); std::printf("  %-6s %6.1f %6.1f %6.1f %6.1f\n", M[m], db(band(100) / ref), db(band(2000) / ref), db(band(4000) / ref), db(band(8000) / ref)); if (m == Lofi) check(db(band(8000) / ref) < -15, "the buckets are band limited"); }

    std::printf("fuzz: 220 Hz at -14 dB. level (dB against the input) and harmonics 2..5 (dB under the 1st)\n");
    for (float dr : {0.f, .45f, 1.f}) for (float sg : {0.f, .42f, .7f, 1.f})
    { const V x = tone(220, .28f, 2, 2); Settings s; s.level = 0; s.mix = 1; s.drive = dr; s.sag = sg; s.tone = .8f; e.prepare(SR); Out o = run(e, s, x); const size_t a = S(1), b = S(1.9f); const double h1 = amp(o.l, 220, a, b); std::printf("  Drive %3.0f Sag %3.0f: %5.1f dB |", dr * 100, sg * 100, db(rms(o.l, a, b) / rms(x, a, b))); for (int h = 2; h < 6; h++) std::printf(" %6.1f", db(amp(o.l, 220.0 * h, a, b) / h1)); std::printf("\n"); }

    std::printf("sag gate: output level for a quiet-going 220 Hz tone (in dB -> out dB), Drive 45\n");
    for (float sg : {0.f, .42f, .7f, 1.f})
    { std::printf("  Sag %3.0f:", sg * 100); float prevOut = 0, lowRatio = 0; for (float in : {-10.f, -20.f, -30.f, -40.f, -50.f}) { const V x = tone(220, std::pow(10.f, in / 20) * 1.414f, 1.5f, 1.5f); Settings s; s.level = 0; s.mix = 1; s.sag = sg; e.prepare(SR); Out o = run(e, s, x); prevOut = db(rms(o.l, S(.8f), S(1.4f))); std::printf("  %.0f->%.0f", in, prevOut); if (in == -40) lowRatio = prevOut - in; } std::printf("\n"); if (sg == 1) check(lowRatio < -6, "starved: quiet input gates away"); if (sg == 0) check(lowRatio > 6, "fresh battery: quiet input still sings"); }

    std::printf("recovery: a loud hit then a soft tone, output of the soft tone over time (Sag 70)\n");
    { V x = tone(220, .06f, 3, 3); for (size_t i = S(1); i < S(1.2f); i++) x[i] *= 8; Settings s; s.level = 0; s.mix = 1; s.sag = .7f; e.prepare(SR); Out o = run(e, s, x); for (float at : {.9f, 1.22f, 1.4f, 1.8f, 2.5f}) std::printf("  %.2fs %.1f dB", at, db(rms(o.l, S(at), S(at + .08f)))); std::printf("\n"); }

    std::printf("gate edges: largest sample step of a fading tone against its level (Sag 100, hard)\n");
    { V x = tone(110, .3f, 4, 4); for (size_t i = 0; i < x.size(); i++) x[i] *= std::exp(-float(i) / SR * 1.6f); Settings s; s.level = 0; s.mix = 1; s.sag = 1; s.tone = .5f; e.prepare(SR); Out o = run(e, s, x); float worst = 0; for (size_t i = 1; i < x.size(); i++) worst = std::max(worst, std::fabs(o.l[i] - o.l[i - 1])); std::printf("  %.3f (full step would be about the peak, %.2f)\n", worst, peak(o.l, 0, x.size())); check(worst < peak(o.l, 0, x.size()) * .6f, "no jumps"); }

    std::printf("alias: a sine through the fuzz at Drive 70, strongest tone that is not a harmonic (dB under the fundamental)\n");
    { float worstAll = -200; for (float f : {1244.5f, 2489.f, 4978.f, 7040.f}) { const V x = tone(f, .28f, 1.5f, 1.5f); Settings s; s.level = 0; s.mix = 1; s.drive = .7f; s.sag = .2f; s.tone = 1; e.prepare(SR); Out o = run(e, s, x); const double h1 = amp(o.l, f, S(.5f), S(1.4f)); double w = 0; for (double g = 60; g < 16000; g += 11) { bool harm = false; for (int h = 1; h * f < 23000; h++) harm = harm || std::fabs(g - h * f) < 25; if (!harm) w = std::max(w, amp(o.l, g, S(.5f), S(.75f))); } std::printf("  %4.0f Hz: %.1f", f, db(w / h1)); worstAll = std::max(worstAll, db(w / h1)); } std::printf("\n"); check(worstAll < -30, "aliases at least 30 dB down"); }

    std::printf("level over Mode x Amp on a drum loop (dB against bypass), Init settings\n");
    { const V x = drums(8); float lo = 99, hi = -99; for (int m = 0; m < 3; m++) { std::printf("  %-6s", M[m]); for (int a = 0; a < 3; a++) { Settings s; s.mode = m; s.amp = a; s.mix = .42f; s.sag = .48f; s.drive = .55f; s.level = .42f; s.decay = .56f; s.tone = .58f; s.lowKeep = .45f; s.duck = .2f; e.prepare(SR); Out o = run(e, s, x); const float d = db(rms(o.l, S(1), x.size()) / rms(x, S(1), x.size())); std::printf(" %+5.1f (pk %.2f)", d, peak(o.l, 0, x.size())); lo = std::min(lo, d); hi = std::max(hi, d); } std::printf("\n"); } check(hi - lo < 4.5f && hi < 3.5f && lo > -3, "levelled"); }

    std::printf("level against Mix and against Sag (drums, Hall)\n");
    { const V x = drums(8); std::printf("  Mix 0/25/50/75/100:"); for (float mx : {0.f, .25f, .5f, .75f, 1.f}) { Settings s; s.mix = mx; e.prepare(SR); Out o = run(e, s, x); std::printf(" %+.1f", db(rms(o.l, S(1), x.size()) / rms(x, S(1), x.size()))); } std::printf("\n  Sag 0/25/50/75/100 at Mix 100:"); for (float sg : {0.f, .25f, .5f, .75f, 1.f}) { Settings s; s.mix = 1; s.sag = sg; e.prepare(SR); Out o = run(e, s, x); std::printf(" %+.1f", db(rms(o.l, S(1), x.size()) / rms(x, S(1), x.size()))); } std::printf("\n  Level 0/50/100, Mix 0:"); for (float lv : {0.f, .5f, 1.f}) { Settings s; s.mix = 0; s.level = lv; e.prepare(SR); Out o = run(e, s, x); std::printf(" %+.1f", db(rms(o.l, S(1), x.size()) / rms(x, S(1), x.size()))); } std::printf("\n"); }

    std::printf("freeze: 62 s held\n");
    for (int m = 0; m < 3; m++) { V x = drums(64); for (size_t i = S(2); i < x.size(); i++) x[i] = i < S(10) ? 0 : x[i]; Settings s = wetOnly(m); s.decay = .5f; e.prepare(SR); Out o = run(e, s, x, 128, [&](size_t at, Settings& t) { t.freeze = at >= S(2.02f); });
      std::printf("  by 6 s:"); for (int k = 3; k < 63; k += 6) std::printf(" %.2f", db(rms(o.l, S(k), S(k + 6 > 64 ? 64 : k + 6)))); std::printf("\n");
      const float a = db(rms(o.l, S(3), S(9))), b = db(rms(o.l, S(58), S(64))); std::printf("  %-6s 3..6 s %.2f dB, 61..64 s %.2f dB, peak %.2f\n", M[m], a, b, peak(o.l, S(3), S(64))); check(std::fabs(a - b) < 1 && a > -60, "held within 1 dB, new notes not added"); }

    std::printf("it ends: everything up, after the input stops\n");
    for (int m = 0; m < 3; m++) { V x = drums(2); x.resize(S(40), 0.f); Settings s; s.mode = m; s.decay = .6f; s.sag = .3f; s.mix = .6f; s.amp = Raw; s.drive = 1; s.drift = 1; e.prepare(SR); Out o = run(e, s, x); const float t = db(rms(o.l, S(35), S(40))); std::printf("  %-6s after 33 s: %.0f dB\n", M[m], t); check(t < -80, "silent"); }

    std::printf("switching: largest jump in the second difference against standing still (soft 200 Hz)\n");
    { const V x = tone(200, .15f, 5.9f, 6); Settings base; base.depth = 0; auto rough = [&](std::function<void(size_t, Settings&)> mv) { e.prepare(SR); Out o = run(e, base, x, 128, mv); float m = 0; for (size_t i = S(1); i < S(5.8f); i++) m = std::max(m, std::fabs(o.l[i] - 2 * o.l[i - 1] + o.l[i - 2])); return m; };
      const float still = rough(nullptr), raw = std::max(rough([](size_t, Settings& s) { s.amp = Raw; }), rough([](size_t, Settings& s) { s.amp = Dark; }));
      const float hard = rough([](size_t, Settings& s) { s.drive = 1; });
      auto step = [&](const char* n, std::function<void(Settings&, int)> f) { const float m = rough([&](size_t at, Settings& s) { f(s, int(at / 30000)); }); std::printf("  %-8s x%.1f\n", n, m / still); check(m < 3 * (n[0] == 'a' ? raw : n[0] == 'd' ? hard : still), n); };
      step("mode", [](Settings& s, int k) { s.mode = k % 3; }); step("amp", [](Settings& s, int k) { s.amp = k % 3; }); step("engage", [](Settings& s, int k) { s.on = k & 1; }); step("freeze", [](Settings& s, int k) { s.freeze = k & 1; });
      step("mix", [](Settings& s, int k) { s.mix = k & 1; }); step("level", [](Settings& s, int k) { s.level = k & 1; }); step("sag", [](Settings& s, int k) { s.sag = k & 1; }); step("drive", [](Settings& s, int k) { s.drive = k & 1; }); step("keep", [](Settings& s, int k) { s.lowKeep = k & 1; }); step("pre", [](Settings& s, int k) { s.pre = k & 1 ? .2f : .01f; });
      { int last = 0; step("preset", [&](Settings& s, int k) { if (k == last) return; last = k; e.flush(); s.mode = k % 3; s.decay = k & 1 ? .8f : .3f; s.level = k & 1 ? .7f : .3f; }); } }

    std::printf("block size and no stale tail\n");
    { const V x = drums(4); Settings s; s.depth = .5f; s.env = .4f; e.prepare(SR); Out a = run(e, s, x, 512); e.prepare(SR); Out b = run(e, s, x, 37); float m = 0; for (size_t i = 0; i < x.size(); i++) m = std::max(m, std::fabs(a.l[i] - b.l[i])); check(m < 1e-6f, "block size does not change the sound");
      V z = drums(2); z.resize(S(6), 0.f); Settings t = wetOnly(Hall); t.decay = 1; e.prepare(SR); Out o = run(e, t, z, 128, [&](size_t at, Settings& q) { if (at == 128 * 800) { e.flush(); q.decay = .9f; } }); check(peak(o.l, S(3), S(6)) < 1e-3f, "a program pick empties the tank");
      e.prepare(SR); o = run(e, t, z, 128, [&](size_t at, Settings& q) { q.mode = at > S(2.5f) && at < S(3.5f) ? Spring : Hall; }); check(peak(o.l, S(4), S(6)) < 1e-3f, "coming back to a mode: no old tail"); }

    std::printf("modulation reaches its target\n");
    { const V x = drums(4); Settings a; a.mix = .7f; e.prepare(SR); const Out ref = run(e, a, x); for (int tg = 0; tg < 5; tg++) { Settings s = a; s.target = tg; s.depth = .8f; s.rate = 1.3f; e.prepare(SR); Out o = run(e, s, x); double d = 0; for (size_t i = 0; i < x.size(); i++) d += (o.l[i] - ref.l[i]) * double(o.l[i] - ref.l[i]); Settings q = a; q.target = tg; q.env = .8f; e.prepare(SR); Out p = run(e, q, x); double d2 = 0; for (size_t i = 0; i < x.size(); i++) d2 += (p.l[i] - ref.l[i]) * double(p.l[i] - ref.l[i]); std::printf("  target %d: LFO %.1f dB, Env %.1f dB of change\n", tg, db(std::sqrt(d / x.size())), db(std::sqrt(d2 / x.size()))); check(d > 1e-3 && d2 > 1e-3, "audible"); } }

    std::printf("anything at all, at four sample rates\n");
    { uint32_t q = 7; auto rnd = [&] { q = q * 1664525u + 1013904223u; return (q >> 8) / 16777216.f; }; float worst = 0; bool fine = true;
      for (float rate : {22050.f, 44100.f, 48000.f, 96000.f}) { Engine z; z.prepare(rate); Settings s; V l(512), r(512), a(512), b(512);
        for (int k = 0; k < 2500; k++) { if (k % 9 == 0) { s = Settings(); s.mode = int(rnd() * 3); s.amp = int(rnd() * 3); s.mix = rnd(); s.sag = rnd(); s.decay = rnd(); s.drive = rnd(); s.level = rnd(); s.on = rnd() > .1f; s.freeze = rnd() > .85f; s.pre = rnd() * .25f; s.tone = rnd(); s.lowKeep = rnd(); s.duck = rnd(); s.width = rnd() * 2; s.drift = rnd(); s.rate = .02f + rnd() * 20; s.depth = rnd(); s.env = rnd() * 2 - 1; s.shape = int(rnd() * 4); s.target = int(rnd() * 5); s.battery = rnd(); s.kick = rnd(); s.leak = rnd(); s.loop = rnd(); s.bias = rnd(); s.relay = rnd(); s.tail = int(rnd() * 3); s.volume = rnd(); if (rnd() > .7f) z.flush(); }
          const int n = 1 + int(rnd() * 511); for (int i = 0; i < n; i++) { l[i] = (rnd() * 2 - 1) * (k % 50 == 0 ? 8.f : .7f); r[i] = k % 91 == 0 && i == 3 ? NAN : l[i] * .5f; }
          z.process(s, l.data(), r.data(), a.data(), b.data(), n); if (s.on) for (int i = 0; i < n; i++) { fine = fine && std::isfinite(a[i]) && std::isfinite(b[i]); if (k % 9 > 3) worst = std::max(worst, std::fabs(a[i])); } } }
      std::printf("  loudest %.2f\n", worst); check(fine && worst <= 1.f, "finite and below full scale"); }

    std::printf("speed (this computer, one core)\n");
    { const V x = drums(20); for (int k = 0; k < 6; k++) { Settings s; s.mode = k % 3; if (k > 2) { s.amp = Raw; s.depth = .5f; s.sag = 1; s.leak = s.kick = s.loop = s.relay = s.battery = .5f; s.tail = Reverse; } e.prepare(SR); const auto t = std::chrono::steady_clock::now(); run(e, s, x); const double d = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); std::printf("  %-6s %s: %.2f %%\n", M[k % 3], k > 2 ? "everything on" : "stock", d / 20 * 100); } }
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
