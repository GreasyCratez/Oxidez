// Demo renders: four sources (drum loop, 808, chord, bass) through a handful of programs, to build/demos/.
#include "mpc_plugin.h"
#include "../src/gc_preset_report.h"
#undef GC_PLUGIN_ENTRY
#define GC_PLUGIN_ENTRY(C)
#include "../src/Oxidez.cpp"
#include <cstdio>
#include <string>
#include <vector>

using V = std::vector<float>;
static const float SR = 48000;
static const int N = int(SR * 8);

static float noise() { static unsigned s = 12345; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(s >> 8) / 8388608.f - 1; }
static V drums()
{
    V x(N, 0.f); const int step = int(SR * 60 / 90 / 4);
    for (int i = 0; i < N; i++)
    {
        const int s = (i / step) % 16; const float t = float(i % step) / SR;
        if (s == 0 || s == 7 || s == 10) x[i] += .55f * std::sin(6.2832f * (48 + 90 * std::exp(-t * 30)) * t) * std::exp(-t * 12);
        if (s == 4 || s == 12) x[i] += .3f * noise() * std::exp(-t * 24) + .2f * std::sin(6.2832f * 185 * t) * std::exp(-t * 20);
        if (s % 2 == 0) x[i] += .08f * noise() * std::exp(-t * 90);
    }
    return x;
}
static V eight() { V x(N, 0.f); const int len = int(SR * 1.333f); for (int i = 0; i < N; i++) { const float t = float(i % len) / SR, f = (i / len) % 2 ? 41.2f : 55.f; x[i] = .6f * std::sin(6.2832f * (f * t + 1.2f * (1 - std::exp(-t * 25)))) * std::exp(-t * 2.2f) * std::min(1.f, t * 500); } return x; }
static V chord() { V x(N, 0.f); const float f[4] = {220.f, 261.63f, 329.63f, 392.f}; const int len = int(SR * 2); for (int i = 0; i < N; i++) { const float t = float(i % len) / SR, T = float(i) / SR; float a = 0; for (float h : f) for (int k = 1; k <= 4; k++) a += std::sin(6.2832f * h * k * T) / float(k * k); x[i] = .09f * a * std::min(1.f, t * 40) * std::exp(-t * .8f) * std::min(1.f, (2 - t) * 40); } return x; }
static V bass() { V x(N, 0.f); const float n[8] = {55, 55, 65.41f, 55, 73.42f, 65.41f, 49, 55}; const int len = int(SR * .5f); float y = 0; for (int i = 0; i < N; i++) { const float t = float(i % len) / SR, f = n[(i / len) % 8]; const float saw = 2 * std::fmod(f * float(i) / SR, 1.f) - 1; y += (saw - y) * (.02f + .12f * std::exp(-t * 9)); x[i] = .55f * y * std::min(1.f, t * 300) * std::min(1.f, (.5f - t) * 100); } return x; }

static void wav(const std::string& path, const V& l, const V& r)
{
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    const unsigned data = unsigned(l.size() * 4), riff = 36 + data, sr = unsigned(SR), bps = sr * 4; const unsigned short one = 1, two = 2, four = 4, bits = 16; const unsigned sixteen = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&sixteen, 4, 1, f); std::fwrite(&one, 2, 1, f); std::fwrite(&two, 2, 1, f); std::fwrite(&sr, 4, 1, f); std::fwrite(&bps, 4, 1, f); std::fwrite(&four, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&data, 4, 1, f);
    for (size_t i = 0; i < l.size(); i++) for (float v : {l[i], r[i]}) { const short s = short(std::lround(std::max(-1.f, std::min(1.f, v)) * 32767)); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}

int main(int argc, char** argv)
{
    const std::string out = argc > 1 ? argv[1] : ".";
    const struct { const char* name; V x; } src[] = {{"drums", drums()}, {"808", eight()}, {"chord", chord()}, {"bass", bass()}};
    const char* progs[] = {"Init", "Worn Out Mix", "Telephone Booth", "Cathedral Reel", "Carousel Minor 9", "Power Cut", "Chop Eighths", "Slow Rot", "Frosted Glass", "Bent: Slipping Belt"};
    for (const auto& s : src)
    {
        double e = 0; for (float v : s.x) e += double(v) * v;
        std::printf("%-6s dry: %.1f dB rms\n", s.name, 10 * std::log10(e / s.x.size()));
        for (const char* p : progs)
        {
            Oxidez g; g.prepare(SR, 512);
            int k = -1; for (int i = 0; i < g.numPrograms(); i++) if (std::string(g.programName(i)) == p) k = i;
            if (k < 0) { std::printf("  no program %s\n", p); return 1; }
            g.setProgram(k);
            const int mode = int(g.get(pMode)); const bool latch = g.get(pTouch) > .5f;
            const bool takes = mode == ox::Carousel || mode == ox::Rust, held = !latch && (mode == ox::Brake || mode == ox::Stutter || takes);
            V l(N), r(N); double ppq = 0; float top = 0; double sum = 0;
            for (int at = 0; at < N; at += 128)
            {
                const float t = at / SR; const int n = std::min(128, N - at);
                if (held) { if (takes) g.set(pTouch, (t < 1.4f || (t > 2 && t < 7)) ? 1.f : 0.f); else g.set(pTouch, (t > 3 && t < 5) ? 1.f : 0.f); }
                const float* in[] = {&s.x[at], &s.x[at]}; float* o[] = {&l[at], &r[at]};
                mpc::ProcessContext c; c.inputs = in; c.outputs = o; c.numInputs = c.numOutputs = 2; c.numFrames = n; c.sampleRate = SR;
                c.transport.valid = c.transport.tempoValid = c.transport.ppqValid = c.transport.playing = true; c.transport.bpm = 90; c.transport.ppqPos = ppq; ppq += n * 90 / (60.0 * SR);
                g.process(c);
            }
            for (int i = 0; i < N; i++) { top = std::max({top, std::fabs(l[i]), std::fabs(r[i])}); sum += .5 * (double(l[i]) * l[i] + double(r[i]) * r[i]); }
            std::printf("  %-20s %.1f dB rms, peak %.2f\n", p, 10 * std::log10(sum / N + 1e-20), top);
            std::string file = out + "/" + s.name + " - " + p; for (char& ch : file) if (ch == ':') ch = ' ';
            wav(file + ".wav", l, r);
        }
    }
    return 0;
}
