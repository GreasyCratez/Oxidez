// ox_engine.h - Oxidez: a tape that remembers too much. No host code here.
//
//   in -> four-track looper -> touch stage (Carousel / Stutter / Rust / Gaps) -> reverb (if "before")
//      -> noise -> tape transport (Brake / Junker) -> wow, flutter, dropouts, crinkle -> Crush
//      -> low-pass -> high-pass -> compressor or tape saturation -> [Rust writes this back to its loop]
//      -> reverb (if "after") -> Mix with the untouched input -> Level
//
// Every buffer is allocated in prepare(). Controls arrive 0..1 and are smoothed here, 16 samples at a time.
// MIT, (c) 2026 GreasyCratez.
#pragma once
#include "ox_dsp.h"

namespace ox {

enum Mode { Carousel, Brake, Junker, Stutter, Crush, Rust, Gaps, kModes };
enum Scale { Smooth, Semis, Fourths, Fifths, Octaves };

struct TrackSet { bool rec = false, reverse = false, erase = false; float volume = 1, speed = .5f; int scale = Smooth; };

struct Settings
{
    float lowPass = 1, mix = 1, highPass = 0, comp = .3f, wow = .35f, flutter = .2f, wowRate = .4f, flutRate = .5f;
    float drops = .15f, crinkle = .1f, dropRate = .35f, noise = .5f, reverb = .62f, t1 = .5f, decay = .45f, t2 = .5f;
    bool touch = false, on = true;
    int mode = Brake;
    float reso = .2f, trim = .5f;
    bool saturate = false;
    float noiseLevel = .18f, drift = 0, duck = 0, lowKeep = 0;
    bool hiFi = false, loopSync = false;
    TrackSet track[4];
    bool bend = false;
    float flat = 0, splice = 0, head = 0, belt = 0, bias = 0, print = 0, erase = 0;
    float level = 1;                                                    // a gain
    double bpm = 120, ppq = 0;
    bool playing = false;
};

inline float trackSpeed(float v, int scale)
{
    float st = (v - .5f) * 24;
    if (scale == Semis) st = std::floor(st + .5f);
    else if (scale == Fourths) st = 5 * std::floor((v - .5f) * 4 + .5f);
    else if (scale == Fifths) st = 7 * std::floor((v - .5f) * 4 + .5f);
    else if (scale == Octaves) st = 12 * std::floor((v - .5f) * 2 + .5f);
    return std::pow(2.f, st / 12);
}

// the Crushed Cassette's ranges
inline float crushHz(float v) { return 100 * std::pow(480.f, v); }
inline int crushBits(float v)
{
    static const float lo[4] = {4, 6, 11, 20}, hi[4] = {5, 10, 19, 32};
    const int z = std::min(3, int(v * 4));
    const float f = clampf(v * 4 - float(z), 0, .999f);
    return int(lo[z] + f * (hi[z] - lo[z] + 1));
}
inline float brakeSeconds(float v) { return .1f * std::pow(100.f, v); }

inline float ease(float x) { return x * x * (3 - 2 * x); }      // a ramp with no corners

// ---- stereo tape held as 16 bit, +-2 ------------------------------------------------------------------------------------------
struct Tape16
{
    std::vector<int16_t> d;
    int cap = 0;
    void size(int frames) { cap = frames; d.assign(size_t(frames) * 2, 0); }
    void put(int i, float l, float r) { d[size_t(i) * 2] = q(l); d[size_t(i) * 2 + 1] = q(r); }
    static int16_t q(float x) { return int16_t(clampf(x, -1.999f, 1.999f) * 16384.f + (x >= 0 ? .5f : -.5f)); }
    float at(int i, int c) const { return float(d[size_t(i) * 2 + size_t(c)]) * (1.f / 16384.f); }
    // position in 0..len, wrapping
    void read(double pos, int len, float& l, float& r) const
    {
        int i = int(pos);
        const float f = float(pos - i);
        if (i >= len) i -= len;
        if (i < 0) i += len;
        const int j = i + 1 >= len ? 0 : i + 1;
        l = lerp(at(i, 0), at(j, 0), f); r = lerp(at(i, 1), at(j, 1), f);
    }
    void fadeEnds(int len, int n)
    {
        n = std::min(n * 2, len / 2);
        for (int i = 0; i < n; i++)
        {
            const float u = float(i) / float(n), g = u * u * (3 - 2 * u);
            put(i, at(i, 0) * g, at(i, 1) * g);
            put(len - 1 - i, at(len - 1 - i, 0) * g, at(len - 1 - i, 1) * g);
        }
    }
};

// ---- one track of the looper --------------------------------------------------------------------------------------------------
struct Track
{
    enum State { Empty, First, Play };
    Tape16 tape;
    State state = Empty;
    int len = 0;
    double pos = 0;
    float vol = 0, dub = 0, speed = 1, out = 0, prevL = 0, prevR = 0, turn = 1;
    bool back_ = false;
    bool recWas = false, eraseWas = false;
    float fadeOut = 0;                                                    // 1 -> 0 while an erased loop leaves

    void reset() { state = Empty; len = 0; pos = 0; vol = dub = out = fadeOut = 0; recWas = false; }

    void close(const Settings& s, float sr)
    {
        len = std::min(tape.cap, int(pos + .5));
        if (len < int(.05f * sr)) { state = Empty; len = 0; return; }
        if (s.loopSync && s.bpm > 20)
        {
            const double beat = 60.0 / s.bpm * sr;
            int n = std::max(1, int(len / beat + .5));
            while (n > 1 && n * beat > tape.cap) n--;
            const int want = std::min(tape.cap, int(n * beat + .5));
            for (int i = len; i < want; i++) tape.put(i, 0, 0);
            len = want;
        }
        tape.fadeEnds(len, int(.005f * sr));
        state = Play;
        pos = 0; vol = 0;
    }

    // inL, inR = what the input brings; adds the track to outL, outR
    void process(const Settings& s, const TrackSet& t, float inL, float inR, float& outL, float& outR, float sr)
    {
        if (t.erase && !eraseWas && state != Empty) { fadeOut = state == Play ? 1.f : 0.f; if (state == First) { state = Empty; len = 0; } }
        eraseWas = t.erase;
        if (fadeOut > 0) { fadeOut -= 1 / (.02f * sr); if (fadeOut <= 0) { fadeOut = 0; state = Empty; len = 0; pos = 0; dub = 0; } }
        if (t.rec && !recWas && state == Empty) { state = First; pos = 0; len = 0; prevL = inL; prevR = inR; }
        if (!t.rec && recWas && state == First) close(s, sr);
        recWas = t.rec;
        speed += (trackSpeed(t.speed, t.scale) - speed) * .0008f;
        if (state == Empty) { out = 0; return; }
        if (state == First)
        {
            const double next = pos + speed;
            for (int c = int(std::ceil(pos)); c < next && c < tape.cap; c++) { const float k = clampf(float((c - pos) / speed), 0, 1); tape.put(c, lerp(prevL, inL, k), lerp(prevR, inR, k)); }
            pos = next;
            prevL = inL; prevR = inR;
            if (pos >= tape.cap) { close(s, sr); }                          // full: it goes on as an overdub
            return;
        }
        vol += (t.volume - vol) * .002f;
        const float ramp = 1 / (.005f * sr);
        dub = clampf(dub + (t.rec ? ramp : -ramp), 0, 1);
        if (back_ != t.reverse) { turn -= 1 / (.006f * sr); if (turn <= 0) { turn = 0; back_ = t.reverse; } }
        else turn = std::min(1.f, turn + 1 / (.006f * sr));
        const double step = (back_ ? -speed : speed) * clampf(vol * 50, 0, 1);              // volume 0 = stopped
        float l, r;
        tape.read(pos, len, l, r);
        const float g = vol * turn * turn * (3 - 2 * turn) * (fadeOut > 0 ? fadeOut : 1.f);
        outL += l * g; outR += r * g; out = g;
        if (dub > 0 && step != 0)
        {
            // the record head runs a few cells behind the reading one, and writes every cell it passes once
            const double back = back_ ? 6 : -6, a = pos + back, b = a + step;
            const int from = int(std::floor(std::min(a, b))) + 1, to = int(std::floor(std::max(a, b)));
            for (int c = from; c <= to; c++)
            {
                const float k = clampf(float((c - a) / step), 0, 1);
                int i = c % len;
                if (i < 0) i += len;
                tape.put(i, ceil_(tape.at(i, 0) + ease(dub) * lerp(prevL, inL, k), 1.2f, .6f), ceil_(tape.at(i, 1) + ease(dub) * lerp(prevR, inR, k), 1.2f, .6f));
            }
        }
        prevL = inL; prevR = inR;
        pos += step;
        while (pos >= len) pos -= len;
        while (pos < 0) pos += len;
    }
};

// ---- the chord loop: four heads wandering over one stretch of tape -------------------------------------------------------------
struct Cloud
{
    Tape16 tape;
    int len = 0;
    float gain = 0, target = 0;
    struct Head { double pos = 0; float age = 0; } h[4];
    void start(Rand& r) { for (auto& x : h) jump(x, r, 1); }
    void jump(Head& x, Rand& r, float dir)
    {
        const double a = double(r.uni()) * .7 * len + .01 * len;
        x.pos = dir >= 0 ? a : len - a;
        x.age = 0;
    }
    void process(const float* rate, float dir, float level, float fade, Rand& r, float& outL, float& outR)
    {
        if (len <= 0 || (gain <= 0 && target <= 0)) return;
        static const float pan[4] = {.15f, .85f, .38f, .62f};
        gain = clampf(gain + (target > gain ? fade : -fade), 0, 1);
        for (int i = 0; i < 4; i++)
        {
            Head& x = h[i];
            const float edge = .012f * 44100;
            const float win = clampf(std::min(x.age, float(std::min(x.pos, len - x.pos))) / edge, 0, 1);
            float l, rr;
            tape.read(x.pos, len, l, rr);
            const float g = win * gain * level * .55f;
            outL += l * g * (1 - pan[i]) * 1.4f; outR += rr * g * pan[i] * 1.4f;
            const float d = rate[i] * dir;
            x.pos += d; x.age += 1;
            if (x.pos >= len || x.pos <= 0) jump(x, r, dir);
        }
    }
};

inline const int (&chordNotes())[12][4]
{
    static const int c[12][4] = {{0, 0, 0, 0}, {-12, 0, 0, 12}, {-12, 0, 7, 12}, {0, 5, 7, 12}, {0, 3, 7, 12}, {0, 3, 7, 10},
                                 {0, 3, 10, 14}, {0, 3, 10, 17}, {0, 4, 9, 14}, {0, 4, 11, 14}, {0, 4, 7, 11}, {0, 4, 7, 12}};
    return c;
}
inline int chordIndex(float v) { return std::min(11, std::max(0, int(v * 12))); }
inline int divisionZone(float v) { return std::min(5, std::max(0, int(v * 6))); }        // full, 1/2, 1/4, 1/8, 1/16, random

struct OnePole { float z = 0; float low(float x, float k) { z += (x - z) * k; return z; } };

class Engine
{
public:
    static constexpr int kChunk = 16;

    void prepare(float rate)
    {
        sr = rate > 8000 ? rate : 44100;
        const float cap = std::min(sr, 48000.f) * 20;                         // 20 s at up to 48 kHz; 40 s at half speed
        for (auto& t : track) t.tape.size(int(cap));
        cloud[0].tape.size(int(cap)); cloud[1].tape.size(int(cap));
        rust.size(int(cap));
        grab[0].assign(size_t(1.25f * sr) + 8, 0.f); grab[1] = grab[0];
        size_t n = 1; while (n < size_t(11 * std::min(sr, 48000.f))) n <<= 1;
        ring[0].assign(n, 0.f); ring[1].assign(n, 0.f); ringMask = n - 1;
        size_t m = 1; while (m < size_t(.11f * sr)) m <<= 1;
        wob[0].assign(m, 0.f); wob[1].assign(m, 0.f); wobMask = m - 1;
        dryDl[0].assign(8192, 0.f); dryDl[1].assign(8192, 0.f);
        hist.assign(8192, -1.0);
        reverb.prepare(sr);
        spectral.prepare();
        k160 = pole(160, sr); k1500 = pole(1500, sr);
        reset();
    }

    void reset()
    {
        for (auto& t : track) t.reset();
        for (auto& c : cloud) { c.len = 0; c.gain = c.target = 0; }
        rustLen = 0; rustPos = 0; rustState = 0; rustGain = 0; recLen = 0; recording = false;
        std::fill(ring[0].begin(), ring[0].end(), 0.f); std::fill(ring[1].begin(), ring[1].end(), 0.f);
        std::fill(wob[0].begin(), wob[0].end(), 0.f); std::fill(wob[1].begin(), wob[1].end(), 0.f);
        std::fill(dryDl[0].begin(), dryDl[0].end(), 0.f); std::fill(dryDl[1].begin(), dryDl[1].end(), 0.f);
        std::fill(hist.begin(), hist.end(), -1.0);
        reverb.reset(); spectral.reset();
        for (auto& c : lpf) for (auto& f : c) f.clear();
        for (auto& c : hpf) for (auto& f : c) f.clear();
        for (int c = 0; c < 2; c++) { drop[c] = Drop(); crk[c] = 1; crkT[c] = 0; crkGain[c] = 1; delay[c] = delayStep[c] = 0; gain[c] = 1; gainStep[c] = 0; dryLow[c][0].z = dryLow[c][1].z = wetLow[c][0].z = wetLow[c][1].z = 0; adaaX[c] = 0; dcZ[c] = dcX[c] = 0; headLp[c].z = 0; held[c] = 0; }
        wow[0].seed(11); wow[1].seed(97); flut[0].seed(23); flut[1].seed(131); slow.seed(57);
        rnd.s = 0x2545F491u;
        w = ww = dw = hw = 0; lag = 0; trate = 1; xf = xfTo = 1; xfStep = 0; restGain = 1; cloudDir = 1; junkT = .3f; junkDur = 0; junkRate = 1; junkNoise = 0; junkType = 0;
        for (float& g : eng) g = 0;
        compEnv = 0; compG = compWant = 1; compS = 0; for (float& v : sm) v = 0; lastRust = -1; dubY[0] = dubY[1] = 0; duckEnv = 0; onG = -1; first = true; crushPhase = 1; fastEnv = slowEnv = 0; refractory = 0;
        grabT = -1; grabArmed = false; grabDiv = 0; touchWas = false; tapAge = 10; lastBeat = -1;
        revFade = 1; clearPending = false; specOn = false; revolution = 0; splicePos = 0; noiseLp.z = rumble.z = 0; click = 0; crkMid[0] = crkMid[1] = 1;
    }

    // a program change, not a hand: the old reverb tail leaves, quickly and without a step
    void newProgram() { clearPending = true; }
    int latency() const { return specOn ? spectral.latency() : 0; }

    void process(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        reverb.tend(n);
        for (int at = 0; at < n;)
        {
            const int m = std::min(n - at, kChunk - phase);
            if (phase == 0) control(s);
            for (int i = at; i < at + m; i++) sample(s, inL[i], inR[i], outL[i], outR[i]);
            at += m;
            phase = (phase + m) % kChunk;
        }
    }

private:
    struct Drop { float t = 0, dur = 0, amp = 0, depth = 0; };
    struct Ramp
    {
        float v = 0, d = 0;
        void to(float target, float k) { const float next = v + (target - v) * k; d = (next - v) / kChunk; }
        void snap(float t) { v = t; d = 0; }
        float tick() { v += d; return v; }
    };

    float sr = 44100;
    int phase = 0;
    bool first = true;
    Track track[4];
    Cloud cloud[2];
    int front = 0, recLen = 0;
    bool recording = false;
    Tape16 rust;
    int rustLen = 0, rustState = 0;                     // 0 empty, 1 first pass, 2 looping
    double rustPos = 0;
    float rustGain = 0;
    std::vector<double> hist;
    size_t hw = 0;
    std::vector<float> grab[2], ring[2], wob[2], dryDl[2];
    size_t ringMask = 0, wobMask = 0, w = 0, ww = 0, dw = 0;
    Reverb reverb;
    Spectral spectral;
    Svf lpf[2][2], hpf[2][2];
    Wander wow[2], flut[2], slow;
    Rand rnd;
    Drop drop[2];
    float crk[2]{1, 1}, crkT[2]{}, crkGain[2]{1, 1}, delay[2]{}, delayStep[2]{}, gain[2]{1, 1}, gainStep[2]{};
    float cutLp = 20000, cutHp = 20;
    Ramp mixR, levelR, trimR, revR, lpGain, hpGain, noiseH, noiseC, wetDuck, lowR, satR, compMk, biasR, printR, eraseR, headR, onR;
    float onG = -1;
    double lag = 0;
    float trate = 1, xf = 1, xfTo = 1, xfStep = 0, restGain = 1, cloudDir = 1, junkT = 0, junkDur = 0, junkRate = 1, junkNoise = 0;
    int junkType = 0;
    float eng[kModes]{};
    float sm[12]{}, compS = 0, compWant = 1, crkMid[2]{1, 1}, dubY[2]{}, compEnv = 0, compG = 1, duckEnv = 0, crushPhase = 1, held[2]{}, adaaX[2]{}, dcZ[2]{}, dcX[2]{};
    float fastEnv = 0, slowEnv = 0, refractory = 0;
    int grabT = -1, grabDiv = 0, grabLen = 0, grabStart = 0;
    int lastT = 0, lastD = 0, oldT = 0, oldD = 0, fadeAt = 1 << 20;
    float k160 = .02f, k1500 = .2f;
    bool jumped = false, grabArmed = false, touchWas = false, specOn = false, clearPending = false;
    float tapAge = 10, revFade = 1, revolution = 0, splicePos = 0, click = 0;
    long long lastBeat = -1;
    float chordRate[4]{1, 1, 1, 1}, cloudLevel = 1, thump = 0;
    OnePole noiseLp, rumble, headLp[2], dryLow[2][2], wetLow[2][2];
    float decayWas = -1, revSign = 1, dryLag = 0;

    float follow(float seconds) const { return 1 - std::exp(-float(kChunk) / (seconds * sr)); }

    // ---- everything that moves slowly, once in 16 samples ---------------------------------------------------------------
    void control(const Settings& s)
    {
        const float dt = float(kChunk) / sr, k = first ? 1.f : follow(.02f);
        {
            const float b = s.bend ? 1.f : 0.f, g = first ? 1.f : follow(.05f);
            const float want[12] = {s.wow, s.flutter, s.drops, s.reso, s.duck, s.comp, b * s.flat, b * s.splice, b * s.head, b * s.belt, std::fabs(s.t2 * 2 - 1), s.t1};
            for (int i = 0; i < 12; i++) sm[i] += (want[i] - sm[i]) * g;
        }
        auto set = [&](Ramp& r, float t) { if (first) r.snap(t); else r.to(t, k); };
        const float bend = s.bend ? 1.f : 0.f;

        // touch: the rising edge, and two of them close together
        const bool rise = s.touch && !touchWas, fall = !s.touch && touchWas;
        tapAge += dt;
        bool twice = false;
        if (rise) { twice = tapAge < .35f; tapAge = 0; }
        touchWas = s.touch;

        carouselControl(s, rise, fall, twice);
        rustControl(s, rise, fall, twice);
        stutterControl(s, rise);

        if (s.mode == Gaps) { spectral.setSize(s.hiFi); if (!specOn) { spectral.reset(); specOn = true; specAge = 0; } spectral.set(s.t1, s.t2); }
        else if (specOn && eng[Gaps] <= 0) specOn = false;

        // the filters: cutoff glides in octaves
        const float lp = 20 * std::pow(1000.f, s.lowPass), hp = 20 * std::pow(1000.f, s.highPass);
        const float kf = first ? 1.f : follow(.025f);
        cutLp *= std::pow(lp / cutLp, kf); cutHp *= std::pow(hp / cutHp, kf);
        const float gl = std::tan(kPi * std::min(cutLp, .45f * sr) / sr), gh = std::tan(kPi * std::min(cutHp, .45f * sr) / sr);
        const float q2 = 1.31f + sm[3] * sm[3] * 6;
        for (int c = 0; c < 2; c++) { lpf[c][0].set(gl, .54f); lpf[c][1].set(gl, q2); hpf[c][0].set(gh, .54f); hpf[c][1].set(gh, q2); }
        const float comp = 1 / (1 + sm[3] * sm[3] * 1.1f);
        set(lpGain, clampf(s.lowPass * 25, 0, 1) * comp);
        set(hpGain, clampf((1 - s.highPass) * 25, 0, 1) * comp);

        set(mixR, s.mix);
        set(levelR, s.level);
        set(trimR, std::pow(10.f, (s.trim - .5f) * 12 * .05f));
        const float side = s.reverb * 2 - 1;
        set(revR, clampf((std::fabs(side) - .02f) / .98f, 0, 1) * (side < 0 ? -1 : 1));
        if (std::fabs(s.decay - decayWas) > .002f) { decayWas = s.decay; reverb.set(s.decay); }
        if (clearPending)
        {
            revFade = std::max(0.f, revFade - dt / .006f);
            if (revFade <= 0) { reverb.clear(); clearPending = false; }
        }
        else revFade = std::min(1.f, revFade + dt / .02f);

        const float nl = s.noiseLevel * s.noiseLevel;
        set(noiseH, nl * .03f * clampf(2 - 2 * s.noise, 0, 1));
        set(noiseC, nl * clampf(2 * s.noise, 0, 1));
        set(lowR, s.lowKeep);
        set(satR, s.saturate ? 1.f : 0.f);
        set(biasR, bend * s.bias); set(printR, bend * s.print); set(eraseR, bend * s.erase); set(headR, bend * s.head);
        set(onR, s.on ? 1.f : 0.f);
        onG = onR.v;

        // the compressor: one knob lowers the threshold and raises the ratio
        const float thr = -6 - 30 * sm[5], ratio = 1 + 7 * sm[5];
        const float lv = 20 * std::log10(compEnv + 1e-6f);
        const float grDb = lv > thr ? (thr - lv) * (1 - 1 / ratio) : 0;
        const float makeDb = -thr * (1 - 1 / ratio) * .55f;
        compWant = s.saturate || s.comp <= 0 ? 1.f : std::pow(10.f, (grDb + makeDb) * .05f);

        transportControl(s, dt);
        wobbleControl(s, dt);

        const int ch = chordIndex(s.t1);
        for (int i = 0; i < 4; i++) chordRate[i] += (std::pow(2.f, chordNotes()[ch][i] / 12.f) - chordRate[i]) * (first ? 1.f : follow(.03f));
        cloudLevel += (1 - .85f * std::fabs(s.t2 * 2 - 1) - cloudLevel) * k;
        first = false;
    }

    void carouselControl(const Settings& s, bool rise, bool fall, bool twice)
    {
        const bool here = s.mode == Carousel;
        if (here && rise && twice) { cloud[0].target = cloud[1].target = 0; recording = false; wiping = true; return; }
        if (wiping && cloud[0].gain <= 0 && cloud[1].gain <= 0) { cloud[0].len = cloud[1].len = 0; wiping = false; }
        if (here && rise && !wiping && cloud[1 - front].gain <= 0) { recording = true; recLen = 0; }
        if (recording && (fall || !here || recLen >= cloud[0].tape.cap))
        {
            recording = false;
            Cloud& c = cloud[1 - front];
            if (recLen > int(.08f * sr)) { c.len = recLen; c.tape.fadeEnds(recLen, int(.005f * sr)); c.start(rnd); c.gain = 0; front = 1 - front; }
        }
        if (!wiping) { cloud[front].target = here && cloud[front].len > 0 ? 1.f : 0.f; cloud[1 - front].target = 0; }
    }

    void rustControl(const Settings& s, bool rise, bool fall, bool twice)
    {
        const bool here = s.mode == Rust;
        if (here && rise && twice && rustState != 0) { rustState = 3; return; }        // wipe, after a fade
        if (rustState == 3) { if (rustGain <= 0) { rustState = 0; rustLen = 0; rustPos = 0; std::fill(hist.begin(), hist.end(), -1.0); } return; }
        if (here && rise && rustState == 0) { rustState = 1; rustPos = 0; dubbing = false; }
        else if (here && rise && rustState == 2) dubbing = true;          // the take only plays until Touch is pressed again
        if (rustState == 1 && (fall || !here || rustPos >= rust.cap))
        {
            rustLen = int(rustPos);
            if (rustLen < int(.08f * sr)) { rustState = 0; rustLen = 0; }
            else { rustState = 2; rust.fadeEnds(rustLen, int(.005f * sr)); std::fill(hist.begin(), hist.end(), -1.0); }
            rustPos = 0;
        }
    }

    void stutterControl(const Settings& s, bool rise)
    {
        double beat = 60.0 / clampf(float(s.bpm), 20, 400) * sr;
        while (beat > 1.2 * sr) beat *= .5;
        const long long b = s.playing ? (long long)std::floor(s.ppq) : -1;
        const bool newBeat = s.playing && b != lastBeat;
        if (s.playing) lastBeat = b;
        if (s.mode != Stutter || !s.touch) { grabArmed = false; if (grabT >= 0 && eng[Stutter] <= 0) grabT = -1; return; }
        if (rise) { grabArmed = true; grabT = -1; lastT = lastD = 0; fadeAt = 1 << 20; jumped = false; }
        if (grabArmed && (newBeat || !s.playing)) { grabArmed = false; grabT = 0; grabLen = std::min(int(beat), int(grab[0].size()) - 4); grabStart = 0; pickDivision(s); }
        const int z = divisionZone(s.t1);
        if (grabT >= 0 && z < 5) { const int want = std::max(64, grabLen >> z); if (want != grabDiv) { grabDiv = want; jumped = true; } }
    }

    void pickDivision(const Settings& s)
    {
        const int z = divisionZone(s.t1);
        int d = z;
        if (z == 5) { const float more = clampf(s.t1 * 6 - 5, 0, 1); d = int(std::pow(rnd.uni(), 1 - .75f * more) * 4.999f); }
        grabDiv = std::max(64, grabLen >> d);
    }

    void transportControl(const Settings& s, float dt)
    {
        const bool brake = s.mode == Brake && s.touch, junk = s.mode == Junker && s.touch;
        if (brake)
        {
            trate = std::max(0.f, std::min(trate, 1.f) - dt / brakeSeconds(s.t1));
            xfTo = std::max(0.f, xfTo - dt / .01f);
        }
        else if (junk)
        {
            const float depth = s.t1, chaos = s.t2;
            junkT -= dt;
            if (junkDur > 0) { junkDur -= dt; if (junkDur <= 0) { junkRate = 1; junkNoise = 0; junkType = 0; } }
            if (junkT <= 0)
            {
                junkT = (.12f + 2.4f * (1 - chaos) * (1 - chaos)) * (.4f + 1.2f * rnd.uni());
                const float u = rnd.uni() * (.35f + .65f * depth);
                junkDur = .08f + .25f * rnd.uni();
                if (u < .3f) { junkType = 1; junkRate = 1 - (.04f + .3f * depth) * rnd.uni(); }              // sag
                else if (u < .5f) { junkType = 2; junkRate = 1 - .9f * depth; }                            // stall
                else if (u < .68f) { junkType = 3; junkRate = 1 + .8f * depth; }                           // race to catch up
                else if (u < .85f) { junkType = 4; junkRate = -1 - 2.5f * depth; }                         // rewind
                else { junkType = 5; junkRate = 1; junkNoise = .12f * depth; }                             // noise
            }
            const float kj = follow(.012f);
            trate += (junkRate - trate) * kj;
            // a sag or a stall ends where it began: back to the live tape
            xfTo = junkDur > 0 ? std::max(0.f, xfTo - dt / .01f) : std::min(1.f, xfTo + dt / .03f);
        }
        else
        {
            junkDur = 0; junkNoise = 0; junkT = .1f;
            if (lag > 0 || trate < 1)
            {
                trate = std::min(1.f, trate + dt / (s.mode == Brake ? brakeSeconds(s.t2) : .05f));
                if (trate >= .999f) { trate = 1; xfTo = std::min(1.f, xfTo + dt / .04f); }
            }
            else xfTo = 1;
        }
        if (xf >= 1 && !brake && !junk) { lag = 0; trate = 1; }
        if (xf >= 1 && junk && junkDur <= 0) lag = 0;
        xfStep = std::fabs(xfTo - xf) / kChunk;
    }

    // wow, flutter, dropouts, crinkle and the bends become one delay and one gain per side
    void wobbleControl(const Settings& s, float dt)
    {
        const float wowHz = .15f * std::pow(24.f, s.wowRate), flutHz = 4 * std::pow(8.f, s.flutRate);
        const float aw = std::min(.022f, std::pow(sm[0], 1.6f) * .016f / (.35f + .65f * wowHz));
        const float af = std::pow(sm[1], 1.4f) * .0125f / (2 * flutHz);
        revolution += dt / 1.6f; if (revolution >= 1) revolution -= 1;
        splicePos += dt / 2.3f; if (splicePos >= 1) splicePos -= 1;
        auto bump = [](float x, float width) { if (x >= width) return 0.f; const float a = std::sin(kPi * x / width); return a * a; };
        const float flatB = sm[6] * bump(revolution, .12f), splB = sm[7] * bump(splicePos, .05f);
        thump = splB * std::sin(splicePos / .05f * 2 * kPi) * .12f;
        const float slide = slow.tick(1.3f, dt), slip = sm[9] * .012f * (1 + slide);

        const float w0 = wow[0].tick(wowHz, dt), w1 = wow[1].tick(wowHz, dt), f0 = flut[0].tick(flutHz, dt), f1 = flut[1].tick(flutHz, dt);
        // the read head sits just far enough back for the largest swing
        base += ((.0015f + 1.25f * (aw + af) + .026f * sm[2] + sm[6] * .006f + sm[9] * .024f) - base) * follow(.08f);
        const float perSecond = .05f * std::pow(50.f, s.dropRate);
        for (int c = 0; c < 2; c++)
        {
            Drop& d = drop[c];
            float extra = 0, g = 1;
            if (d.dur > 0)
            {
                d.t += dt;
                if (d.t >= d.dur) d.dur = 0;
                else { const float a = std::sin(kPi * d.t / d.dur), e = a * a; extra = d.amp * e; g = 1 - d.depth * e; }
            }
            else if (s.drops > 0 && rnd.uni() < perSecond * dt)
            {
                d.t = 0; d.dur = .07f + .22f * rnd.uni();
                d.amp = .085f * d.dur * s.drops * (.35f + .65f * rnd.uni()); d.depth = clampf(s.drops * (.5f + .7f * rnd.uni()), 0, .92f);
            }
            if (crkT[c] > 0) { crkT[c] -= dt; if (crkT[c] <= 0) crk[c] = 1; }
            else if (s.crinkle > 0 && rnd.uni() < 14 * s.crinkle * dt) { crkT[c] = .004f + .028f * rnd.uni(); crk[c] = 1 - (.35f + .65f * s.crinkle) * (.4f + .6f * rnd.uni()); }
            const float own = c ? w1 : w0, fown = c ? f1 : f0;
            const float wv = lerp(w0, own, s.drift), fv = lerp(f0, fown, s.drift);
            const float dsec = std::max(.0001f, base + aw * wv + af * fv + extra + flatB * .006f + slip + (c ? sm[8] * .0006f : 0.f));
            const float target = std::min(dsec * sr, float(wobMask) - 4);
            const float gt = g * (1 - .7f * splB);
            if (first) { delay[c] = target; gain[c] = gt; }
            delayStep[c] = (target - delay[c]) / kChunk; gainStep[c] = (gt - gain[c]) / kChunk;
        }
    }

    float base = .002f;
    bool wiping = false;

    void sample(const Settings& s, float inL, float inR, float& outL, float& outR)
    {
        inL = inL == inL ? clampf(inL, -8, 8) : 0; inR = inR == inR ? clampf(inR, -8, 8) : 0;
        float x[2] = {inL, inR};

        // ---- the looper ----
        {
            float a = 0, b = 0;
            for (int t = 0; t < 4; t++) track[t].process(s, s.track[t], inL, inR, a, b, sr);
            x[0] += a; x[1] += b;
        }

        // ---- how far each touch mode is in ----
        const float step = 1 / (.015f * sr);
        for (int m = 0; m < kModes; m++)
        {
            const bool want = s.mode == m && s.touch && (m != Stutter || grabT >= 0) && (m != Gaps || (specOn && specAge > 3 * spectral.latency()));
            eng[m] = clampf(eng[m] + (want ? step : -step), 0, 1);
        }

        // ---- chord loop ----
        if (recording && recLen < cloud[0].tape.cap) cloud[1 - front].tape.put(recLen++, inL, inR);
        {
            cloudDir += ((s.t2 >= .5f ? 1.f : -1.f) - cloudDir) * .0005f;
            const float fade = 1 / (.1f * sr);
            float a = 0, b = 0;
            cloud[0].process(chordRate, cloudDir, cloudLevel, fade, rnd, a, b);
            cloud[1].process(chordRate, cloudDir, cloudLevel, fade, rnd, a, b);
            x[0] += a; x[1] += b;
        }

        // ---- stutter ----
        if (refractory > 0) refractory -= 1 / sr;
        {
            const float mag = std::max(std::fabs(inL), std::fabs(inR));
            fastEnv += (mag - fastEnv) * (mag > fastEnv ? .05f : .002f);
            slowEnv += (mag - slowEnv) * .0005f;
        }
        if (s.mode == Stutter && grabT >= 0)
        {
            if (s.t2 > .5f && fastEnv > .03f && fastEnv > 2.2f * slowEnv && refractory <= 0 && grabT > int(.08f * sr)) { grabT = 0; jumped = true; refractory = .12f; pickDivision(s); }
            else if (s.t2 > .5f && refractory <= 0 && grabT <= int(.08f * sr)) refractory = .02f;
        }
        if (grabT >= 0)
        {
            if (grabT < grabLen) { grab[0][size_t(grabT)] = x[0]; grab[1][size_t(grabT)] = x[1]; }
            const int d = grabDiv, p = d > 0 ? grabT % d : 0;
            const float edge = .003f * sr;
            float l0, l1;
            if (grabT >= d)
            {
                const float g = clampf(std::min(float(p), float(d - p)) / edge, 0, 1);
                l0 = grab[0][size_t(p)] * g; l1 = grab[1][size_t(p)] * g;
            }
            else { const float g = clampf(float(d - grabT) / edge, 0, 1); l0 = x[0] * g; l1 = x[1] * g; }
            const float dd = sm[10], lg = .5f + .5f * dd, dg = .5f - .5f * dd;
            const float e = ease(eng[Stutter]);
            float o0 = lg * l0 + dg * x[0], o1 = lg * l1 + dg * x[1];
            const int fadeLen = int(.006f * sr);
            if (jumped) { oldT = lastT; oldD = lastD; fadeAt = oldD > 0 ? 0 : fadeLen; jumped = false; }
            if (fadeAt < fadeLen)
            {
                const int q = oldD > 0 ? oldT % oldD : 0;
                float a0 = x[0], a1 = x[1];
                if (oldT >= oldD) { const float g = clampf(std::min(float(q), float(oldD - q)) / edge, 0, 1); a0 = grab[0][size_t(q)] * g; a1 = grab[1][size_t(q)] * g; }
                else { const float g = clampf(float(oldD - oldT) / edge, 0, 1); a0 *= g; a1 *= g; }
                const float k = float(fadeAt) / float(fadeLen), m = k * k * (3 - 2 * k);
                o0 = lerp(lg * a0 + dg * x[0], o0, m); o1 = lerp(lg * a1 + dg * x[1], o1, m);
                oldT++; fadeAt++;
            }
            lastT = grabT + 1; lastD = d;
            x[0] = lerp(x[0], o0, e); x[1] = lerp(x[1], o1, e);
            grabT++;
            if (s.t1 >= 5 / 6.f && d > 0 && grabT >= d && grabT % d == 0) pickDivision(s);
            if (grabT > (1 << 30)) grabT = grabLen;
        }

        // ---- the disintegrating loop ----
        float rl = 0, rr = 0;
        {
            const float rs = 1 / (.02f * sr);
            rustGain = clampf(rustGain + (rustState == 2 && s.mode == Rust ? rs : -rs), 0, 1);
            if (rustState == 1) { if (int(rustPos) < rust.cap) rust.put(int(rustPos), inL, inR); rustPos += 1; }
            double at = -1;
            if (rustLen > 0 && rustState >= 2 && rustGain > 0)
            {
                float sp = (s.t2 - .5f) * 4;
                if (std::fabs(sp - std::floor(sp + .5f)) < .002f) sp = std::floor(sp + .5f);      // exact speeds
                if (std::fabs(sp) < .04f) sp = 0;
                rustSpeed += (sp - rustSpeed) * .0004f;
                if (std::fabs(sp - rustSpeed) < .002f) rustSpeed = sp;
                rust.read(rustPos, rustLen, rl, rr);
                const float g = ease(rustGain) * clampf(std::fabs(rustSpeed) * 12, 0, 1);
                x[0] += rl * g; x[1] += rr * g;
                at = rustPos;
                rustPos += rustSpeed;
                while (rustPos >= rustLen) rustPos -= rustLen;
                while (rustPos < 0) rustPos += rustLen;
            }
            hist[hw & 8191] = at;
        }

        // ---- spectral loss ----
        dryDl[0][dw & 8191] = inL; dryDl[1][dw & 8191] = inR;
        if (specOn)
        {
            float a = x[0], b = x[1];
            spectral.process(a, b);
            if (specAge < (1 << 24)) specAge++;
            x[0] = lerp(x[0], a, ease(eng[Gaps])); x[1] = lerp(x[1], b, ease(eng[Gaps]));
        }

        // ---- reverb before the tape ----
        const float rv = revR.tick(), pre = std::max(0.f, -rv), post = std::max(0.f, rv), feed = clampf(std::fabs(rv) * 8, 0, 1);    // the input leaves before it moves
        if (rv < 0 || revSign < 0)
        {
            if (rv <= 0)
            {
                float a, b;
                reverb.process(x[0] * feed, x[1] * feed, a, b);
                x[0] = x[0] * (1 - pre) + a * pre * 1.15f * revFade; x[1] = x[1] * (1 - pre) + b * pre * 1.15f * revFade;
            }
        }

        // ---- noise ----
        const float nh = noiseH.tick(), nc = noiseC.tick();
        if (nh > 0 || nc > 0 || junkNoise > 0)
        {
            const float white = rnd.bi(), hiss = white - noiseLp.low(white, .25f);
            if (nc > 0 && rnd.uni() < 11 / sr) { click = rnd.bi() * (.04f + .26f * rnd.uni() * rnd.uni()); }
            click *= .93f;
            const float crackle = (click * (rnd.uni() < .5f ? 1.f : -.4f) + rumble.low(white, .004f) * .08f) * nc;
            const float jn = junkNoise * eng[Junker] * white;
            x[0] += hiss * nh + crackle + jn; x[1] += (rnd.bi() * .8f + white * .2f) * nh * .7f + crackle * .8f + jn;
        }

        // ---- the transport ----
        {
            const size_t rev = size_t(1.6f * sr);
            const float er = eraseR.tick(), pr = printR.tick();
            for (int c = 0; c < 2; c++)
            {
                float in = x[c];
                if (er > 0) in = ceil_(in + ring[c][(w - rev) & ringMask] * er * .85f, .8f, .4f);
                ring[c][w & ringMask] = in;
                x[c] = in;
                if (pr > 0) x[c] += ring[c][(w - rev) & ringMask] * pr * .35f;
            }
            xf = xf < xfTo ? std::min(xfTo, xf + xfStep) : std::max(xfTo, xf - xfStep);
            if (xf < 1 || lag > 0)
            {
                lag += 1.0 - trate;
                const double most = double(ringMask) - 8;
                if (lag > most) lag = most;
                if (lag < 0) lag = 0;
                const size_t i = size_t(lag);
                const float f = float(lag - double(i));
                restGain += (clampf(std::fabs(trate) * 6, 0, 1) - restGain) * .01f;
                for (int c = 0; c < 2; c++)
                {
                    const float a = ring[c][(w - i) & ringMask], b = ring[c][(w - i - 1) & ringMask];
                    x[c] = lerp((a + (b - a) * f) * restGain, x[c], xf);
                }
            }
            w++;
        }

        // ---- the wobble ----
        for (int c = 0; c < 2; c++)
        {
            wob[c][ww & wobMask] = x[c];
            delay[c] += delayStep[c]; gain[c] += gainStep[c];
            const size_t i = size_t(delay[c]);
            const float f = delay[c] - float(i);
            // four-point interpolation: the tape stays bright while the head moves
            const float y0 = wob[c][(ww - i + 1) & wobMask], y1 = wob[c][(ww - i) & wobMask], y2 = wob[c][(ww - i - 1) & wobMask], y3 = wob[c][(ww - i - 2) & wobMask];
            const float c1 = .5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - .5f * y3, c3 = .5f * (y3 - y0) + 1.5f * (y1 - y2);
            crkMid[c] += (crk[c] - crkMid[c]) * .02f; crkGain[c] += (crkMid[c] - crkGain[c]) * .02f;
            x[c] = (i >= 1 ? ((c3 * f + c2) * f + c1) * f + y1 : lerp(y1, y2, f)) * gain[c] * crkGain[c] + thump;
        }
        ww++;

        // ---- misaligned head ----
        const float hd = headR.tick();
        if (hd > 0) x[1] = lerp(x[1], headLp[1].low(x[1], k1500), hd);
        else headLp[1].z = x[1];

        // ---- crushed cassette ----
        {
            const float e = ease(eng[Crush]);
            if (e > 0)
            {
                crushPhase += crushHz(s.t1) / sr;
                if (crushPhase >= 1)
                {
                    crushPhase -= std::floor(crushPhase);
                    const float q = float(1u << (crushBits(s.t2) - 1));
                    for (int c = 0; c < 2; c++)
                    {
                        float y = std::log1p(255 * std::min(1.f, std::fabs(x[c]))) * (1 / 5.5451774f);
                        y = std::floor(y * q + .5f) / q;
                        held[c] = std::copysign(std::expm1(y * 5.5451774f) * (1 / 255.f), x[c]);
                    }
                }
                x[0] = lerp(x[0], held[0], e); x[1] = lerp(x[1], held[1], e);
            }
            else { held[0] = x[0]; held[1] = x[1]; crushPhase = 1; }
        }

        // ---- filters ----
        {
            const float lg = lpGain.tick(), hg = hpGain.tick();
            for (int c = 0; c < 2; c++) x[c] = hpf[c][1].high(hpf[c][0].high(lpf[c][1].low(lpf[c][0].low(x[c])))) * lg * hg;
        }

        // ---- compressor or saturation ----
        {
            const float mag = std::max(std::fabs(x[0]), std::fabs(x[1]));
            compEnv += (mag - compEnv) * (mag > compEnv ? .006f : .00018f);
            compG += (compWant - compG) * .004f;
            const float sat = satR.tick(), tr = trimR.tick();
            const float cg = std::min(compG, 8.f);
            compS += (s.comp - compS) * .002f;
            const float dr = 1 + 7 * compS * compS, make = 1 / (1 + 2.2f * compS * compS);
            const float amount = sat * clampf(compS * 8, 0, 1);
            for (int c = 0; c < 2; c++)
            {
                float y = x[c] * cg;
                // tape saturation, anti-aliased by its integral
                const float u = x[c] * dr, p = adaaX[c], du = u - p;
                const float v = std::fabs(du) > 1e-3f ? (std::sqrt(1 + u * u) - std::sqrt(1 + p * p)) / du : softsat(.5f * (u + p));
                adaaX[c] = u;
                if (amount > 0) y = lerp(y, v * make, amount);
                const float bi = biasR.v;
                if (bi > 0)
                {
                    float z = y > 0 ? y : y * (1 - .75f * bi);
                    z -= clampf(z, -bi * .015f, bi * .015f);
                    dcZ[c] = z - dcX[c] + .998f * dcZ[c]; dcX[c] = z;
                    y = lerp(y, dcZ[c], clampf(bi * 20, 0, 1));
                }
                else { dcX[c] = y; dcZ[c] = y; }
                x[c] = y * tr;
            }
            biasR.tick();
        }

        // ---- the loop eats what the tape made of it ----
        if (rustState == 2 && dubbing && eng[Rust] > 0)
        {
            const double at = hist[(hw - size_t(delay[0] + .5f)) & 8191];
            const float moving = ease(clampf((std::fabs(rustSpeed) - .2f) * 1.6f, 0, 1));      // the write head stands back while the tape turns round
            const float keep = sm[11] >= .995f ? 1.f : std::sqrt(std::max(0.f, sm[11])), e = ease(eng[Rust]) * moving * ease(writeIn);
            keepS += (keep - keepS) * .002f;
            const float y0 = ceil_(x[0], .7f, .25f) * keepS, y1 = ceil_(x[1], .7f, .25f) * keepS;
            if (at >= 0 && lastRust >= 0)
            {
                writeIn = std::min(1.f, writeIn + 1 / (.02f * sr));      // the write head comes in gently
                double d = at - lastRust;
                if (d > rustLen * .5) d -= rustLen;
                if (d < -rustLen * .5) d += rustLen;
                if (d != 0 && std::fabs(d) < 8)
                {
                    const int from = int(std::floor(std::min(lastRust, lastRust + d))) + 1, to = int(std::floor(std::max(lastRust, lastRust + d)));
                    for (int c = from; c <= to; c++)
                    {
                        const float k = clampf(float((c - lastRust) / d), 0, 1);
                        int i = c % rustLen;
                        if (i < 0) i += rustLen;
                        rust.put(i, lerp(rust.at(i, 0), lerp(dubY[0], y0, k), e), lerp(rust.at(i, 1), lerp(dubY[1], y1, k), e));
                    }
                }
            }
            if (at < 0) writeIn = 0;
            lastRust = at; dubY[0] = y0; dubY[1] = y1;
        }
        else { lastRust = -1; writeIn = 0; }
        hw++;

        // ---- reverb after the tape ----
        if (rv > 0)
        {
            float a, b;
            reverb.process(x[0] * feed, x[1] * feed, a, b);
            x[0] = x[0] * (1 - post) + a * post * 1.15f * revFade; x[1] = x[1] * (1 - post) + b * post * 1.15f * revFade;
        }
        else if (rv == 0 && revSign >= 0)
        {
            float a, b;
            reverb.process(0, 0, a, b);
        }
        revSign = rv;

        // ---- the mix: the dry side never went through any of it ----
        const float mix = mixR.tick(), lvl = levelR.tick(), low = lowR.tick(), on = onR.tick();
        float dry[2] = {inL, inR};
        dryLag = ease(eng[Gaps]);
        if (specOn && dryLag > 0)
        {
            const size_t lt = size_t(spectral.latency());
            dry[0] = lerp(inL, dryDl[0][(dw - lt) & 8191], dryLag); dry[1] = lerp(inR, dryDl[1][(dw - lt) & 8191], dryLag);
        }
        dw++;
        const float mag = std::max(std::fabs(inL), std::fabs(inR));
        duckEnv += (mag - duckEnv) * (mag > duckEnv ? .01f : .0002f);
        const float duck = 1 / (1 + sm[4] * sm[4] * 30 * duckEnv);
        const float lk = k160;
        float o[2];
        for (int c = 0; c < 2; c++)
        {
            const float dl = dryLow[c][1].low(dryLow[c][0].low(dry[c], lk), lk), wl = wetLow[c][1].low(wetLow[c][0].low(x[c], lk), lk);
            const float wet = (x[c] + (dl - wl) * low) * duck;
            o[c] = dry[c] * (1 - mix) * lvl + ceil_(wet * mix * lvl, .9f, .09f);
            o[c] = lerp(o[c], ceil_(o[c], .62f, .26f), clampf(mix * 10, 0, 1));      // no peak over 0.88 once any wet is in
        }
        if (on <= .0001f) { outL = inL; outR = inR; }
        else if (on >= .9999f) { outL = o[0]; outR = o[1]; }
        else { outL = lerp(inL, o[0], on); outR = lerp(inR, o[1], on); }
    }

    float rustSpeed = 1, keepS = 1, writeIn = 0;
    bool dubbing = false;
    int specAge = 0;
    double lastRust = -1;
};

}  // namespace ox
