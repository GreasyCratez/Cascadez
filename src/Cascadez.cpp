// Cascadez - a reverb that pours into a fuzz with a dying supply. The sound is made in cz_engine.h; this file is the
// front panel: parameters, programs and the clock.
//
// input -> reverb (Hall | Spring | Lofi) -> clean mix (Level) -+---------------> Mix -> Amp -> Volume
//                                                              +-> fuzz (Drive, Sag) ^
//
// MIT, (c) 2026 GreasyCratez.
#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "cz_engine.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <utility>

namespace {
// Order and ids are permanent once released.
enum P { pVolume, pMode, pAmp, pMix, pSag, pDecay, pDrive, pLevel, pEngage, pPre, pTone, pKeep, pDuck, pRate, pDepth, pShape, pTarget, pEnv,
         pAttack, pRelease, pSync, pFreeze, pWidth, pDrift, bBattery, bKick, bClock, bLoop, bBias, bRelay, bTail, bBend, kCount };
const float kBeats[7] = {0, 8, 4, 2, 1, .5f, .25f};          // quarter notes per turn of the LFO, by Sync choice
}

class Cascadez : public mpc::Plugin
{
    static mpc::PluginInfo infoForHost()
    {
        mpc::PluginInfo i;
        i.name = "Cascadez"; i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('C', 's', 'c', 'z');
        i.version = 1000; i.isInstrument = false;
        i.numInputs = i.numOutputs = 2; i.tailSamples = 44100 * 20;
        return i;
    }

    cz::Engine engine;
    float sr = 44100;
    float last[kCount]{};
    bool first = true;
    std::atomic<int> modeNow{0};                                  // for the Decay text

public:
    Cascadez() : mpc::Plugin(infoForHost())
    {
        addParam(mpc::floatParam("volume", "Volume", -36, 12, 0, "", 1));          // the whole pedal; harmless when the host nudges it
        addParam(mpc::choiceParam("mode", "Mode", {"Hall", "Spring", "Lofi"}, 0));
        addParam(mpc::choiceParam("amp", "Amp", {"Flat", "Murk", "Raw"}, 0));
        addParam(mpc::intParam("mix", "Mix", 0, 100, 42, ""));                      // clean reverb mix .. fuzz
        addParam(mpc::intParam("sag", "Sag", 0, 100, 48, ""));                      // starves the fuzz's supply
        addParam(mpc::intParam("decay", "Decay", 0, 100, 56, ""));
        addParam(mpc::intParam("drive", "Drive", 0, 100, 55, ""));
        addParam(mpc::intParam("level", "Level", 0, 100, 42, ""));                  // dry .. fully wet, into the fuzz
        addParam(mpc::boolParam("engage", "Engage", true));
        addParam(mpc::intParam("pre", "Pre-delay", 0, 250, 18, ""));
        addParam(mpc::intParam("tone", "Tone", 0, 100, 58, ""));                    // on the fuzz
        addParam(mpc::intParam("keep", "Low Keep", 0, 100, 45, ""));                // lows go round the fuzz
        addParam(mpc::intParam("duck", "Duck", 0, 100, 20, ""));
        addParam(mpc::logParam("rate", "Rate", .02f, 20, .35f, "", 2));
        addParam(mpc::intParam("depth", "Depth", 0, 100, 0, ""));
        addParam(mpc::choiceParam("shape", "Shape", {"Sine", "Tri", "Square", "Random"}, 0));
        addParam(mpc::choiceParam("target", "Target", {"Sag", "Drive", "Mix", "Decay", "Tone"}, 0));
        addParam(mpc::intParam("env", "Env", -100, 100, 0, ""));                    // playing opens (+) or closes (-) the target
        addParam(mpc::logParam("attack", "Attack", 1, 500, 12, "", 0));
        addParam(mpc::logParam("release", "Release", 20, 2000, 260, "", 0));
        addParam(mpc::choiceParam("sync", "Sync", {"Free", "2 Bars", "1 Bar", "1/2", "1/4", "1/8", "1/16"}, 0));
        addParam(mpc::boolParam("freeze", "Freeze", false));
        addParam(mpc::intParam("width", "Width", 0, 200, 110, ""));
        addParam(mpc::intParam("drift", "Drift", 0, 100, 40, ""));
        addParam(mpc::intParam("b_battery", "Battery", 0, 100, 0, ""));
        addParam(mpc::intParam("b_kick", "Kick", 0, 100, 0, ""));
        addParam(mpc::intParam("b_clock", "Clock", 0, 100, 0, ""));
        addParam(mpc::intParam("b_loop", "Loop", 0, 100, 0, ""));
        addParam(mpc::intParam("b_bias", "Bias", 0, 100, 0, ""));
        addParam(mpc::intParam("b_relay", "Relay", 0, 100, 0, ""));
        addParam(mpc::choiceParam("b_tail", "Tail", {"Fwd", "Chop", "Rev"}, 0));
        addParam(mpc::boolParam("b_bend", "Bend", false));
        programs();
    }

    void prepare(double rate, int) override { sr = float(rate > 0 ? rate : 44100); engine.prepare(sr); first = true; }
    void reset() override { engine.reset(); first = true; }

    bool formatValue(int i, float v, std::string& out) override
    {
        char s[32];
        // the unit is part of the text: the MPC shows only the text, desktop hosts add the (empty) label
        if (i == pVolume) std::snprintf(s, sizeof s, v > .04f ? "+%.1f dB" : v < -.04f ? "%.1f dB" : "0.0 dB", double(v));
        else if (i == pDecay)
        {
            const float t = cz::rt60Of(getInt(pMode), v * .01f);
            std::snprintf(s, sizeof s, t < 10 ? "%.1f s" : "%.0f s", double(t));
        }
        else if (i == pPre || i == pAttack || i == pRelease) std::snprintf(s, sizeof s, "%d ms", int(v + .5f));
        else if (i == pRate) std::snprintf(s, sizeof s, v < 1 ? "%.2f Hz" : "%.1f Hz", double(v));
        else if (i == pEnv) std::snprintf(s, sizeof s, v >= .5f ? "+%d %%" : "%d %%", int(std::floor(v + .5f)));
        else if (i == pMode || i == pAmp || i == pEngage || i == pShape || i == pTarget || i == pSync || i == pFreeze || i == bTail || i == bBend) return false;
        else std::snprintf(s, sizeof s, "%d %%", int(v + .5f));
        out = s; return true;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numOutputs < 1 || !ctx.outputs) return;
        float t[kCount];
        for (int i = 0; i < kCount; i++) t[i] = get(i);

        if (!first)
        {
            int moved = 0;
            for (int i = 0; i < kCount; i++) moved += i != pEngage && i != pFreeze && t[i] != last[i];
            if (moved >= 4) engine.flush();                          // a program, not a hand: no stale tail
        }
        std::copy(t, t + kCount, last);
        first = false;
        modeNow.store(int(t[pMode] + .5f), std::memory_order_relaxed);

        cz::Settings s;
        s.volume = std::pow(10.f, t[pVolume] * .05f);
        s.mode = int(t[pMode] + .5f); s.amp = int(t[pAmp] + .5f);
        s.mix = t[pMix] * .01f; s.sag = t[pSag] * .01f; s.decay = t[pDecay] * .01f; s.drive = t[pDrive] * .01f; s.level = t[pLevel] * .01f;
        s.on = t[pEngage] > .5f; s.freeze = t[pFreeze] > .5f;
        s.pre = t[pPre] * .001f; s.tone = t[pTone] * .01f; s.lowKeep = t[pKeep] * .01f; s.duck = t[pDuck] * .01f;
        s.width = t[pWidth] * .01f; s.drift = t[pDrift] * .01f;
        s.depth = t[pDepth] * .01f; s.env = t[pEnv] * .01f; s.attack = t[pAttack] * .001f; s.release = t[pRelease] * .001f;
        s.shape = int(t[pShape] + .5f); s.target = int(t[pTarget] + .5f);
        s.rate = t[pRate];
        const int sync = std::max(0, std::min(6, int(t[pSync] + .5f)));
        if (sync > 0 && ctx.transport.valid && ctx.transport.tempoValid && ctx.transport.bpm >= 20 && ctx.transport.bpm <= 400)
            s.rate = float(ctx.transport.bpm / 60.0) / kBeats[sync];
        if (t[bBend] > .5f)
        {
            s.battery = t[bBattery] * .01f; s.kick = t[bKick] * .01f; s.leak = t[bClock] * .01f; s.loop = t[bLoop] * .01f;
            s.bias = t[bBias] * .01f; s.relay = t[bRelay] * .01f; s.tail = int(t[bTail] + .5f);
        }

        // In-place buffers are fine: every frame is read before it is written. Missing channels get a scratch block.
        const float* in[2] = {nullptr, nullptr};
        for (int c = 0; c < 2; c++) if (ctx.inputs && ctx.numInputs > 0) in[c] = ctx.inputs[std::min(c, ctx.numInputs - 1)];
        float zero[64], spare[64];
        for (int at = 0; at < n;)
        {
            const int m = std::min(n - at, 64);
            if (!in[0] || !in[1]) std::fill(zero, zero + m, 0.f);
            engine.process(s, in[0] ? in[0] + at : zero, in[1] ? in[1] + at : zero, ctx.outputs[0] + at,
                           ctx.numOutputs > 1 && ctx.outputs[1] ? ctx.outputs[1] + at : spare, m);
            at += m;
        }
    }

private:
    using Set = std::initializer_list<std::pair<int, float>>;
    void prog(const char* name, Set set)
    {
        std::vector<float> v = {0, 0, 0, 42, 48, 56, 55, 42, 1, 18, 58, 45, 20, .35f, 0, 0, 0, 0, 12, 260, 0, 0, 110, 40, 0, 0, 0, 0, 0, 0, 0, 0};
        for (auto& p : set) v[(size_t)p.first] = p.second;
        addProgram(name, v);
    }
    void programs()
    {
        using namespace cz;
        prog("Init", {});
        // the space first
        prog("Night Falls", {{pDecay, 72}, {pLevel, 52}, {pMix, 30}, {pSag, 40}, {pDrive, 40}, {pTone, 48}, {pDrift, 62}, {pPre, 30}});
        prog("Clean Spillway", {{pMix, 0}, {pDecay, 62}, {pLevel, 46}, {pDrift, 45}, {pDuck, 25}, {pKeep, 0}});
        prog("Cathedral Moss", {{pVolume, -1.8f}, {pMix, 18}, {pDecay, 86}, {pLevel, 58}, {pSag, 30}, {pDrive, 30}, {pPre, 60}, {pWidth, 150}, {pDrift, 55}});
        prog("Seasick Choir", {{pDecay, 74}, {pLevel, 68}, {pMix, 24}, {pDrift, 100}, {pTone, 42}, {pSag, 22}});
        // springs
        prog("Surf Wreck", {{pMode, Spring}, {pDecay, 45}, {pLevel, 48}, {pMix, 30}, {pDrive, 50}, {pSag, 20}, {pTone, 70}});
        prog("Tin Waterfall", {{pMode, Spring}, {pDecay, 68}, {pLevel, 55}, {pMix, 52}, {pSag, 58}, {pDrive, 62}, {pTone, 66}});
        prog("Drip Feed", {{pMode, Spring}, {pDecay, 55}, {pLevel, 62}, {pMix, 0}, {pPre, 45}, {pDuck, 40}, {pKeep, 0}});
        prog("Rusted Anthem", {{pVolume, -0.5f}, {pMode, Spring}, {pDecay, 76}, {pLevel, 40}, {pMix, 70}, {pDrive, 78}, {pSag, 35}, {pAmp, Dark}});
        // lo-fi
        prog("Bucket Brigade", {{pMode, Lofi}, {pDecay, 58}, {pLevel, 45}, {pMix, 25}, {pSag, 30}, {pDrift, 55}});
        prog("Cracked Cassette", {{pMode, Lofi}, {pDecay, 66}, {pLevel, 52}, {pMix, 46}, {pSag, 62}, {pDrive, 48}, {pDrift, 85}, {pTone, 46}});
        prog("Boom Bap Dust", {{pMode, Lofi}, {pDecay, 30}, {pLevel, 34}, {pMix, 34}, {pSag, 55}, {pDrive, 40}, {pKeep, 90}, {pDuck, 30}, {pTone, 50}});
        // fuzz forward
        prog("Dead Battery", {{pMix, 85}, {pSag, 82}, {pDrive, 70}, {pDecay, 46}, {pLevel, 40}, {pKeep, 30}});
        prog("Splutter Kit", {{pMix, 62}, {pSag, 74}, {pDrive, 58}, {pDecay, 34}, {pLevel, 30}, {pKeep, 75}, {pTone, 68}});
        prog("Full Pour", {{pVolume, -1.0f}, {pMix, 100}, {pSag, 18}, {pDrive, 92}, {pDecay, 78}, {pLevel, 55}, {pKeep, 55}, {pTone, 52}});
        prog("Sub Melt", {{pMix, 58}, {pSag, 34}, {pDrive, 66}, {pDecay, 24}, {pLevel, 22}, {pKeep, 100}, {pTone, 62}, {pDuck, 0}});
        prog("Gravel Keys", {{pMix, 48}, {pSag, 26}, {pDrive, 24}, {pDecay, 52}, {pLevel, 40}, {pTone, 46}, {pWidth, 140}});
        // the preamp
        prog("Murk Below", {{pAmp, Dark}, {pMix, 36}, {pSag, 40}, {pDecay, 70}, {pLevel, 50}, {pDrive, 40}});
        prog("Test Bench Scream", {{pVolume, -1.2f}, {pAmp, Raw}, {pMix, 50}, {pSag, 45}, {pDrive, 55}, {pDecay, 40}, {pLevel, 35}, {pTone, 56}});
        // moving
        prog("Tide Gate", {{pDepth, 70}, {pSync, 3}, {pTarget, ToSag}, {pSag, 55}, {pMix, 68}, {pDecay, 60}});
        prog("Hit To Open", {{pEnv, -75}, {pTarget, ToSag}, {pSag, 80}, {pMix, 72}, {pDrive, 62}, {pRelease, 180}, {pDecay, 50}});
        prog("Eighth Note Undertow", {{pDepth, 62}, {pSync, 5}, {pShape, Square}, {pTarget, ToMix}, {pMix, 40}, {pSag, 50}});
        prog("Slow Weather", {{pDepth, 55}, {pRate, .07f}, {pShape, Random}, {pTarget, ToDecay}, {pDecay, 68}, {pLevel, 55}, {pMix, 30}, {pDrift, 70}});
        prog("Swell Bloom", {{pEnv, 85}, {pTarget, ToDrive}, {pDrive, 20}, {pAttack, 120}, {pRelease, 700}, {pMix, 62}, {pDecay, 72}, {pLevel, 58}});
        // bent
        prog("Bent: Flat Cell", {{pVolume, 2.2f}, {bBend, 1}, {bBattery, 72}, {pMix, 70}, {pSag, 50}, {pDecay, 50}});
        prog("Bent: Kicked Tank", {{bBend, 1}, {bKick, 80}, {bClock, 20}, {pMode, Spring}, {pDecay, 62}, {pLevel, 50}, {pMix, 40}});
        prog("Bent: Snake Eats", {{pVolume, -1.3f}, {bBend, 1}, {bLoop, 62}, {pMix, 45}, {pSag, 60}, {pDrive, 40}, {pDecay, 52}, {pLevel, 45}});
        prog("Bent: Backwater", {{pVolume, -4.0f}, {bBend, 1}, {bTail, 2}, {bBias, 45}, {pMix, 35}, {pLevel, 48}, {pDecay, 58}, {pWidth, 140}});
        prog("Bent: Relay Race", {{pVolume, -1.6f}, {bBend, 1}, {bRelay, 82}, {bTail, 1}, {pMix, 55}, {pDrive, 66}, {pSag, 40}, {pDecay, 45}});
    }
};
GC_PLUGIN_ENTRY(Cascadez)
