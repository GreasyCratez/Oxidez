// ox_dsp.h - the small building blocks of Oxidez: random motion, filters, the reverb and the spectral data-loss stage.
// No host code. Everything is allocated in prepare().
// MIT, (c) 2026 GreasyCratez.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "gc_memory.h"

namespace ox {

constexpr float kPi = 3.14159265f;
inline float clampf(float x, float lo, float hi) { return x < hi ? (x > lo ? x : lo) : hi; }      // a NaN becomes hi
inline float lerp(float a, float b, float k) { return a + (b - a) * k; }
inline float softsat(float x) { return x / std::sqrt(1 + x * x); }
// straight up to `knee`, then bends towards knee + room
inline float ceil_(float x, float knee, float room)
{
    const float a = std::fabs(x);
    return a < knee ? x : std::copysign(knee + room * softsat((a - knee) / room), x);
}
inline float pole(float hz, float sr) { return 1 - std::exp(-2 * kPi * std::min(hz, .45f * sr) / sr); }

struct Rand
{
    uint32_t s = 0x2545F491u;
    float uni() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(s >> 8) * (1.f / 16777216.f); }
    float bi() { return uni() * 2 - 1; }
};

// Random motion: a smooth curve (Catmull-Rom) through random points set down at random intervals. Never a sine.
struct Wander
{
    float p[4]{}, t = 0, step = 0;
    Rand r;
    void seed(uint32_t s) { r.s = s | 1; for (float& v : p) v = r.bi() * .8f; t = r.uni(); step = 0; }
    // hz = the fastest the points may come; dt = seconds since the last call. Result within about -1..1.
    float tick(float hz, float dt)
    {
        if (step <= 0) step = hz * (.45f + .55f * r.uni());
        t += dt * std::max(step, hz * .3f);
        if (t >= 1)
        {
            t -= std::floor(t);
            p[0] = p[1]; p[1] = p[2]; p[2] = p[3]; p[3] = r.bi();
            step = hz * (.45f + .55f * r.uni());
        }
        const float a = p[1], b = .5f * (p[2] - p[0]), c = p[0] - 2.5f * p[1] + 2 * p[2] - .5f * p[3], d = 1.5f * (p[1] - p[2]) + .5f * (p[3] - p[0]);
        return a + t * (b + t * (c + t * d));
    }
};

// Topology-preserving state variable filter, one stage of 12 dB/oct.
struct Svf
{
    float a1 = 0, a2 = 0, a3 = 0, k = 1, s1 = 0, s2 = 0;
    void set(float g, float q) { k = 1 / q; a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    float low(float x) { const float v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; return v2; }
    float high(float x) { const float v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; return x - k * v1 - v2; }
    void clear() { s1 = s2 = 0; }
};

// A delay line of floats that a preset pick can empty at no cost (gc::Twin), power-of-two sized.
struct Line
{
    gc::Twin<float> b; size_t mask = 0, w = 0;
    void size(size_t atLeast) { size_t n = 1; while (n < atLeast + 4) n <<= 1; b.assign(n, 0.f); mask = n - 1; w = 0; }
    void tend(int n) { b.tend(n); }
    void clear() { b.clear((w + 1) & mask); }
    void push(float x) { w = (w + 1) & mask; b[w] = x; }
    float tap(size_t d) const { return b[(w - d) & mask]; }
    float read(float d) const { const size_t i = size_t(d); const float f = d - float(i), a = b[(w - i) & mask]; return a + (b[(w - i - 1) & mask] - a) * f; }
};

// ---- the reverb: chirp (the springy end) -> four all-passes -> eight lines through a Hadamard matrix ----------------------------
class Reverb
{
    Line line[8], ap[4];
    float lp[8]{}, gain[8]{}, len[8]{}, apx[10]{}, apy[10]{}, apLen[4]{};
    float sr = 44100, damp = 1, spring = 0, feed = 1;
public:
    void prepare(float rate)
    {
        sr = rate;
        static const float ms[8] = {29.7f, 37.1f, 41.9f, 47.3f, 53.9f, 61.7f, 71.3f, 79.9f}, am[4] = {5.3f, 7.9f, 12.1f, 16.7f};
        for (int i = 0; i < 8; i++) { len[i] = std::floor(ms[i] * .001f * sr); line[i].size(size_t(len[i]) + 8); }
        for (int i = 0; i < 4; i++) { apLen[i] = std::floor(am[i] * .001f * sr); ap[i].size(size_t(apLen[i]) + 8); }
        reset();
    }
    void reset() { for (auto& l : line) { l.b.assign(l.b.size(), 0.f); l.w = 0; } for (auto& l : ap) { l.b.assign(l.b.size(), 0.f); l.w = 0; } clearState(); }
    void clearState() { std::fill(lp, lp + 8, 0.f); std::fill(apx, apx + 10, 0.f); std::fill(apy, apy + 10, 0.f); }
    void clear() { for (auto& l : line) l.clear(); for (auto& l : ap) l.clear(); clearState(); }
    void tend(int n) { for (auto& l : line) l.tend(n); for (auto& l : ap) l.tend(n); }
    // d 0..1: short and springy .. longer and smoother .. endless
    void set(float d)
    {
        const bool endless = d > .975f;
        const float rt = .35f * std::pow(90.f, clampf(d / .975f, 0, 1));
        for (int i = 0; i < 8; i++) gain[i] = endless ? 1.f : std::pow(10.f, -3 * len[i] / (rt * sr));
        damp = endless ? 1.f : pole(2600 + 7000 * d, sr);
        spring = clampf(1 - d * 2.2f, 0, 1);
        feed = endless ? .12f : .55f;
    }
    void process(float inL, float inR, float& outL, float& outR)
    {
        float x = .5f * (inL + inR), c = x;
        for (int i = 0; i < 10; i++) { const float y = -.62f * c + apx[i] + .62f * apy[i]; apx[i] = c; apy[i] = y; c = y; }   // chirp
        x = lerp(x, c, spring);
        const float g = .66f - .35f * spring;
        for (int i = 0; i < 4; i++) { const float d = ap[i].tap(size_t(apLen[i])), v = x - g * d; ap[i].push(v); x = d + g * v; }
        float v[8];
        for (int i = 0; i < 8; i++) { const float y = line[i].tap(size_t(len[i])); lp[i] += (y - lp[i]) * damp; v[i] = lp[i] * gain[i]; }
        outL = .5f * (v[0] - v[2] + v[4] - v[6]); outR = .5f * (v[1] - v[3] + v[5] - v[7]);
        for (int s = 1; s < 8; s <<= 1) for (int i = 0; i < 8; i++) if (!(i & s)) { const float a = v[i], b = v[i + s]; v[i] = a + b; v[i + s] = a - b; }
        const float side = .5f * (inL - inR) * feed;
        for (int i = 0; i < 8; i++) line[i].push(ceil_(v[i] * .35355339f + feed * x * .5f + (i & 1 ? -side : side) * .35f, 1.5f, .5f));
    }
};

// ---- spectral data loss -----------------------------------------------------------------------------------------------------
// Short-time Fourier transform with the work cut into jobs spread over the hop, so no block does a whole transform.
//   frame -> FFT (L + j R) -> per channel: blur (magnitudes held, phases let go) and lost bands -> inverse FFT -> overlap-add
// Latency = one frame + one hop.
class Spectral
{
    static constexpr int kMax = 4096;
    std::vector<float> in[2], out[2], re, im, tre, tim, win, twr, twi, mag[2], keep[2], ph[2];
    int N = 1024, H = 256, bits = 10, wpos = 0, count = 0, job = -1, jobs = 0;
    size_t mask = 0;
    Rand r;
    float degrade = 0, blur = 0;
    bool hi = false;

    void bitrev() { for (int i = 1, j = 0; i < N; i++) { int bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j |= bit; if (i < j) { std::swap(re[size_t(i)], re[size_t(j)]); std::swap(im[size_t(i)], im[size_t(j)]); } } }
    void pass(int s, float sign)
    {
        const int h = 1 << s, stride = kMax / (2 * h);
        for (int a = 0; a < N; a += 2 * h)
            for (int k = 0; k < h; k++)
            {
                const float wr = twr[size_t(k * stride)], wi = twi[size_t(k * stride)] * sign;
                const size_t i0 = size_t(a + k), i1 = i0 + size_t(h);
                const float xr = re[i1] * wr - im[i1] * wi, xi = re[i1] * wi + im[i1] * wr;
                re[i1] = re[i0] - xr; im[i1] = im[i0] - xi; re[i0] += xr; im[i0] += xi;
            }
    }
    // the bins lo..hi of the packed spectrum
    void shape(int lo, int top)
    {
        for (int k = lo; k < top; k++)
        {
            const int j = (N - k) & (N - 1);
            const float ar = re[size_t(k)], ai = im[size_t(k)], br = re[size_t(j)], bi = im[size_t(j)];
            float c[2][2] = {{.5f * (ar + br), .5f * (ai - bi)}, {.5f * (ai + bi), .5f * (br - ar)}};   // L, R
            const int band = k >> (hi ? 5 : 3);
            // lost data: whole bands vanish, or repeat what was there before, for a few frames at a time
            const uint32_t h = (uint32_t(band) * 2654435761u) ^ (uint32_t((frame + band * 3) / 5) * 2246822519u);
            const float u = float((h ^ (h >> 15)) * 2654435761u >> 8) * (1.f / 16777216.f);
            const bool lost = u < degrade * degrade * .85f, stale = lost && (h & 0x100);
            for (int ch = 0; ch < 2; ch++)
            {
                float m = std::sqrt(c[ch][0] * c[ch][0] + c[ch][1] * c[ch][1]), cr = c[ch][0], ci = c[ch][1];
                if (blur > 0 && frame > 5)                                 // nothing is held from the half-empty first frames
                {
                    const float held = mag[ch][size_t(k)] = lerp(m, mag[ch][size_t(k)], blur >= .985f ? 1.f : std::sqrt(std::sqrt(blur)) * .985f);
                    float p = ph[ch][size_t(k)] + 2 * kPi * float(k) * float(H) / float(N);
                    p -= 2 * kPi * std::floor(p / (2 * kPi));
                    ph[ch][size_t(k)] = p;
                    const float a = m > 1e-9f ? 1 / m : 0, q = std::min(1.f, blur * 1.5f);
                    float ur = lerp(cr * a, std::cos(p), q), ui = lerp(ci * a, std::sin(p), q);
                    const float n = 1 / std::sqrt(ur * ur + ui * ui + 1e-9f);
                    cr = held * ur * n; ci = held * ui * n;
                }
                else mag[ch][size_t(k)] = m;
                if (stale) { cr = keep[ch][size_t(k)]; ci = 0; }
                else if (lost) { cr = ci = 0; }
                else keep[ch][size_t(k)] = m * .7f;
                c[ch][0] = cr; c[ch][1] = ci;
            }
            re[size_t(k)] = c[0][0] - c[1][1]; im[size_t(k)] = c[0][1] + c[1][0];
            if (j != k) { re[size_t(j)] = c[0][0] + c[1][1]; im[size_t(j)] = c[1][0] - c[0][1]; }
        }
    }
    int frame = 0;
    static constexpr int kShapeParts = 8;
    void run(int i)
    {
        if (i == 0) { for (int k = 0; k < N; k++) { re[size_t(k)] = tre[size_t(k)]; im[size_t(k)] = tim[size_t(k)]; } bitrev(); frame++; return; }
        i -= 1;
        if (i < bits) { pass(i, -1); return; }
        i -= bits;
        if (i < kShapeParts) { const int half = N / 2 + 1; shape(half * i / kShapeParts, half * (i + 1) / kShapeParts); return; }
        i -= kShapeParts;
        if (i == 0) { bitrev(); return; }
        i -= 1;
        if (i < bits) { pass(i, 1); return; }
        // overlap-add: the frame began N + 1 hop ago by the time it is read
        const float norm = 1.f / (float(N) * 1.5f);
        for (int k = 0; k < N; k++)
        {
            const size_t p = size_t(start + k) & mask;
            out[0][p] += re[size_t(k)] * win[size_t(k)] * norm; out[1][p] += im[size_t(k)] * win[size_t(k)] * norm;
        }
    }
    int start = 0;

public:
    void prepare()
    {
        for (int c = 0; c < 2; c++) { in[c].assign(kMax * 4, 0.f); out[c].assign(kMax * 4, 0.f); mag[c].assign(kMax, 0.f); keep[c].assign(kMax, 0.f); ph[c].assign(kMax, 0.f); }
        re.assign(kMax, 0.f); im.assign(kMax, 0.f); tre.assign(kMax, 0.f); tim.assign(kMax, 0.f); win.assign(kMax, 0.f); twr.assign(kMax / 2, 0.f); twi.assign(kMax / 2, 0.f);
        for (int i = 0; i < kMax / 2; i++) { const double a = 6.283185307179586 * i / kMax; twr[size_t(i)] = float(std::cos(a)); twi[size_t(i)] = float(std::sin(a)); }
        mask = kMax * 4 - 1;
        setSize(false, true);
    }
    void setSize(bool hiFi, bool force = false)
    {
        if (hiFi == hi && !force) return;
        hi = hiFi; N = hi ? 4096 : 1024; H = N / 4; bits = hi ? 12 : 10;
        for (int i = 0; i < N; i++) win[size_t(i)] = .5f - .5f * std::cos(2 * kPi * float(i) / float(N));
        jobs = 1 + bits + kShapeParts + 1 + bits + 1;
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; c++) { std::fill(in[c].begin(), in[c].end(), 0.f); std::fill(out[c].begin(), out[c].end(), 0.f); std::fill(mag[c].begin(), mag[c].end(), 0.f); std::fill(keep[c].begin(), keep[c].end(), 0.f); std::fill(ph[c].begin(), ph[c].end(), 0.f); }
        wpos = count = 0; job = -1; frame = 0;
    }
    int latency() const { return N + H; }
    void set(float d, float b) { degrade = d; blur = b; }
    void process(float& l, float& rr)
    {
        const size_t p = size_t(wpos) & mask;
        in[0][p] = l; in[1][p] = rr;
        l = out[0][p]; rr = out[1][p];
        out[0][p] = out[1][p] = 0;
        wpos = int((wpos + 1) & int(mask));
        if (++count >= H)
        {
            while (job >= 0 && job < jobs) run(job++);                  // (never left over in practice)
            count = 0;
            // the newest N samples, windowed, are set aside for the jobs
            for (int k = 0; k < N; k++) { const size_t q = size_t(wpos - N + k) & mask; tre[size_t(k)] = in[0][q] * win[size_t(k)]; tim[size_t(k)] = in[1][q] * win[size_t(k)]; }
            start = int((wpos - 1 + H) & int(mask));                                  // read again one hop after the frame's end
            start = int((start + 1) & int(mask));
            job = 0;
        }
        else if (job >= 0 && job < jobs)
        {
            const int due = std::min(jobs, (count * jobs) / (H - 8) + 1);
            while (job < due) run(job++);
        }
    }
};

}  // namespace ox
