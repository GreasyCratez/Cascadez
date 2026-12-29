// Renders listening demos (own synthesised drum loop, 808, chords, bass line) through programs: build/demos/*.wav
#include "../src/Cascadez.cpp"
#include <cstdio>
#include <cstring>
#include <string>
static void wav(const std::string& p, const std::vector<float>& l, const std::vector<float>& r)
{
    FILE* f = std::fopen(p.c_str(), "wb"); if (!f) return;
    const uint32_t n = uint32_t(l.size()), d = n * 4, v[11] = {0x46464952, 36 + d, 0x45564157, 0x20746d66, 16, 0x00020001, 44100, 176400, 0x00100004, 0x61746164, d};
    std::fwrite(v, 4, 11, f);
    for (uint32_t i = 0; i < n; i++) { int16_t s[2] = {int16_t(std::max(-1.f, std::min(1.f, l[i])) * 32767), int16_t(std::max(-1.f, std::min(1.f, r[i])) * 32767)}; std::fwrite(s, 2, 2, f); }
    std::fclose(f);
}
int main()
{
    const float sr = 44100, bpm = 90, q = 60 / bpm * sr;
    const size_t N = size_t(q * 16 + 4 * sr);
    std::vector<float> beat(N), keys(N), low(N), bass(N);
    uint32_t rng = 5; auto noise = [&] { rng = rng * 1664525u + 1013904223u; return float(int32_t(rng)) / 2147483648.f; };
    auto add = [&](std::vector<float>& o, float at, float len, auto fn) { const size_t s = size_t(at * q); for (size_t i = 0; i < size_t(len * sr) && s + i < N; i++) o[s + i] += fn(float(i) / sr); };
    for (int bar = 0; bar < 4; bar++)
    {
        for (float k : {0.f, 1.75f, 2.5f}) { float ph = 0; add(beat, bar * 4 + k, .3f, [&](float t) { ph += (48 + 110 * std::exp(-t * 32)) / sr; return .55f * std::sin(6.2832f * ph) * std::exp(-t * 11); }); }
        for (float k : {1.f, 3.f}) add(beat, bar * 4 + k, .22f, [&](float t) { return .26f * noise() * std::exp(-t * 22) + .25f * std::sin(6.2832f * 190 * t) * std::exp(-t * 28); });
        for (int h = 0; h < 8; h++) { float z = 0; add(beat, bar * 4 + h * .5f + (h & 1 ? .06f : 0), .05f, [&](float t) { const float n = noise(), y = n - z; z = n; return .07f * y * std::exp(-t * 90); }); }
        static const float ch[4][4] = {{220, 261.63f, 329.63f, 392}, {174.61f, 220, 261.63f, 329.63f}, {146.83f, 220, 261.63f, 349.23f}, {164.81f, 207.65f, 293.66f, 392}};
        for (float at : {0.f, 1.5f}) for (int v = 0; v < 4; v++) { const float f = ch[bar][v]; add(keys, bar * 4 + at + v * .02f, 1.4f, [&](float t) { return .10f * std::sin(6.2832f * f * t + 1.6f * std::exp(-t * 5) * std::sin(6.2832f * f * t)) * std::min(1.f, t * 300) * std::exp(-t * 2.6f); }); }
        static const float root[4] = {55, 43.65f, 36.71f, 41.2f};
        for (float at : {0.f, 2.5f}) { float ph = 0; add(low, bar * 4 + at, at == 0 ? 1.4f : .8f, [&](float t) { ph += root[bar] * (1 + 1.5f * std::exp(-t * 40)) / sr; return .5f * std::tanh(1.6f * std::sin(6.2832f * ph)) * std::exp(-t * 1.6f) * std::min(1.f, t * 500); }); }
        for (int k = 0; k < 6; k++) { const float f = root[bar] * 2 * (k % 3 == 2 ? 1.5f : 1); float ph = 0; add(bass, bar * 4 + k * .66f, .5f, [&](float t) { ph += f / sr; if (ph > 1) ph -= 1; return .22f * (2 * ph - 1) * std::exp(-t * 6) * std::min(1.f, t * 400); }); }
    }
    static Cascadez g;
    const std::vector<float>* src[4] = {&beat, &low, &keys, &bass}; const char* sn[4] = {"drums", "808", "chords", "bass"};
    for (int i = -1; i < g.numPrograms(); i++)
    {
        const std::string pn = i < 0 ? "Dry" : g.programName(i);
        std::string f = pn; for (char& c : f) if (c == ':' || c == ' ') c = '-';
        for (int s = 0; s < 4; s++)
        {
            const bool want = i < 0 || pn == "Init" || (s == 0 && (i % 3 == 0)) || (s == 2 && (i % 3 == 1)) || (s == 3 && (i % 3 == 2)) || (s == 1 && pn == "Sub Melt");
            const std::vector<float>& in = *src[s];
            std::vector<float> l(N), r(N);
            if (i >= 0)
            {
                g.setProgram(i); g.prepare(sr, 128); g.reset();
                for (size_t at = 0; at + 128 <= N; at += 128)
                {
                    const float* i2[2] = {&in[at], &in[at]}; float* o2[2] = {&l[at], &r[at]};
                    mpc::ProcessContext c; c.inputs = i2; c.outputs = o2; c.numInputs = c.numOutputs = 2; c.numFrames = 128; c.sampleRate = sr;
                    c.transport.valid = c.transport.tempoValid = true; c.transport.bpm = bpm;
                    g.process(c);
                }
            }
            else l = r = in;
            double e = 0, d = 0; float pk = 0; for (size_t k = 0; k < N; k++) { e += l[k] * l[k]; d += in[k] * in[k]; pk = std::max(pk, std::max(std::fabs(l[k]), std::fabs(r[k]))); }
            std::printf("%-22s %-6s %+5.1f dB peak %.2f\n", pn.c_str(), sn[s], 10 * std::log10(e / d + 1e-20), pk);
            if (want) wav("plugins/Cascadez/build/demos/" + f + "_" + sn[s] + ".wav", l, r);
        }
    }
}
