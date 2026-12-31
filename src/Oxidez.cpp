// Oxidez - a tape that remembers too much: wow and flutter, dropouts, crinkle, noise, filters, one-knob compression,
// a reverb before or after it all, seven touch modes and a four-track looper. The sound is made in ox_engine.h; this file
// is the front panel: parameters, value texts, programs.
//
// in -> looper -> touch mode -> reverb (before) -> noise -> tape -> Crush -> filters -> comp / saturation -> reverb (after)
//    -> Mix with the untouched input -> Level
//
// MIT, (c) 2026 GreasyCratez.
#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "ox_engine.h"

#include <atomic>
#include <cstdio>
#include <initializer_list>
#include <utility>

namespace {
// Order and ids are permanent once released.
enum P {
    pLevel,
    pLow, pMix, pHigh, pComp,  pWow, pFlut, pWowRate, pFlutRate,  pDrop, pCrinkle, pDropRate, pNoise,  pReverb, pT1, pDecay, pT2,
    pPage, pTouch, pOn,
    pMode, pReso, pTrim, pDyn, pNoiseLvl, pDrift, pDuck, pLowKeep, pFidelity, pLoopSync,
    pTrack,                                                    // six per track: rec, volume, speed, reverse, scale, erase
    bFlat = pTrack + 24, bSplice, bHead, bBelt, bBias, bPrint, bGhost, bBend, kCount
};
const char* const kChord[12] = {"Unison", "Octave", "Fifth", "Sus 4", "Minor", "Min 7", "Min 9", "Min 11", "6 / 9", "Maj 9", "Maj 7", "Major"};
const char* const kDivision[6] = {"Full", "1/2", "1/4", "1/8", "1/16", "Random"};
}

class Oxidez : public mpc::Plugin
{
    static mpc::PluginInfo infoForHost()
    {
        mpc::PluginInfo i;
        i.name = "Oxidez"; i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('O', 'x', 'd', 'z');
        i.version = 1000; i.isInstrument = false;
        i.numInputs = i.numOutputs = 2; i.tailSamples = 44100 * 8;
        return i;
    }

    ox::Engine engine;
    float last[kCount]{};
    bool first = true;
    bool armed[4]{};                                           // a track records only after its Rec has been seen off

public:
    Oxidez() : mpc::Plugin(infoForHost())
    {
        auto pc = [this](const char* id, const char* name, int def) { addParam(mpc::intParam(id, name, 0, 100, def, "")); };
        addParam(mpc::floatParam("level", "Level", -24, 12, 0, "", 1));
        pc("low", "Low-pass", 82); pc("mix", "Mix", 100); pc("high", "High-pass", 8); pc("comp", "Comp", 35);
        pc("wow", "Wow", 34); pc("flutter", "Flutter", 22); pc("wow_rate", "Wow Rate", 40); pc("flut_rate", "Flut Rate", 50);
        pc("drops", "Dropouts", 18); pc("crinkle", "Crinkle", 10); pc("drop_rate", "Drop Rate", 35); pc("noise", "Noise", 50);
        pc("reverb", "Reverb", 62); pc("t1", "T1", 50); pc("decay", "Decay", 45); pc("t2", "T2", 50);
        addParam(mpc::choiceParam("page", "Page", {"Tone", "Motion", "Damage", "Touch"}, 0));
        addParam(mpc::boolParam("touch", "Touch", false));
        addParam(mpc::boolParam("on", "Engage", true));
        addParam(mpc::choiceParam("mode", "Mode", {"Carousel", "Brake", "Junker", "Stutter", "Crush", "Rust", "Gaps"}, ox::Brake));
        pc("reso", "Reso", 20);
        pc("trim", "Trim", 50);
        addParam(mpc::choiceParam("dyn", "Dynamics", {"Comp", "Tape"}, 0));
        pc("noise_lvl", "Noise Lvl", 18); pc("drift", "Drift", 0); pc("duck", "Duck", 0); pc("low_keep", "Low Keep", 0);
        addParam(mpc::choiceParam("fidelity", "Fidelity", {"Lo-Fi", "Hi-Fi"}, 0));
        addParam(mpc::boolParam("loop_sync", "Loop Sync", false));
        for (int t = 0; t < 4; t++)
        {
            char id[16], name[16];
            auto n = [&](const char* i, const char* nm) { std::snprintf(id, sizeof id, "%s%d", i, t + 1); std::snprintf(name, sizeof name, "%s %d", nm, t + 1); };
            n("rec", "Rec"); addParam(mpc::boolParam(id, name, false));
            n("vol", "Vol"); addParam(mpc::intParam(id, name, 0, 100, 100, ""));
            n("speed", "Speed"); addParam(mpc::intParam(id, name, 0, 100, 50, ""));
            n("rev", "Rev"); addParam(mpc::boolParam(id, name, false));
            n("scale", "Scale"); addParam(mpc::choiceParam(id, name, {"Smooth", "Semis", "4ths", "5ths", "Octaves"}, 0));
            n("erase", "Erase"); addParam(mpc::boolParam(id, name, false));
        }
        pc("b_flat", "Flat", 0); pc("b_splice", "Splice", 0); pc("b_head", "Head", 0); pc("b_belt", "Belt", 0);
        pc("b_bias", "Bias", 0); pc("b_print", "Print", 0); pc("b_ghost", "Ghost", 0);
        addParam(mpc::boolParam("b_bend", "Bend", false));
        programs();
    }

    void prepare(double rate, int) override { engine.prepare(float(rate)); first = true; }
    void reset() override { engine.reset(); first = true; }

    bool formatValue(int i, float v, std::string& out) override
    {
        char s[32];
        const float x = v * .01f;
        const int mode = getInt(pMode);
        const bool isT1 = i == pT1, isT2 = i == pT2;
        if (i == pLevel) std::snprintf(s, sizeof s, v > .04f ? "+%.1f dB" : v < -.04f ? "%.1f dB" : "0.0 dB", double(v));
        else if (i == pLow || i == pHigh)
        {
            if (i == pLow ? x < .02f : x > .98f) { out = "Silent"; return true; }
            if (i == pLow ? x > .995f : x < .005f) { out = "Open"; return true; }
            const float hz = 20 * std::pow(1000.f, x);
            if (hz < 1000) std::snprintf(s, sizeof s, "%d Hz", int(hz + .5f));
            else std::snprintf(s, sizeof s, "%.1f kHz", double(hz) / 1000);
        }
        else if (i == pWowRate) std::snprintf(s, sizeof s, "%.2f Hz", double(.15f * std::pow(24.f, x)));
        else if (i == pFlutRate) std::snprintf(s, sizeof s, "%.1f Hz", double(4 * std::pow(8.f, x)));
        else if (i == pNoise) std::snprintf(s, sizeof s, "%s", x < .4f ? "Hiss" : x > .6f ? "Crackle" : "Both");
        else if (i == pReverb)
        {
            const float side = x * 2 - 1;
            if (std::fabs(side) <= .02f) { out = "Off"; return true; }
            std::snprintf(s, sizeof s, "%s %d %%", side < 0 ? "Pre" : "Post", int((std::fabs(side) - .02f) / .98f * 100 + .5f));
        }
        else if (i == pDecay && x > .975f) { out = "Endless"; return true; }
        else if (i == pTrim) std::snprintf(s, sizeof s, "%+.1f dB", double((x - .5f) * 12));
        else if (isT1 && mode == ox::Carousel) std::snprintf(s, sizeof s, "%s", kChord[ox::chordIndex(x)]);
        else if (isT2 && mode == ox::Carousel) std::snprintf(s, sizeof s, "%s %d %%", x < .5f ? "Rev" : "Fwd", int((1 - .85f * std::fabs(x * 2 - 1)) * 100 + .5f));
        else if ((isT1 || isT2) && mode == ox::Brake) std::snprintf(s, sizeof s, "%s %.2f s", isT1 ? "Stop" : "Start", double(ox::brakeSeconds(x)));
        else if (isT1 && mode == ox::Junker) std::snprintf(s, sizeof s, "Depth %d", int(v + .5f));
        else if (isT2 && mode == ox::Junker) std::snprintf(s, sizeof s, "Chaos %d", int(v + .5f));
        else if (isT1 && mode == ox::Stutter) std::snprintf(s, sizeof s, "%s", kDivision[ox::divisionZone(x)]);
        else if (isT2 && mode == ox::Stutter) std::snprintf(s, sizeof s, "%s %d %%", x > .5f ? "Resamp" : "Loop", int(std::fabs(x * 2 - 1) * 100 + .5f));
        else if (isT1 && mode == ox::Crush)
        {
            const float hz = ox::crushHz(x);
            if (hz < 1000) std::snprintf(s, sizeof s, "%d Hz", int(hz + .5f));
            else std::snprintf(s, sizeof s, "%.1f kHz", double(hz) / 1000);
        }
        else if (isT2 && mode == ox::Crush) std::snprintf(s, sizeof s, "%d bit", ox::crushBits(x));
        else if (isT1 && mode == ox::Rust) std::snprintf(s, sizeof s, x >= .995f ? "Kept" : "Keep %d %%", int(std::sqrt(x) * 100 + .5f));
        else if (isT2 && mode == ox::Rust)
        {
            float sp = (x - .5f) * 4;
            if (std::fabs(sp) < .04f) { out = "Stopped"; return true; }
            std::snprintf(s, sizeof s, "%s %.2fx", sp < 0 ? "Rev" : "Fwd", double(std::fabs(sp)));
        }
        else if (isT1 && mode == ox::Gaps) std::snprintf(s, sizeof s, "Loss %d", int(v + .5f));
        else if (isT2 && mode == ox::Gaps) std::snprintf(s, sizeof s, x > .98f ? "Frozen" : "Blur %d", int(v + .5f));
        else if (i >= pTrack && i < bFlat && (i - pTrack) % 6 == 2)
        {
            const int scale = getInt(i + 2);
            const float sp = ox::trackSpeed(x, scale);
            if (scale == ox::Smooth) std::snprintf(s, sizeof s, "%.2fx", double(sp));
            else std::snprintf(s, sizeof s, "%+d st", int(std::floor(12 * std::log2(sp) + .5f)));
        }
        else if (i == pPage || i == pTouch || i == pOn || i == pMode || i == pDyn || i == pFidelity || i == pLoopSync || i == bBend) return false;
        else if (i >= pTrack && i < bFlat && (i - pTrack) % 6 != 1) return false;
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
            for (int i = 0; i < kCount; i++) moved += t[i] != last[i];
            if (moved >= 6) engine.newProgram();                   // a program, not a hand
        }
        std::copy(t, t + kCount, last);

        auto x = [&](int i) { return t[i] * .01f; };
        auto on = [&](int i) { return t[i] > .5f; };
        ox::Settings s;
        s.level = std::fabs(t[pLevel]) < .01f ? 1.f : std::pow(10.f, t[pLevel] * .05f);
        s.lowPass = x(pLow); s.mix = x(pMix); s.highPass = x(pHigh); s.comp = x(pComp);
        s.wow = x(pWow); s.flutter = x(pFlut); s.wowRate = x(pWowRate); s.flutRate = x(pFlutRate);
        s.drops = x(pDrop); s.crinkle = x(pCrinkle); s.dropRate = x(pDropRate); s.noise = x(pNoise);
        s.reverb = x(pReverb); s.t1 = x(pT1); s.decay = x(pDecay); s.t2 = x(pT2);
        s.touch = on(pTouch); s.on = on(pOn); s.mode = int(t[pMode] + .5f);
        s.reso = x(pReso); s.trim = x(pTrim); s.saturate = on(pDyn);
        s.noiseLevel = x(pNoiseLvl); s.drift = x(pDrift); s.duck = x(pDuck); s.lowKeep = x(pLowKeep);
        s.hiFi = on(pFidelity); s.loopSync = on(pLoopSync);
        for (int k = 0; k < 4; k++)
        {
            const int b = pTrack + 6 * k;
            if (!on(b)) armed[k] = true;
            else if (first) armed[k] = false;                      // a project saved while recording does not start to record
            s.track[k].rec = on(b) && armed[k];
            s.track[k].volume = x(b + 1); s.track[k].speed = x(b + 2); s.track[k].reverse = on(b + 3);
            s.track[k].scale = int(t[b + 4] + .5f); s.track[k].erase = on(b + 5);
        }
        s.bend = on(bBend);
        s.flat = x(bFlat); s.splice = x(bSplice); s.head = x(bHead); s.belt = x(bBelt); s.bias = x(bBias); s.print = x(bPrint); s.erase = x(bGhost);
        if (ctx.transport.valid)
        {
            if (ctx.transport.tempoValid) s.bpm = ctx.transport.bpm;
            s.playing = ctx.transport.playing && ctx.transport.ppqValid;
            s.ppq = ctx.transport.ppqPos;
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
            if (s.playing) s.ppq += m * s.bpm / (60 * sampleRate());
            at += m;
        }
        first = false;
    }

private:
    using Set = std::initializer_list<std::pair<int, float>>;
    void prog(const char* name, Set set)
    {
        std::vector<float> v(kCount, 0.f);
        const std::pair<int, float> init[] = {{pLow, 82}, {pMix, 100}, {pHigh, 8}, {pComp, 35}, {pWow, 34}, {pFlut, 22}, {pWowRate, 40}, {pFlutRate, 50},
            {pDrop, 18}, {pCrinkle, 10}, {pDropRate, 35}, {pNoise, 50}, {pReverb, 62}, {pT1, 50}, {pDecay, 45}, {pT2, 50}, {pOn, 1}, {pMode, float(ox::Brake)},
            {pReso, 20}, {pTrim, 50}, {pNoiseLvl, 18}};
        for (auto& p : init) v[size_t(p.first)] = p.second;
        for (int t = 0; t < 4; t++) { v[size_t(pTrack + 6 * t + 1)] = 100; v[size_t(pTrack + 6 * t + 2)] = 50; }
        for (auto& p : set) v[size_t(p.first)] = p.second;
        addProgram(name, v);
    }
    void programs();
};

#include "ox_programs.h"

GC_PLUGIN_ENTRY(Oxidez)
