// Oxidez tests: python tools/run_tests.py. Drives the plugin class itself, prints what it measures, fails on what must hold.
#include "mpc_plugin.h"
#include "../src/gc_preset_report.h"
#undef GC_PLUGIN_ENTRY
#define GC_PLUGIN_ENTRY(C)
#include "../src/Oxidez.cpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

using V = std::vector<float>;
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; }
static const float SR = 48000;

struct Rig
{
    Oxidez g;
    double bpm = 0, ppq = 0;
    int block = 128;
    double worst = 0;
    Rig() { g.prepare(SR, 512); }
    void set(int i, float v) { g.set(i, v); }
    // everything that moves by itself, off
    Rig& still()
    {
        for (int i : {pWow, pFlut, pDrop, pCrinkle, pNoiseLvl, pComp, pHigh}) set(i, 0);
        set(pLow, 100); set(pReverb, 50);
        return *this;
    }
    void play(const V& inL, const V& inR, V& outL, V& outR, std::function<void(size_t)> move = nullptr)
    {
        outL.resize(inL.size()); outR.resize(inL.size());
        for (size_t at = 0; at < inL.size(); at += size_t(block))
        {
            const int n = int(std::min(inL.size() - at, size_t(block)));
            if (move) move(at);
            const float* in[] = {&inL[at], &inR[at]}; float* out[] = {&outL[at], &outR[at]};
            mpc::ProcessContext c; c.inputs = in; c.outputs = out; c.numInputs = c.numOutputs = 2; c.numFrames = n; c.sampleRate = SR;
            if (bpm > 0) { c.transport.valid = c.transport.tempoValid = c.transport.ppqValid = c.transport.playing = true; c.transport.bpm = bpm; c.transport.ppqPos = ppq; ppq += n * bpm / (60.0 * SR); }
            const auto t = std::chrono::steady_clock::now();
            g.process(c);
            worst = std::max(worst, std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count());
        }
    }
    V run(const V& x, std::function<void(size_t)> move = nullptr) { V l, r; play(x, x, l, r, move); return l; }
};

static V sine(float f, float a, float sec) { V x(size_t(sec * SR)); for (size_t i = 0; i < x.size(); i++) x[i] = a * std::sin(6.2831853f * f * float(i) / SR) * std::min({1.f, float(i) / 480, float(x.size() - 1 - i) / 480}); return x; }
static V quiet(float sec) { return V(size_t(sec * SR), 0.f); }
static V burst(float f, float a, float len, float total) { V x = quiet(total); for (size_t i = 0; i < size_t(len * SR); i++) { const float t = i / SR; x[i] = a * std::sin(6.2831853f * f * t) * std::min(1.f, std::min(t, len - t) / .005f); } return x; }
static float rms(const V& x, double a, double b) { double s = 0; const size_t i0 = size_t(a * SR), i1 = std::min(x.size(), size_t(b * SR)); for (size_t i = i0; i < i1; i++) s += double(x[i]) * x[i]; return float(std::sqrt(s / double(std::max<size_t>(1, i1 - i0)))); }
static float db(float x) { return 20 * std::log10(std::max(x, 1e-12f)); }
static float peak(const V& x) { float m = 0; for (float v : x) m = std::max(m, std::fabs(v)); return m; }

// pitch of a 1 kHz tone, cycle by cycle, in cents
static V cents(const V& y, float from)
{
    V c; double last = -1;
    for (size_t i = size_t(from * SR) + 1; i < y.size(); i++)
        if (y[i - 1] < 0 && y[i] >= 0)
        {
            const double t = double(i) - double(y[i]) / double(y[i] - y[i - 1]);
            if (last > 0 && t - last > 20 && t - last < 400) c.push_back(float(1200 * std::log2(SR / (t - last) / 1000)));
            last = t;
        }
    return c;
}

// the largest share of the wobble's energy that one frequency holds: a sine would be near 1
static float lineShare(const V& c, float rate)
{
    V d; for (size_t i = 0; i + 64 <= c.size(); i += 64) { float s = 0; for (int k = 0; k < 64; k++) s += c[i + size_t(k)]; d.push_back(s / 64); }
    double total = 0, best = 0; const int n = int(d.size());
    float mean = 0; for (float v : d) mean += v; mean /= std::max(1, n);
    std::vector<double> p;
    for (int k = 1; k < n / 2; k++) { double a = 0, b = 0; for (int i = 0; i < n; i++) { const double w = 6.283185307 * k * i / n; a += (d[size_t(i)] - mean) * std::cos(w); b += (d[size_t(i)] - mean) * std::sin(w); } p.push_back(a * a + b * b); total += a * a + b * b; }
    for (size_t k = 0; k + 2 < p.size(); k++) best = std::max(best, p[k]);
    (void)rate;
    return total > 0 ? float(best / total) : 0;
}

static float toneGain(std::function<void(Rig&)> set, float f, float a = .1f)
{
    Rig r; r.still(); set(r);
    const V x = sine(f, a, 2), y = r.run(x);
    auto amp = [f](const V& v) { double c = 0, q = 0; for (size_t i = size_t(SR); i < size_t(1.9f * SR); i++) { const double w = 6.283185307 * f * double(i) / SR; c += v[i] * std::cos(w); q += v[i] * std::sin(w); } return float(std::sqrt(c * c + q * q)); };
    return db(amp(y) / amp(x));
}

// lone steps: a second difference far above its neighbourhood
// `shape` (optional) collects every sample that stands out from its neighbours, however quiet; `own` excuses a step
// whose exact sample already stands out like that with the settings standing still: it is the sound's own shape
// (a Junker event, say), only louder for a moment while a level control is on its way.
static int clicks(const V& y, size_t from, float* worstRatio, std::vector<char>* shape = nullptr, const std::vector<char>* own = nullptr)
{
    V d(y.size(), 0.f);
    for (size_t i = 2; i < y.size(); i++) d[i] = std::fabs(y[i] - 2 * y[i - 1] + y[i - 2]);
    int n = 0;
    for (size_t i = std::max<size_t>(from, 222); i + 222 < y.size(); i++)
    {
        if (d[i] < (shape ? .0002f : .0006f) || (own && (*own)[i])) continue;
        V w(d.begin() + long(i - 220), d.begin() + long(i + 220));
        std::nth_element(w.begin(), w.begin() + 220, w.end());
        const float ratio = d[i] / std::max(w[220], 1e-6f);
        if (ratio > 6 && shape) (*shape)[i] = 1;
        else if (ratio > 6) { n++; if (worstRatio) *worstRatio = std::max(*worstRatio, ratio); i += 200; }
    }
    return n;
}

// every byte asked of the heap, so the memory figure is measured rather than worked out
static size_t gAsked = 0;
void* operator new(std::size_t n) { gAsked += n; if (void* p = std::malloc(n ? n : 1)) return p; std::abort(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

int main()
{
    std::printf("memory\n");
    for (float sr : {44100.f, 48000.f, 96000.f})
    {
        const size_t before = gAsked; std::unique_ptr<Oxidez> g(new Oxidez); g->prepare(sr, 512); const double mb = double(gAsked - before) / 1048576;
        std::printf("  %.0f Hz: %.1f MB\n", sr, mb); check(mb < 48, "inside the 48 MB budget");
    }
    std::printf("bypass and dry\n");
    { Rig r; r.set(pOn, 0); const V x = sine(220, .5f, 1); V l, q; r.play(x, x, l, q); float m = 0; for (size_t i = 0; i < x.size(); i++) m = std::max(m, std::fabs(l[i] - x[i])); check(m == 0, "Engage off: the input, bit for bit"); }
    { Rig r; r.set(pMix, 0); const V x = sine(220, .5f, 1); const V y = r.run(x); float m = 0; for (size_t i = 0; i < x.size(); i++) m = std::max(m, std::fabs(y[i] - x[i])); check(m == 0, "Mix 0: the input, bit for bit"); }

    std::printf("wow and flutter: pitch in cents (99th percentile), share of the busiest line\n");
    for (int which = 0; which < 2; which++) for (float depth : {35.f, 100.f}) for (float rate : {10.f, 50.f, 90.f})
    {
        Rig r; r.still(); r.set(which ? pFlut : pWow, depth); r.set(which ? pFlutRate : pWowRate, rate);
        const V y = r.run(sine(1000, .2f, 90)); V c = cents(y, 1); V a = c; for (float& v : a) v = std::fabs(v); std::sort(a.begin(), a.end());
        const float p = a[a.size() * 99 / 100], share = lineShare(c, rate);
        std::printf("  %s depth %3.0f rate %2.0f: %5.1f cents, line %.2f\n", which ? "flutter" : "wow    ", depth, rate, p, share);
        if (depth == 100) check(p > 5 && p < 130 && share < .5f, "audible, musical and not a sine");
    }

    std::printf("dropouts and crinkle\n");
    { Rig r; r.still(); r.set(pDrop, 100); r.set(pDropRate, 80); const V x = sine(1000, .2f, 20); V l, q; r.play(x, x, l, q);
      float lo = 1, both = 0; int n = 0, nl = 0;
      for (double t = 1; t < 19.9; t += .02) { const float a = rms(l, t, t + .02) / .1414f, b = rms(q, t, t + .02) / .1414f; lo = std::min(lo, a); n++; nl += a < .7f; both += (a < .7f && b < .7f); }
      V c = cents(l, 1); float mn = 0, mx = 0; for (float v : c) { mn = std::min(mn, v); mx = std::max(mx, v); }
      std::printf("  left is down %.0f %% of the time (both sides together %.0f %%), floor %.1f dB, pitch %+.0f / %+.0f cents\n", 100.f * nl / n, 100.f * both / n, db(lo), mn, mx);
      check(nl > 5 && both < .7f * nl && mn < -15 && mx > 15, "they dive, catch up, and each side has its own"); }
    { Rig r; r.still(); r.set(pCrinkle, 100); const V x = sine(1000, .2f, 6); V l, q; r.play(x, x, l, q); float d = 0; for (size_t i = size_t(SR); i < l.size(); i++) d = std::max(d, std::fabs(l[i] - q[i])); check(d > .02f && rms(l, 1, 6) < .13f, "crinkle takes short bites, left and right apart"); }

    std::printf("filters and compressor\n");
    { auto lp = [](Rig& r) { r.set(pLow, 56.6f); r.set(pReso, 0); }; const float a = toneGain(lp, 4000), b = toneGain(lp, 8000); std::printf("  low-pass near 1 kHz: %.1f dB at 4k, %.1f at 8k\n", a, b); check(a - b > 21 && a - b < 30, "24 dB an octave");
      auto hp = [](Rig& r) { r.set(pHigh, 56.6f); r.set(pReso, 0); }; const float c = toneGain(hp, 250), d = toneGain(hp, 125); std::printf("  high-pass: %.1f dB at 250, %.1f at 125\n", c, d); check(c - d > 21 && c - d < 27, "24 dB an octave");
      check(toneGain([](Rig& r) { r.set(pLow, 0); }, 200) < -60 && toneGain([](Rig& r) { r.set(pHigh, 100); }, 2000) < -60, "the closed ends are silent");
      std::printf("  comp, out for in at -36 / -24 / -12 / -3 dB:\n");
      for (float k : {0.f, 35.f, 70.f, 100.f}) { std::printf("    %3.0f:", k); for (float lv : {-36.f, -24.f, -12.f, -3.f}) std::printf(" %6.1f", lv + toneGain([k](Rig& r) { r.set(pComp, k); }, 500, std::pow(10.f, lv / 20))); std::printf("\n"); }
      std::printf("  tape saturation at 100: %.1f dB for a -12 dB tone\n", toneGain([](Rig& r) { r.set(pDyn, 1); r.set(pComp, 100); }, 500, .25f)); }

    std::printf("brake: seconds to stop and to start again\n");
    for (float v : {0.f, 50.f, 100.f})
    {
        Rig r; r.still(); r.set(pT1, v); r.set(pT2, v); const float sec = .1f * std::pow(100.f, v / 100);
        const V x = sine(1000, .2f, 1 + 2 * sec + 2); const V y = r.run(x, [&](size_t at) { r.set(pTouch, at > size_t(SR) && at < size_t((1 + sec + .5f) * SR) ? 1.f : 0.f); });
        double stopped = 0; for (double t = 1; t < 1 + sec + .5; t += .002) if (rms(y, t, t + .004) < .004f) { stopped = t - 1; break; }
        const float back = rms(y, 1 + 2 * sec + 1.2, 1 + 2 * sec + 1.8) / .1414f;
        std::printf("  set %.2f s: silent after %.2f s, %.2f of its level again after the start\n", sec, stopped, back);
        check(stopped > sec * .8f && stopped < sec * 1.05f + .03f && back > .9f, "as set, and it comes back");
    }

    std::printf("stutter at 120 BPM\n");
    for (int z = 0; z < 5; z++)
    {
        Rig r; r.still(); r.bpm = 120; r.set(pMode, ox::Stutter); r.set(pT1, (z + .5f) * 100 / 6); r.set(pT2, 0);
        V x = quiet(4); uint32_t q = 5; for (float& v : x) { q = q * 1664525u + 1013904223u; v = ((q >> 8) / 16777216.f - .5f) * .4f; }
        const V y = r.run(x, [&](size_t at) { r.set(pTouch, at >= size_t(1.1f * SR) ? 1.f : 0.f); });
        const int d = 24000 >> z; double e = 0, s = 0; for (size_t i = size_t(2.6f * SR); i < size_t(3.4f * SR); i++) { e += std::pow(y[i] - y[i - size_t(d)], 2); s += std::pow(y[i], 2); }
        std::printf("  division %d: repeats every %d samples, difference %.1f dB\n", 1 << z, d, 10 * std::log10(e / s + 1e-20));
        check(e / s < 1e-4, "the repeat is exact to the sample");
    }

    std::printf("looper\n");
    { Rig r; r.still(); r.set(pMix, 0);
      r.set(pMix, 100);
      const size_t on = 48000, off = 48000 + 61952;                           // whole blocks
      V x = quiet(8); for (size_t i = on; i < off; i++) x[i] = .3f * std::sin(6.2831853f * 500 * i / SR);
      for (size_t i = 0; i < 96; i++) x[on + 4000 + i] = .9f * std::sin(3.14159f * float(i) / 96);
      const V y = r.run(x, [&](size_t at) { r.set(pTrack, at >= on && at < off ? 1.f : 0.f); });
      std::vector<size_t> hits; for (size_t i = off; i < y.size(); i++) if (y[i] > .5f) { hits.push_back(i); i += 1000; }
      if (hits.size() >= 3) std::printf("  recorded %zu samples, the mark comes back every %zu, %zu\n", off - on, hits[1] - hits[0], hits[2] - hits[1]);
      check(hits.size() >= 3 && hits[1] - hits[0] == off - on && hits[2] - hits[1] == off - on, "the loop is as long as the take, to the sample"); }
    for (float sp : {0.f, 100.f})
    { Rig r; r.still(); const V x = sine(500, .3f, 4); r.run(quiet(.1f)); r.run(x, [&](size_t at) { r.set(pTrack, at < size_t(SR) ? 1.f : 0.f); });
      r.set(pTrack + 2, sp); V c = cents(r.run(quiet(3)), 1); float m = 0; for (float v : c) m += v; m /= std::max<size_t>(1, c.size());
      check(c.size() > 100, "the take plays");
      std::printf("  Speed %3.0f: a 500 Hz take plays at %.0f Hz\n", sp, 1000 * std::pow(2.f, m / 1200)); check(std::fabs(1000 * std::pow(2.f, m / 1200) - (sp ? 1000 : 250)) < 4, "half and double speed"); }
    { Rig r; r.still(); const V x = sine(500, .5f, 1); r.run(quiet(.1f)); r.run(x, [&](size_t at) { r.set(pTrack, at < size_t(.5f * SR) ? 1.f : 0.f); });
      r.set(pTrack, 1); const V y = r.run(sine(500, .9f, 30)); check(peak(y) < 2.9f, "30 s of overdub at full level stays bounded");
      r.set(pTrack, 0); r.run(quiet(1)); r.set(pTrack + 5, 1); r.run(quiet(.2f)); check(peak(r.run(quiet(1))) < 1e-4f, "Erase empties the track"); }

    std::printf("chord loop\n");
    { Rig r; r.still(); r.set(pMode, ox::Carousel); r.set(pT1, 30); r.set(pT2, 75);
      r.run(sine(220, .3f, 3), [&](size_t at) { r.set(pTouch, at < size_t(2 * SR) ? 1.f : 0.f); });
      const V y = r.run(quiet(10)); std::printf("  10 s after the take: %.1f dB, peak %.2f\n", db(rms(y, 5, 10)), peak(y)); check(rms(y, 5, 10) > .03f && peak(y) < .95f, "it goes on playing");
      r.set(pTouch, 1); r.run(quiet(.1f)); r.set(pTouch, 0); r.run(quiet(.1f)); r.set(pTouch, 1); r.run(quiet(.1f)); r.set(pTouch, 0); r.run(quiet(1)); check(rms(r.run(quiet(2)), 0, 2) < 1e-4f, "two quick taps erase it"); }

    std::printf("rust: 50 passes over a 0.5 s loop with everything up\n");
    for (float keep : {50.f, 100.f})
    {
        Rig r; r.set(pMode, ox::Rust); r.set(pT1, keep); r.set(pT2, 75); r.set(pComp, 100); r.set(pReverb, 20); r.set(pDecay, 70); r.set(pLow, 80); r.set(pReso, 100); r.set(pWow, 60); r.set(pDrop, 60);
        r.run(sine(330, .5f, .5f), [&](size_t) { r.set(pTouch, 1); });
        r.set(pTouch, 0); r.run(quiet(.2f)); r.set(pTouch, 1);
        const V a = r.run(quiet(5)), b = r.run(quiet(20));
        std::printf("  keep %3.0f: %.1f dB early, %.1f dB after 50 passes, peak %.2f\n", keep, db(rms(a, 1, 5)), db(rms(b, 16, 20)), std::max(peak(a), peak(b)));
        check(peak(b) < 1.5f && std::isfinite(rms(b, 0, 20)), "bounded");
    }

    std::printf("gaps\n");
    for (int hi = 0; hi < 2; hi++)
    {
        Rig r; r.still(); r.set(pMode, ox::Gaps); r.set(pT1, 0); r.set(pT2, 0); r.set(pFidelity, float(hi)); r.set(pTouch, 1);
        V x = quiet(2); x[48000] = .5f; const V y = r.run(x); size_t k = 0; for (size_t i = 0; i < y.size(); i++) if (std::fabs(y[i]) > std::fabs(y[k])) k = i;
        const int lat = hi ? 4096 + 1024 : 1024 + 256;
        Rig d; d.still(); d.set(pMode, ox::Gaps); d.set(pMix, 0); d.set(pFidelity, float(hi)); d.set(pTouch, 1); const V z = d.run(x); size_t m = 0; for (size_t i = 0; i < z.size(); i++) if (std::fabs(z[i]) > std::fabs(z[m])) m = i;
        std::printf("  %s: wet late by %d, dry late by %d (frame + hop = %d), an impulse peaks at %.1f dB\n", hi ? "Hi-Fi" : "Lo-Fi", int(k) - 48000, int(m) - 48000, lat, db(std::fabs(y[k]) / .5f));
        check(std::abs(int(m) - 48000 - lat) == 0 && std::abs(int(k) - int(m)) < 200, "the dry waits for the wet");
        { Rig t; t.still(); t.set(pMode, ox::Gaps); t.set(pT1, 0); t.set(pT2, 0); t.set(pFidelity, float(hi)); t.set(pTouch, 1); Rig u; u.still(); const V q = sine(440, .1f, 3);
          const V a = t.run(q), b = u.run(q); const float g = db(rms(a, 1.5f, 2.9f) / rms(b, 1.5f, 2.9f)); std::printf("  a 440 Hz tone with nothing lost: %+.1f dB against Touch off\n", g); check(std::fabs(g) < 1, "unity gain with nothing lost"); }
    }

    std::printf("reverb: seconds to fall 60 dB (measured from the fall of the first 30)\n");
    { float was = 0; for (float dec : {0.f, 25.f, 50.f, 75.f, 100.f}) { Rig r; r.still(); r.set(pReverb, 100); r.set(pDecay, dec); const V y = r.run(burst(440, .3f, .1f, 45));
        const float a = db(rms(y, .15, .35)); float rt = 0; for (double t = .3; t < 44; t += .1) if (db(rms(y, t, t + .2)) < a - 30) { rt = float((t - .15) * 2); break; }
        std::printf("  Decay %3.0f: %s%.1f s, level at 40 s %.1f dB\n", dec, rt ? "" : "over ", rt ? rt : 88.f, db(rms(y, 39, 41))); if (dec < 100) { check(rt > was, "longer with the knob"); was = rt; } else check(rt == 0 && peak(y) < 2.f, "endless and bounded"); } }

    std::printf("crush\n");
    { Rig r; r.still(); r.set(pMode, ox::Crush); r.set(pTouch, 1); r.set(pT1, 100); r.set(pT2, 0); const V y = r.run(sine(200, .02f, 2)); std::printf("  4 bit, -34 dB tone: out %.1f dB (mu-law keeps the small sounds)\n", db(rms(y, 1, 2))); check(rms(y, 1, 2) > .008f, "no gating"); }

    std::printf("clicks: one setting stepped every 11000 samples over a quiet sine\n");
    {
        int total = 0, cases = 0;
        V x = sine(220, .1f, 2.5f); x.resize(size_t(2.4f * SR));
        for (int live = 0; live < 8; live++)
            for (int p = 0; p < kCount; p++)
            {
                // live 0: tape idle; 1..7: each touch mode sounding (only the controls that matter there)
                if (live && !(p == pTouch || p == pMode || p == pT1 || p == pT2 || p == pMix || p == pLow || p == pReverb || p == pOn || p == pComp)) continue;
                if (p == pNoise || p == pNoiseLvl) continue;                     // noise is made of steps
                auto setup = [&](Rig& r)
                {
                    r.still(); r.set(pT2, 75);
                    if (live)
                    {
                        const int m = live - 1; r.set(pMode, float(m));
                        if (m == ox::Carousel || m == ox::Rust) { r.run(sine(220, .1f, .6f), [&](size_t) { r.set(pTouch, 1); }); r.set(pTouch, 0); r.run(quiet(.2f)); }
                        r.set(pTouch, 1);
                        if (m == ox::Crush) { r.set(pT1, 100); r.set(pT2, 100); }
                        if (m == ox::Gaps) { r.set(pT1, 0); r.set(pT2, 30); }
                    }
                    if (p >= bFlat && p < bBend) r.set(bBend, 1);
                    if (p >= pTrack && p < bFlat) { r.run(quiet(.05f)); const int b = pTrack + 6 * ((p - pTrack) / 6); if (p != b) { r.run(sine(220, .1f, .5f), [&](size_t) { r.set(b, 1); }); r.set(b, 0); } }
                    if (p == pT1 || p == pT2) r.run(x);
                };
                float lo = 0, hi = 100;
                if (p == pLevel) { lo = -6; hi = 6; }
                else if (p == pPage) hi = 3;
                else if (p == pTouch || p == pOn || p == pDyn || p == pFidelity || p == pLoopSync || p == bBend) hi = 1;
                else if (p == pMode) hi = 6;
                else if (p >= pTrack && p < bFlat) { const int k = (p - pTrack) % 6; if (k == 0 || k == 3 || k == 5) hi = 1; if (k == 4) hi = 4; }
                else { lo = 25; hi = 80; }
                Rig r; setup(r); const float home = r.g.get(p);
                const V y = r.run(x, [&](size_t at) { const int k = int(at / 11008); if (k) r.set(p, k & 1 ? (p == pMode ? float((int(home) + 1) % 7) : hi) : (p == pMode ? home : lo)); });
                Rig s; setup(s); const V z = s.run(x);
                std::vector<char> own(y.size(), 0); clicks(z, 11008 - 400, nullptr, &own);
                int still = clicks(z, 11008 - 400, nullptr);
                // the same settings standing still (a crushed or unbiased tape is made of steps itself)
                for (float at : {lo, p == pMode ? float((int(home) + 1) % 7) : hi}) { Rig q; setup(q); q.set(p, at); if (p != pTouch && p != pOn) { const V u = q.run(x); still = std::max(still, clicks(u, 11008 - 400, nullptr)); clicks(u, 11008 - 400, nullptr, &own); } }
                float worst = 0; const int n = clicks(y, 11008 - 400, &worst, nullptr, &own);
                cases++;
                if (n > still)
                { total++; std::printf("  live %d param %d: %d lone steps (still %d), worst x%.0f\n", live, p, n, still, worst);
                  if (std::getenv("WHERE")) { V d(y.size(), 0.f); for (size_t i = 2; i < y.size(); i++) d[i] = std::fabs(y[i] - 2 * y[i - 1] + y[i - 2]); int m = 0; for (size_t i = 11008 - 400; i + 222 < y.size() && m < 12; i++) { V a(y.begin() + long(i - 221), y.begin() + long(i + 221)); if (d[i] < .0006f) continue; V w(d.begin() + long(i - 220), d.begin() + long(i + 220)); std::nth_element(w.begin(), w.begin() + 220, w.end()); if (d[i] > 6 * std::max(w[220], 1e-6f)) { std::printf("    k=%zu off %zu d=%.4f med %.6f\n", i / 11008, i % 11008, d[i], w[220]); m++; i += 200; } } } }
            }
        std::printf("  %d cases\n", cases);
        check(total == 0, "no lone step from any control");
    }

    std::printf("anything at all\n");
    { uint32_t q = 7; auto rnd = [&] { q = q * 1664525u + 1013904223u; return (q >> 8) / 16777216.f; }; bool fine = true; float worst = 0;
      for (float rate : {22050.f, 44100.f, 96000.f}) { Oxidez g; g.prepare(rate, 512); V l(512), r(512), a(512), b(512);
        for (int k = 0; k < 4000; k++) {
          if (k % 9 == 0) for (int i = 0; i < kCount; i++) { const float u = rnd(); float v = u * 100; if (i == pLevel) v = 0; else if (i == pPage) v = float(int(u * 4)); else if (i == pMode) v = float(int(u * 7)); else if (i == pTouch || i == pOn || i == pDyn || i == pFidelity || i == pLoopSync || i == bBend) v = u > (i == pOn ? .1f : .5f); else if (i >= pTrack && i < bFlat) { const int m = (i - pTrack) % 6; if (m == 0 || m == 3) v = u > .5f; if (m == 5) v = u > .9f; if (m == 4) v = float(int(u * 5)); } if (rnd() < .4f) g.set(i, v); }
          const int n = 1 + int(rnd() * 511);
          for (int i = 0; i < n; i++) { l[size_t(i)] = (rnd() * 2 - 1) * (k % 50 == 0 ? 6.f : .6f); r[size_t(i)] = k % 91 == 0 && i == 0 ? NAN : l[size_t(i)] * .5f; }
          const float* in[] = {l.data(), r.data()}; float* out[] = {a.data(), b.data()};
          mpc::ProcessContext c; c.inputs = in; c.outputs = out; c.numInputs = c.numOutputs = 2; c.numFrames = n; c.sampleRate = rate;
          if (k % 3) { c.transport.valid = c.transport.tempoValid = c.transport.ppqValid = c.transport.playing = true; c.transport.bpm = 40 + 200 * rnd(); c.transport.ppqPos = k * .02; }
          g.process(c);
          const bool on = g.get(pOn) > .5f;
          for (int i = 0; i < n; i++) { if (!std::isfinite(a[size_t(i)]) || !std::isfinite(b[size_t(i)])) fine = false; if (on && std::isfinite(r[size_t(i)]) && k % 50) worst = std::max(worst, std::fabs(a[size_t(i)])); } } }
      std::printf("  loudest sample %.2f\n", worst); check(fine, "always finite"); check(worst < 8, "bounded"); }

    std::printf("speed (this computer, one core) and the slowest single block of 128\n");
    { const char* n[] = {"defaults", "Carousel", "Brake", "Junker", "Stutter", "Crush", "Rust", "Gaps Lo-Fi", "Gaps Hi-Fi", "everything + 4 tracks"};
      for (int k = 0; k < 10; k++)
      { double best = 1e9, block = 1e9;
        for (int go = 0; go < 3; go++)
        { Rig r; r.bpm = 120;
          if (k >= 1 && k <= 7) r.set(pMode, float(k - 1));
          if (k == 8) { r.set(pMode, ox::Gaps); r.set(pFidelity, 1); }
          if (k == 9) { r.set(pMode, ox::Gaps); r.set(pFidelity, 1); r.set(bBend, 1); for (int i = bFlat; i < bBend; i++) r.set(i, 60); for (int t = 0; t < 4; t++) r.set(pTrack + 6 * t, 1); r.run(sine(200, .2f, 1)); for (int t = 0; t < 4; t++) { r.set(pTrack + 6 * t, t == 0); r.set(pTrack + 6 * t + 2, 70); } }
          const V x = sine(147, .3f, 10);
          r.run(x, [&](size_t at) { r.set(pTouch, (at % size_t(4 * SR)) < size_t(3 * SR) ? 1.f : 0.f); });
          r.worst = 0; const auto t = std::chrono::steady_clock::now(); r.run(x, [&](size_t) { r.set(pTouch, k ? 1.f : 0.f); });
          best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count() / 10); block = std::min(block, r.worst); }
        std::printf("  %-22s %.2f %%   slowest block %.0f us of 2667\n", n[k], best * 100, block * 1e6); } }

    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
