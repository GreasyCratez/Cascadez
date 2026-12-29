// The front panel: the Decay text, the clock-synced LFO, a preset change dropping the old tail, freeze surviving it,
// odd host shapes. Drives the plugin class itself (host_sim has no tempo).
#include "../src/Cascadez.cpp"
#include <cstdio>
#include <string>
#include <vector>
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; }
struct Rig
{
    Cascadez g; std::vector<float> l; double bpm = 0; unsigned seed = 7;
    Rig() { g.prepare(48000, 128); }
    void set(int i, float v) { g.set(i, v); }
    std::string text(int i) { std::string s; g.formatValue(i, g.get(i), s); return s; }
    void play(float sec, float noise = 0)
    {
        for (int k = int(sec * 48000 / 128); k > 0; k--)
        {
            float a[128]{}, b[128]{};
            for (int i = 0; i < 128; i++) { seed = seed * 1664525u + 1013904223u; a[i] = b[i] = noise * (float(seed >> 8) / 8388608.f - 1.f); }
            const float* in[] = {a, b}; float* out[] = {a, b};
            mpc::ProcessContext c; c.inputs = in; c.outputs = out; c.numInputs = c.numOutputs = 2; c.numFrames = 128; c.sampleRate = 48000;
            if (bpm > 0) { c.transport.valid = c.transport.tempoValid = true; c.transport.bpm = bpm; }
            g.process(c); l.insert(l.end(), a, a + 128);
        }
    }
    double rms(float sec, float noise = 0) { l.clear(); play(sec, noise); double e = 0; for (float v : l) e += double(v) * v; return std::sqrt(e / double(l.size())); }
};
static std::vector<float> lfo(int sync, double bpm, float rate)
{
    Rig q; q.bpm = bpm; q.set(pDepth, 100); q.set(pTarget, 2); q.set(pShape, 2); q.set(pSync, float(sync)); q.set(pRate, rate); q.play(4, .1f); return q.l;
}
static double differ(const std::vector<float>& a, const std::vector<float>& b) { double d = 0; for (size_t i = 0; i < a.size(); i++) d = std::max(d, double(std::fabs(a[i] - b[i]))); return d; }
int main()
{
    std::printf("text\n");
    { Rig q; std::printf("  Decay text: %s\n", q.text(pDecay).c_str()); check(q.text(pDecay).find(" s") != std::string::npos, "Decay reads seconds"); const std::string hall = q.text(pDecay); q.set(pMode, 2); check(q.text(pDecay) != hall, "and follows the Mode"); }
    std::printf("clock\n");
    check(differ(lfo(5, 120, 1.f), lfo(0, 120, 4.f)) < 1e-4, "1/8 at 120 BPM is 4 Hz");
    check(differ(lfo(3, 120, 7.f), lfo(0, 0, 1.f)) < 1e-4, "1/2 at 120 BPM is 1 Hz");
    check(differ(lfo(5, 0, 1.f), lfo(0, 0, 1.f)) < 1e-4, "no tempo from the host: the Rate knob");
    std::printf("a preset change\n");
    { Rig q; q.set(pDecay, 90); q.set(pLevel, 80); q.play(2, .3f); const double before = q.rms(.2f); q.set(pDecay, 40); q.set(pLevel, 30); q.set(pMix, 0); q.set(pSag, 10); q.play(.2f); const double after = q.rms(.5f); std::printf("  tail %.5f, after the change %.7f\n", before, after); check(before > .005 && after < before * .02, "four knobs at once: the old tail is gone"); }
    { Rig q; q.set(pDecay, 90); q.set(pLevel, 80); q.play(2, .3f); const double before = q.rms(.2f); q.set(pDecay, 70); q.play(.2f); check(q.rms(.3f) > before * .2, "one knob keeps it"); }
    std::printf("freeze and bypass\n");
    { Rig q; q.set(pLevel, 70); q.play(1.5f, .3f); q.set(pFreeze, 1); q.play(2); const double a = q.rms(1); q.play(8); const double b = q.rms(1); std::printf("  frozen %.4f, %.4f\n", a, b); check(a > .003 && std::fabs(b / a - 1) < .25, "frozen holds"); q.set(pEngage, 0); q.play(12); check(q.rms(.5f) < a, "bypass lets it go"); }
    std::printf("host shapes\n");
    { Rig q; float a[700]{}, b[700]{}; a[0] = 1; float* out[] = {a, b}; const float* in[] = {a, b}; mpc::ProcessContext c; c.inputs = in; c.outputs = out; c.numInputs = 1; c.numOutputs = 1; c.numFrames = 700; c.sampleRate = 48000; q.g.process(c); bool fin = true; for (float v : a) fin = fin && std::isfinite(v); check(fin, "mono, 700 frames"); c.inputs = nullptr; c.numInputs = 0; c.numOutputs = 2; q.g.process(c); check(true, "no input at all"); }
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
