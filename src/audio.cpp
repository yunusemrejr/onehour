#include "audio.h"
#include <SDL2/SDL.h>
#include <chrono>

Audio g_audio;

namespace {
const float TAU = 6.2831853f;
const float BED_LOOP = 7.5f;   // seconds in one ambience loop: every LFO in a bed runs whole cycles over it, so the loop repeats cleanly
const float BED_FADE = 0.5f;   // the wrap is a crossfade of this length (a bed is synthesized 8 s long and cut to BED_LOOP)
enum { BED_WIND, BED_SEA, BED_RAIN, BED_STORM, BED_BATTLE };
constexpr float MASTER_LEVEL = 0.8f;

// RBJ biquad (type 0 low-pass, 1 high-pass, 2 band-pass with 0 dB peak). Swept filters re-tune it every few samples, which is cheap enough.
struct Bq {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    void set(int type, float fc, float q) {
        fc = clampf(fc, 20.0f, AUDIO_RATE * 0.45f);
        float w = TAU * fc / AUDIO_RATE, c = std::cos(w), al = std::sin(w) / (2 * q), a0 = 1 + al;
        float n0 = type == 0 ? (1 - c) / 2 : (type == 1 ? (1 + c) / 2 : al);
        float n1 = type == 0 ? 1 - c : (type == 1 ? -(1 + c) : 0.0f);
        float n2 = type == 2 ? -al : n0;
        b0 = n0 / a0; b1 = n1 / a0; b2 = n2 / a0; a1 = -2 * c / a0; a2 = (1 - al) / a0;
    }
    float operator()(float x) {
        float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};

// ------------------------------------------------------------ synthesis helpers
struct Synth {
    std::vector<float> buf;
    Rng rng;
    bool finished = false;
    explicit Synth(float seconds, u64 seed = 0xC0FFEE) : rng(seed) { buf.assign((size_t)(seconds * AUDIO_RATE) + 1, 0.0f); }
    int n() const { return (int)buf.size(); }
    float total() const { return buf.size() / (float)AUDIO_RATE; }
    // attack ramps up linearly, then the level falls off exponentially (time constant decay) and stops at total
    static float env(float t, float attack, float decay, float total) {
        if (t < attack) return t / attack;
        return std::exp(-(t - attack) / std::max(decay, 1e-4f)) * (t < total ? 1.0f : 0.0f);
    }
    static float ad(float t, float attack, float decay) {
        return t < attack ? t / attack : std::exp(-(t - attack) / std::max(decay, 1e-4f));
    }
    // adds f(tt, k) over [start, start + dur): tt = seconds since start, k = tt / dur (0..1 across the event)
    template <class F> void add(float start, float dur, F f) {
        int base = (int)(start * AUDIO_RATE);
        int s0 = std::max(0, base), s1 = std::min(n(), (int)((start + dur) * AUDIO_RATE));
        for (int i = s0; i < s1; i++) { float tt = (i - base) / (float)AUDIO_RATE; buf[i] += f(tt, tt / dur); }
    }
    // sine (optionally with 2nd/3rd harmonics) sweeping f0 -> f1 exponentially
    void sweep(float f0, float f1, float amp, float attack, float decay, float harm = 0, float start = 0, float dur = -1) {
        if (dur < 0) dur = total() - start;
        float ph = 0, lr = std::log(f1 / f0);
        add(start, dur, [&](float tt, float k) {
            ph += TAU * f0 * std::exp(lr * k) / AUDIO_RATE;
            float v = std::sin(ph);
            if (harm > 0) v = v * (1 - harm) + harm * (std::sin(ph * 2) * 0.5f + std::sin(ph * 3) * 0.33f);
            return v * amp * env(tt, attack, decay, dur);
        });
    }
    // FM tone: a carrier gliding fc0 -> fc1 with a modulator at ratio x its pitch; the index (metallic bite) falls from i0 to i1
    void fm(float fc0, float fc1, float ratio, float i0, float i1, float amp, float attack, float decay, float start, float dur) {
        float pc = 0, pm = 0, lr = std::log(fc1 / fc0);
        add(start, dur, [&](float tt, float k) {
            float fc = fc0 * std::exp(lr * k);
            pc += TAU * fc / AUDIO_RATE; pm += TAU * fc * ratio / AUDIO_RATE;
            return std::sin(pc + (i0 + (i1 - i0) * k) * std::sin(pm)) * amp * env(tt, attack, decay, dur);
        });
    }
    // a square with a softening sine (buzzes without the harshness of a pure square)
    void square(float f, float amp, float attack, float decay, float start, float dur) {
        float ph = 0;
        add(start, dur, [&](float tt, float) {
            ph += f / AUDIO_RATE; if (ph > 1) ph -= 1;
            float v = (ph < 0.5f ? 1.0f : -1.0f) * 0.6f + std::sin(ph * TAU) * 0.4f;
            return v * amp * env(tt, attack, decay, dur);
        });
    }
    // filtered noise burst; lp in [0,1] is a one-pole low-pass coefficient swept lp0 -> lp1 (1 = raw noise)
    void noise(float amp, float attack, float decay, float lp0, float lp1, float start = 0, float dur = -1) {
        if (dur < 0) dur = total() - start;
        float y = 0;
        add(start, dur, [&](float tt, float k) {
            y += (rng.f(-1, 1) - y) * (lp0 + (lp1 - lp0) * k);
            return y * amp * env(tt, attack, decay, dur);
        });
    }
    // band-passed noise, centre swept fc0 -> fc1 (a click, a body, a whoosh)
    void bpNoise(float fc0, float fc1, float q, float amp, float attack, float decay, float start = 0, float dur = -1) {
        if (dur < 0) dur = total() - start;
        Bq b; int c = 0;
        add(start, dur, [&](float tt, float k) {
            if ((c++ & 15) == 0) b.set(2, fc0 * std::pow(fc1 / fc0, k), q);
            return b(rng.f(-1, 1)) * amp * ad(tt, attack, decay);
        });
    }
    // brown noise (a leaky integrator: all rumble, no hiss) under an envelope e(tt, k)
    template <class E> void brown(float amp, float start, float dur, E e) {
        float y = 0;
        add(start, dur, [&](float tt, float k) {
            y = y * 0.9992f + rng.f(-1, 1) * 0.02f;
            return y * amp * e(tt, k);
        });
    }
    void brownAD(float amp, float attack, float decay, float start, float dur) {
        brown(amp, start, dur, [&](float tt, float) { return ad(tt, attack, decay); });
    }
    // random clicks (debris, arcing, grit): about `rate` a second, each a band-passed snap dying in `decay` seconds, thinning out by `taper` over dur
    void crackle(float start, float dur, float rate, float amp, float decay, float fc, float taper = 0) {
        Bq b; b.set(2, fc, 1.2f);
        float e = 0, dk = std::exp(-1 / (decay * AUDIO_RATE)), p = rate / AUDIO_RATE;
        add(start, dur, [&](float, float k) {
            if (rng.f() < p) e = amp * rng.f(0.4f, 1.0f) * (1 - taper * k);
            e *= dk;
            return b(rng.f(-1, 1)) * e;
        });
    }
    // rain: droplet ticks, each a short sine blip at a random pitch in [fLo, fHi]
    void drops(float start, float dur, float rate, float amp, float fLo, float fHi) {
        float e = 0, ph = 0, w = 0, dk = std::exp(-1 / (0.0018f * AUDIO_RATE)), p = rate / AUDIO_RATE;
        add(start, dur, [&](float, float) {
            if (rng.f() < p) { e = amp * rng.f(0.2f, 1.0f); w = TAU * rng.f(fLo, fHi) / AUDIO_RATE; ph = 0; }
            float v = std::sin(ph) * e;
            ph += w; e *= dk;
            return v;
        });
    }
    // a soft bell for the UI: a sine with a quiet octave and twelfth, fast attack, and the upper partials dying first
    void bell(float f, float amp, float start, float dur, float decay) {
        add(start, dur, [&](float tt, float) {
            float e = ad(tt, 0.003f, decay);
            return amp * e * (std::sin(TAU * f * tt) + 0.22f * std::exp(-tt / (decay * 0.5f)) * std::sin(TAU * 2 * f * tt)
                              + 0.07f * std::exp(-tt / (decay * 0.25f)) * std::sin(TAU * 3 * f * tt));
        });
    }
    void tone(float f, float amp, float start, float dur, float attack = 0.005f, float decay = 0.08f) {
        sweep(f, f, amp, attack, decay, 0.25f, start, dur);
    }
    // a bed as a seamless loop: the last `fadeSec` are equal-power blended over the first, then cut off (the seam is then two adjacent samples)
    void loop(float fadeSec) {
        int fade = (int)(fadeSec * AUDIO_RATE), m = n() - fade;
        for (int i = 0; i < fade; i++) {
            float k = i / (float)fade * 1.5707963f;
            buf[i] = buf[i] * std::sin(k) + buf[m + i] * std::cos(k);
        }
        buf.resize(m);
    }
    void normalize(float peak) {
        float m = 0; for (auto v : buf) m = std::max(m, std::abs(v));
        if (m > 1e-5f) for (auto& v : buf) v *= peak / m;
    }
    // Early reflections: a handful of decaying taps give a clip its own small room even before the mixer's reverb send.
    void room(float mix, float spread = 1.0f) {
        static const float T[4] = { 0.0093f, 0.0171f, 0.0281f, 0.0397f };
        static const float G[4] = { 0.44f, 0.30f, 0.20f, 0.13f };
        std::vector<float> d = buf;
        for (int k = 0; k < 4; k++) {
            size_t off = (size_t)(T[k] * spread * AUDIO_RATE);
            float g = G[k] * mix;
            for (size_t i = off; i < buf.size(); i++) buf[i] += d[i - off] * g;
        }
    }
    // Master polish for a clip: click-free edges, DC removal, gentle tanh tube warmth, peak normalization with optional
    // RMS targeting (clamped so the peak stays the ceiling), so one-shots sit in consistent loudness bands.
    void finish(float peak, float drive = 1.15f, float rmsTarget = 0) {
        finished = true;
        int n_ = n(), fi = std::min(n_, (int)(0.0004f * AUDIO_RATE)), fo = std::min(n_ / 3, (int)(0.02f * AUDIO_RATE));
        for (int i = 0; i < fi; i++) buf[i] *= i / (float)fi;
        for (int i = 0; i < fo; i++) buf[n_ - 1 - i] *= i / (float)fo;
        double mean = 0; for (float v : buf) mean += v; mean /= n_;
        for (auto& v : buf) v -= (float)mean;
        float m = 0; for (float v : buf) m = std::max(m, std::abs(v));
        if (m > 1e-6f) for (auto& v : buf) v /= m;
        if (drive > 1.001f) {
            float inv = 1.0f / std::tanh(drive);
            for (auto& v : buf) v = std::tanh(v * drive) * inv;
        }
        m = 0; double sq = 0;
        for (float v : buf) { m = std::max(m, std::abs(v)); sq += (double)v * v; }
        if (m < 1e-6f) return;
        float g = peak / m;
        if (rmsTarget > 0) {
            float rms = (float)std::sqrt(sq / n_) * g;
            if (rms > 1e-5f) g *= clampf(rmsTarget / rms, 0.7f, 1.3f);
            if (m * g > peak) g = peak / m;
        }
        for (auto& v : buf) v *= g;
    }
    void done(float peak, float drive = 1.15f, float rmsTarget = 0) { finish(peak, drive, rmsTarget); }
    // scale to an RMS level (beds are judged by their average loudness), but never above peakMax
    void normRms(float rms, float peakMax) {
        // a leaky integrator (brown noise) carries a small offset: remove it, so a bed has no DC to thump the speakers
        double mean = 0;
        for (float v : buf) mean += v;
        mean /= buf.size();
        for (auto& v : buf) v -= (float)mean;
        double sq = 0; float pk = 0;
        for (float v : buf) { sq += v * v; pk = std::max(pk, std::abs(v)); }
        if (sq <= 0 || pk <= 0) return;
        float g = rms / std::sqrt((float)(sq / buf.size()));
        if (pk * g > peakMax) g = peakMax / pk;
        for (auto& v : buf) v *= g;
    }
};

// sends (fraction of a voice that goes to the room): blasts and cannon are wet, small arms barely, UI not at all
float sendOf(Sound s) {
    switch (s) {
    case SND_RIFLE: return 0.08f;
    case SND_MG: return 0.04f;
    case SND_LASER: case SND_LASER_HEAVY: case SND_ARC: return 0.12f;
    case SND_CANNON: return 0.3f;
    case SND_ROCKET: case SND_AIR: case SND_JET: case SND_SPLASH: case SND_SHELL_IMPACT: case SND_EMP: return 0.22f;
    case SND_RAIL: return 0.25f;
    case SND_EXPLODE_S: case SND_SHIPHORN: case SND_COLLAPSE: return 0.3f;
    case SND_EXPLODE_M: case SND_EXPLODE_L: return 0.4f;
    case SND_THUNDER: return 0.5f;
    case SND_NUKE: return 0.6f;
    default: return 0.0f;
    }
}

// soft knee above 0.75: linear below it, then a tanh roll-off that never reaches 1 (the limiter keeps the peaks near 0.9 beforehand)
float knee(float x) {
    const float K = 0.75f;
    float a = std::abs(x);
    if (a <= K) return x;
    float y = K + (1 - K) * std::tanh((a - K) / (1 - K));
    return x < 0 ? -y : y;
}

// 16-bit stereo WAV. Mono sources are written to both channels.
void writeWav(const std::string& path, const std::vector<float>& d, bool stereo = false) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { printf("  cannot write %s\n", path.c_str()); return; }
    const uint32_t rate = AUDIO_RATE, dataBytes = (uint32_t)d.size() * (stereo ? 2 : 4);
    unsigned char h[44];
    auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) h[at + i] = (unsigned char)(v >> (8 * i)); };
    auto put16 = [&](int at, uint32_t v) { h[at] = (unsigned char)v; h[at + 1] = (unsigned char)(v >> 8); };
    memcpy(h, "RIFF", 4); put32(4, 36 + dataBytes); memcpy(h + 8, "WAVEfmt ", 8); put32(16, 16); put16(20, 1); put16(22, 2);
    put32(24, rate); put32(28, rate * 4); put16(32, 4); put16(34, 16); memcpy(h + 36, "data", 4); put32(40, dataBytes);
    fwrite(h, 1, 44, f);
    std::vector<unsigned char> pcm(dataBytes);
    for (size_t i = 0; i < pcm.size() / 2; i++) {
        u16 v = (u16)(int16_t)std::lrintf(clampf(d[stereo ? i : i / 2], -1, 1) * 32767.0f);
        pcm[i * 2] = (unsigned char)v;
        pcm[i * 2 + 1] = (unsigned char)(v >> 8);
    }
    fwrite(pcm.data(), 1, pcm.size(), f);
    fclose(f);
}
}

// ------------------------------------------------------------ reverb
void Reverb::init() {
    // the right channel's delays are a little longer than the left's, so the room is not mono
    static const int CL[2][4] = { { 1116, 1277, 1422, 1557 }, { 1139, 1300, 1445, 1580 } };
    static const int AL[2][2] = { { 556, 341 }, { 579, 364 } };
    for (int ch = 0; ch < 2; ch++) {
        for (int c = 0; c < 4; c++) { comb[ch][c].buf.assign(CL[ch][c], 0.0f); comb[ch][c].pos = 0; comb[ch][c].store = 0; }
        for (int a = 0; a < 2; a++) { ap[ch][a].buf.assign(AL[ch][a], 0.0f); ap[ch][a].pos = 0; }
    }
}

void Reverb::process(float in, float& outL, float& outR) {
    float o[2];
    // The bias prevents floating-point denormals as a tail goes quiet.
    const float input = in * 0.1f + 1e-20f;
    for (int ch = 0; ch < 2; ch++) {
        float acc = 0;
        for (auto& c : comb[ch]) {
            float y = c.buf[c.pos];
            c.store = y * (1 - damp) + c.store * damp;
            c.buf[c.pos] = input + c.store * feedback;
            if (++c.pos >= (int)c.buf.size()) c.pos = 0;
            acc += y;
        }
        for (auto& a : ap[ch]) {
            float bo = a.buf[a.pos];
            float y = bo - acc;
            a.buf[a.pos] = acc + bo * 0.5f;
            if (++a.pos >= (int)a.buf.size()) a.pos = 0;
            acc = y;
        }
        o[ch] = acc;
    }
    outL = o[0]; outR = o[1];
}

// ------------------------------------------------------------ synthesis
void Audio::synthAll() {
    auto t0 = std::chrono::steady_clock::now();
    reverb.init();
    // each clip is peak-normalized to its own level (UI quiet, blasts loud). Guns and blasts get AUDIO_VARIANTS takes (other seeds and a
    // few percent of pitch), so repeated shots do not sound identical.
    auto make = [&](int id, float sec, int nv, float peak, auto gen) {
        clips[id].nv = nv;
        for (int v = 0; v < nv; v++) {
            Synth s(sec, 0xC0FFEEull + 7919ull * (v + 1) + 104729ull * (u64)id);
            gen(s, 1 + 0.06f * (v - 1));
            if (!s.finished) s.finish(peak, 1.15f, 0);
            clips[id].var[v] = std::move(s.buf);
        }
    };
    make(SND_RIFLE, 0.18f, 3, 0.45f, [](Synth& s, float vf) {
        s.bpNoise(4200 * vf, 4200 * vf, 1.1f, 1.0f, 0.0003f, 0.0018f, 0, 0.012f);   // supersonic crack
        s.bpNoise(1250 * vf, 850 * vf, 1.6f, 0.85f, 0.0008f, 0.017f, 0, 0.10f);     // chest body
        s.sweep(190 * vf, 62 * vf, 0.65f, 0.0008f, 0.026f, 0.15f, 0, 0.14f);        // low punch
        s.noise(0.28f, 0.004f, 0.055f, 0.35f, 0.04f, 0, 0.18f);                     // pressure tail
        s.bpNoise(2600 * vf, 1800 * vf, 2.5f, 0.18f, 0.0005f, 0.004f, 0.028f, 0.03f); // bolt cycle
        s.room(0.35f, 0.8f);
        s.done(0.45f, 1.7f, 0.075f);
    });
    make(SND_MG, 0.075f, 3, 0.35f, [](Synth& s, float vf) {
        s.bpNoise(4600 * vf, 4600 * vf, 1.0f, 1.0f, 0.0003f, 0.0014f, 0, 0.008f);
        s.bpNoise(1700 * vf, 1200 * vf, 1.4f, 0.8f, 0.0006f, 0.010f, 0, 0.05f);
        s.sweep(240 * vf, 95 * vf, 0.5f, 0.0005f, 0.012f, 0.2f, 0, 0.05f);
        s.noise(0.18f, 0.001f, 0.02f, 0.32f, 0.08f, 0, 0.075f);
        s.done(0.35f, 1.8f, 0.065f);
    });
    make(SND_LASER, 0.22f, 3, 0.42f, [](Synth& s, float vf) {
        s.fm(2100 * vf, 430, 1.5f, 2.8f, 0.35f, 0.8f, 0.001f, 0.075f, 0, 0.22f);   // FM zap gliding down
        s.fm(4200 * vf, 800, 0.5f, 1.2f, 0.2f, 0.2f, 0.001f, 0.04f, 0, 0.16f);     // bright sparkle
        s.sweep(105 * vf, 55, 0.5f, 0.002f, 0.06f, 0, 0, 0.18f);                    // body
        s.bpNoise(5200 * vf, 3000 * vf, 2.6f, 0.14f, 0.0005f, 0.009f, 0, 0.04f);   // ionized air
        s.room(0.2f);
        s.done(0.42f, 1.4f, 0.115f);
    });
    make(SND_LASER_HEAVY, 0.42f, 3, 0.55f, [](Synth& s, float vf) {
        s.fm(950 * vf, 125, 1.5f, 3.2f, 0.4f, 0.85f, 0.003f, 0.13f, 0, 0.42f);      // charged zap
        s.fm(1900 * vf, 300, 3.0f, 1.6f, 0.5f, 0.25f, 0.003f, 0.09f, 0, 0.3f);     // metallic overtone
        s.sweep(95 * vf, 38, 0.75f, 0.008f, 0.22f, 0.1f, 0, 0.42f);                 // sub drop
        s.bpNoise(2600 * vf, 800, 0.9f, 0.16f, 0.002f, 0.055f, 0, 0.14f);           // hiss
        s.room(0.28f, 1.1f);
        s.done(0.55f, 1.6f, 0.125f);
    });
    make(SND_ARC, 0.3f, 3, 0.5f, [](Synth& s, float vf) {
        for (int k = 0; k < 10; k++) {                                               // electric snaps over a hum
            float st = k * 0.027f + s.rng.f(0, 0.012f), a = s.rng.f(0.45f, 1.0f);
            s.bpNoise(s.rng.f(2600, 4400) * vf, s.rng.f(2400, 3600) * vf, 3.5f, a, 0.0004f, 0.0045f, st, 0.02f);
            s.square(58 + s.rng.f(-15, 15), 0.32f * a, 0.001f, 0.02f, st, 0.03f);
        }
        s.sweep(58, 58, 0.22f, 0.01f, 0.12f, 0.4f, 0, 0.3f);                        // mains hum bed
        s.sweep(3200 * vf, 900, 0.28f, 0.001f, 0.04f, 0.5f, 0, 0.3f);
        s.room(0.2f);
        s.done(0.50f, 1.5f, 0.12f);
    });
    make(SND_CANNON, 0.5f, 3, 0.75f, [](Synth& s, float vf) {
        s.bpNoise(2100 * vf, 800, 0.8f, 0.75f, 0.0006f, 0.012f, 0, 0.06f);          // muzzle crack
        s.sweep(78 * vf, 40, 1.0f, 0.002f, 0.16f, 0.18f, 0, 0.34f);                 // deep dropping thump
        s.sweep(170 * vf, 85, 0.5f, 0.001f, 0.05f, 0.2f, 0, 0.12f);                 // body
        s.brownAD(0.55f, 0.008f, 0.28f, 0, 0.5f);                                    // rumble tail
        s.noise(0.25f, 0.001f, 0.06f, 0.5f, 0.08f, 0, 0.18f);                       // muzzle wash
        s.room(0.4f, 1.2f);
        s.done(0.75f, 1.7f, 0.20f);
    });
    make(SND_ROCKET, 0.5f, 3, 0.45f, [](Synth& s, float vf) {
        s.noise(0.85f, 0.0004f, 0.010f, 0.95f, 0.45f, 0, 0.03f);                    // ignition pop
        s.bpNoise(420 * vf, 2400, 1.3f, 0.65f, 0.4f, 0.018f, 0, 0.5f);              // exhaust whoosh climbing
        s.square(82 * vf, 0.18f, 0.02f, 0.16f, 0, 0.5f);                            // motor buzz
        s.bpNoise(1800, 700, 0.8f, 0.3f, 0.02f, 0.12f, 0.08f, 0.42f);               // smoke tail
        s.sweep(180 * vf, 520, 0.22f, 0.015f, 0.14f, 0.3f, 0, 0.5f);
        s.room(0.25f);
        s.done(0.45f, 1.45f, 0.085f);
    });
    make(SND_RAIL, 0.5f, 3, 0.7f, [](Synth& s, float vf) {
        s.sweep(240 * vf, 2800, 0.34f, 0.12f, 0.12f, 0.15f, 0, 0.28f);              // charge whine
        s.fm(1200 * vf, 3600, 0.5f, 0.8f, 0.2f, 0.16f, 0.05f, 0.06f, 0, 0.28f);    // coil harmonic
        s.bpNoise(5200 * vf, 2600, 1.1f, 1.0f, 0.0003f, 0.010f, 0.28f, 0.05f);      // bright crack
        s.sweep(170 * vf, 38, 0.9f, 0.003f, 0.18f, 0.1f, 0.28f, 0.22f);             // sub
        s.fm(880 * vf, 660, 2.7f, 1.5f, 0.3f, 0.22f, 0.004f, 0.09f, 0.29f, 0.18f); // rail ring
        s.noise(0.22f, 0.01f, 0.1f, 0.4f, 0.05f, 0.28f, 0.22f);                     // tail
        s.room(0.35f, 1.2f);
        s.done(0.70f, 1.5f, 0.15f);
    });
    make(SND_EXPLODE_S, 0.6f, 3, 0.65f, [](Synth& s, float vf) {
        s.bpNoise(2800 * vf, 2800 * vf, 0.8f, 1.0f, 0.0003f, 0.004f, 0, 0.02f);      // transient crack
        s.sweep(95 * vf, 30, 0.9f, 0.003f, 0.15f, 0, 0, 0.5f);                       // low boom
        s.brownAD(0.6f, 0.004f, 0.24f, 0, 0.6f);                                      // rumble tail
        s.crackle(0.02f, 0.5f, 35, 0.22f, 0.004f, 2500);                              // debris
    });
    make(SND_EXPLODE_M, 0.9f, 3, 0.75f, [](Synth& s, float vf) {
        s.bpNoise(2600 * vf, 2600 * vf, 0.8f, 1.0f, 0.0004f, 0.006f, 0, 0.03f);
        s.sweep(85 * vf, 28, 0.9f, 0.004f, 0.3f, 0, 0, 0.8f);
        s.brownAD(0.7f, 0.006f, 0.35f, 0, 0.9f);
        s.crackle(0.03f, 0.7f, 45, 0.2f, 0.005f, 2000);
    });
    make(SND_EXPLODE_L, 1.4f, 3, 0.85f, [](Synth& s, float vf) {
        s.bpNoise(2200 * vf, 1000, 0.7f, 1.0f, 0.0005f, 0.008f, 0, 0.04f);           // crack
        s.sweep(75 * vf, 24, 1.0f, 0.008f, 0.42f, 0, 0, 1.2f);                       // boom
        s.sweep(160 * vf, 50, 0.35f, 0.002f, 0.08f, 0, 0, 0.3f);                     // body
        s.brownAD(0.9f, 0.01f, 0.5f, 0, 1.4f);                                        // long rumble
        s.crackle(0.05f, 1.2f, 60, 0.18f, 0.005f, 2000, 0.5f);                       // debris, thinning out
        s.noise(0.3f, 0.005f, 0.15f, 0.3f, 0.05f, 0, 0.5f);                          // whomp
    });
    make(SND_NUKE, 7.5f, 1, 0.92f, [](Synth& s, float) {
        s.bpNoise(5000, 2500, 0.6f, 1.0f, 0.0002f, 0.012f, 0, 0.08f);               // blinding crack
        s.sweep(2600, 900, 0.5f, 0.0005f, 0.06f, 0.2f, 0, 0.25f);                   // white-hot flash tone
        s.sweep(38, 24, 1.0f, 0.4f, 3.5f, 0, 0, 7.0f);                              // enormous sub, slowly falling
        float y = 0;                                                                  // the rolling roar: swells for 1.2 s, then fades
        s.add(0, 7.5f, [&](float tt, float) {
            y = y * 0.9992f + s.rng.f(-1, 1) * 0.02f;
            float e = tt < 1.2f ? std::pow(tt / 1.2f, 1.5f) : std::exp(-(tt - 1.2f) / 1.8f);
            return y * 0.9f * e;
        });
        s.sweep(70, 26, 0.9f, 0.01f, 0.6f, 0, 1.4f, 3.0f);                          // the shock wave's second boom
        s.crackle(0.8f, 5.0f, 40, 0.12f, 0.01f, 1500, 0.4f);                         // debris after
    });
    make(SND_THUNDER, 5.0f, 1, 0.9f, [](Synth& s, float) {
        s.bpNoise(4500, 2500, 0.7f, 1.0f, 0.0002f, 0.02f, 0, 0.12f);               // the sharp crack
        s.sweep(120, 60, 0.8f, 0.001f, 0.25f, 0, 0, 0.8f);                           // a thump under it
        float y = 0;                                                                  // four seconds of rolling rumble
        s.add(0.05f, 4.95f, [&](float tt, float) {
            y = y * 0.9992f + s.rng.f(-1, 1) * 0.02f;
            float roll = 0.5f + 0.5f * std::sin(TAU * 0.7f * tt);
            return y * 0.8f * roll * std::exp(-tt / 2.2f) * std::min(1.0f, tt / 0.2f);
        });
        s.sweep(45, 30, 0.7f, 0.2f, 2.5f, 0, 0.1f, 4.5f);                            // sub
    });
    make(SND_SPLASH, 0.9f, 3, 0.5f, [](Synth& s, float vf) {
        s.bpNoise(1600 * vf, 500, 1.0f, 1.0f, 0.002f, 0.14f, 0, 0.5f);              // the plunge
        s.bpNoise(6000, 3500, 0.6f, 0.35f, 0.001f, 0.12f, 0, 0.35f);                // the hiss of the spray
        for (int k = 0; k < 9; k++) {                                                 // bubbles rising to the surface
            float st = 0.12f + k * 0.07f * s.rng.f(0.6f, 1.4f);
            s.sweep(500 * vf + s.rng.f(0, 300), 1500 * vf + s.rng.f(0, 700), 0.22f * s.rng.f(0.4f, 1), 0.002f, 0.02f, 0, st, 0.07f);
        }
    });
    make(SND_SHIPHORN, 2.6f, 1, 0.5f, [](Synth& s, float) {
        s.add(0, 2.6f, [&](float tt, float) {                                         // two tones a fifth apart (110 and 165 Hz), a little vibrato
            float e = tt < 0.25f ? tt / 0.25f : (tt < 2.0f ? 1.0f : std::exp(-(tt - 2.0f) / 0.25f));
            float vib = 1 + 0.004f * std::sin(TAU * 5 * tt), v = 0;
            for (int h = 1; h <= 5; h++) v += (std::sin(TAU * 110 * h * tt * vib) + 0.7f * std::sin(TAU * 165 * h * tt * vib)) / h;
            return v * 0.2f * e;
        });
        s.bpNoise(400, 300, 1.0f, 0.1f, 0.25f, 0.3f, 0, 2.6f);                        // breath
    });
    make(SND_COLLAPSE, 2.5f, 3, 0.7f, [](Synth& s, float vf) {
        s.brown(0.9f, 0, 2.5f, [](float tt, float k) { return std::min(1.0f, tt / 0.05f) * (1 - 0.7f * k); });   // the rumble, falling away
        s.sweep(60 * vf, 35, 0.5f, 0.1f, 1.0f, 0.1f, 0, 2.5f);                       // a groan
        s.crackle(0, 2.5f, 150, 0.22f, 0.012f, 3000, 0.6f);                          // debris clatter, thinning out
    });
    make(SND_SHELL_IMPACT, 0.6f, 3, 0.6f, [](Synth& s, float vf) {
        s.sweep(95 * vf, 45, 1.0f, 0.002f, 0.07f, 0, 0, 0.3f);                        // the thud
        s.bpNoise(800 * vf, 600, 1.0f, 0.7f, 0.001f, 0.05f, 0, 0.25f);                // dirt
        s.brownAD(0.4f, 0.003f, 0.12f, 0, 0.4f);
        s.crackle(0.02f, 0.3f, 80, 0.12f, 0.003f, 3000);
    });
    make(SND_HIT, 0.05f, 1, 0.25f, [](Synth& s, float) { s.bpNoise(2500, 1800, 1.0f, 1.0f, 0.0005f, 0.008f, 0, 0.05f); });
    // ---- UI: soft bells and clean sines, never a square
    make(SND_SELECT, 0.12f, 1, 0.3f, [](Synth& s, float) { s.bell(740, 0.8f, 0, 0.12f, 0.05f); s.bell(1110, 0.5f, 0.03f, 0.1f, 0.04f); });
    make(SND_ORDER, 0.09f, 1, 0.3f, [](Synth& s, float) { s.sweep(700, 1050, 1, 0.003f, 0.05f, 0.2f); });
    make(SND_PLACE, 0.35f, 1, 0.45f, [](Synth& s, float) {
        s.sweep(130, 80, 0.8f, 0.002f, 0.05f, 0, 0, 0.2f);                            // a soft thud
        s.bell(330, 0.45f, 0, 0.3f, 0.1f); s.bell(495, 0.22f, 0.02f, 0.25f, 0.08f);
    });
    make(SND_BUILD_DONE, 0.7f, 1, 0.4f, [](Synth& s, float) {
        s.bell(523, 1, 0, 0.3f, 0.1f); s.bell(659, 1, 0.16f, 0.3f, 0.1f); s.bell(784, 1, 0.32f, 0.38f, 0.18f);
    });
    make(SND_UNIT_READY, 0.35f, 1, 0.35f, [](Synth& s, float) { s.bell(587, 1, 0, 0.25f, 0.08f); s.bell(880, 1, 0.12f, 0.3f, 0.12f); });
    make(SND_NOFUNDS, 0.3f, 1, 0.35f, [](Synth& s, float) { s.bell(330, 0.7f, 0, 0.2f, 0.06f); s.bell(262, 0.7f, 0.15f, 0.2f, 0.08f); });
    make(SND_LOWPOWER, 0.8f, 1, 0.3f, [](Synth& s, float) { s.bell(440, 0.6f, 0, 0.5f, 0.22f); s.bell(370, 0.6f, 0.38f, 0.5f, 0.25f); });
    make(SND_ATTACKED, 0.9f, 1, 0.35f, [](Synth& s, float) {
        s.sweep(900, 500, 1, 0.02f, 0.3f, 0.3f, 0, 0.4f); s.sweep(900, 500, 1, 0.02f, 0.3f, 0.3f, 0.45f, 0.4f);
    });
    make(SND_VICTORY, 1.8f, 1, 0.5f, [](Synth& s, float) {
        float notes[5] = { 523, 659, 784, 1046, 1318 };
        for (int i = 0; i < 5; i++) s.bell(notes[i], 0.9f, i * 0.18f, 0.9f, 0.25f);
        s.tone(261, 0.6f, 0, 1.6f, 0.02f, 0.9f);
    });
    make(SND_DEFEAT, 1.8f, 1, 0.5f, [](Synth& s, float) {
        float notes[3] = { 440, 349, 261 };
        for (int i = 0; i < 3; i++) s.bell(notes[i], 0.9f, i * 0.35f, 0.8f, 0.4f);
        s.sweep(110, 55, 0.8f, 0.1f, 0.8f, 0.1f, 0.7f, 1.0f);
    });
    make(SND_CLICK, 0.03f, 1, 0.2f, [](Synth& s, float) { s.sweep(1500, 1200, 1, 0.0008f, 0.006f, 0, 0, 0.03f); });
    make(SND_SUPPLY, 0.18f, 1, 0.25f, [](Synth& s, float) { s.bell(1200, 0.6f, 0, 0.08f, 0.03f); s.bell(1600, 0.6f, 0.07f, 0.11f, 0.04f); });
    make(SND_CANT, 0.14f, 1, 0.3f, [](Synth& s, float) { s.bell(196, 0.8f, 0, 0.13f, 0.05f); });
    // ---- the air: an EMP is a deep wobbling sweep
    make(SND_EMP, 1.1f, 1, 0.6f, [](Synth& s, float) {
        float ph = 0;
        s.add(0, 1.1f, [&](float tt, float k) {
            float f = 220 * std::exp(-k * 1.8f) + 40;
            ph += TAU * f / AUDIO_RATE;
            float wob = 0.5f + 0.5f * std::sin(TAU * (6 + 10 * k) * tt);
            return std::sin(ph) * wob * Synth::ad(tt, 0.01f, 0.6f) * 0.9f;
        });
        s.bpNoise(1400, 300, 2.0f, 0.4f, 0.01f, 0.4f, 0, 1.1f);                    // sizzle
        s.bpNoise(6000, 4000, 1.0f, 0.6f, 0.001f, 0.02f, 0, 0.05f);                // zap
    });
    make(SND_AIR, 0.6f, 1, 0.35f, [](Synth& s, float) {
        s.sweep(180, 420, 1, 0.05f, 0.3f, 0.5f);
        s.bpNoise(900, 400, 1.2f, 0.5f, 0.05f, 0.3f, 0, 0.6f);
    });
    // supersonic flyby: the engine's pitch falls as it passes (doppler), it swells as it comes level, then a crack and boom
    make(SND_JET, 1.5f, 1, 0.55f, [](Synth& s, float) {
        auto dop = [](float k) { return 1 - 0.25f * std::tanh(5 * (k - 0.62f)); };   // high on approach, low on the way out
        auto swell = [](float k) { return 0.1f + 0.9f * std::exp(-std::pow((k - 0.62f) / 0.3f, 2.0f)); };
        Bq b; int c = 0;
        s.add(0, 1.5f, [&](float tt, float k) {                                       // the roar
            if ((c++ & 15) == 0) b.set(2, 450 * dop(k), 1.5f);
            return b(s.rng.f(-1, 1)) * swell(k) * 1.4f;
        });
        float ph = 0;
        s.add(0, 1.5f, [&](float tt, float k) {                                       // the turbine whine
            ph += TAU * 620 * dop(k) / AUDIO_RATE;
            return std::sin(ph) * 0.25f * swell(k);
        });
        s.bpNoise(3000, 1400, 0.9f, 1.0f, 0.0005f, 0.02f, 0.9f, 0.12f);              // the crack
        s.sweep(90, 30, 0.9f, 0.003f, 0.12f, 0.1f, 0.9f, 0.6f);                      // the boom
    });
    // Four short transmissions. Their rhythms and pitch direction are
    // distinct on speakers as well as in headphones.
    make(SND_COUNT + 0, 0.69f, 1, 0.34f, [](Synth& s, float) {
        s.bpNoise(3300, 2400, 1.4f, 0.26f, 0.001f, 0.022f, 0, 0.10f);
        s.fm(330, 330, 2, 0.8f, 0.1f, 0.55f, 0.006f, 0.042f, 0.052f, 0.13f);
        s.fm(494, 494, 2, 0.75f, 0.1f, 0.55f, 0.006f, 0.045f, 0.171f, 0.14f);
        s.bell(659, 0.85f, 0.300f, 0.39f, 0.068f);
    });
    make(SND_COUNT + 1, 0.77f, 1, 0.33f, [](Synth& s, float) {
        s.bell(294, 0.66f, 0, 0.42f, 0.076f);
        s.bell(440, 0.63f, 0.105f, 0.51f, 0.088f);
        s.bell(587, 0.81f, 0.214f, 0.556f, 0.102f);
        s.bell(881, 0.24f, 0.235f, 0.535f, 0.091f);
    });
    make(SND_COUNT + 2, 0.54f, 1, 0.29f, [](Synth& s, float) {
        s.fm(385, 354, 1.5f, 1.1f, 0.14f, 0.7f, 0.007f, 0.037f, 0, 0.18f);
        s.fm(385, 354, 1.5f, 1.1f, 0.14f, 0.7f, 0.007f, 0.037f, 0.17f, 0.18f);
        s.bpNoise(2700, 1600, 0.9f, 0.43f, 0.002f, 0.031f, 0.31f, 0.16f);
    });
    make(SND_COUNT + 3, 0.79f, 1, 0.36f, [](Synth& s, float) {
        s.fm(486, 462, 2, 0.8f, 0.08f, 0.6f, 0.008f, 0.056f, 0, 0.24f);
        s.fm(348, 327, 1.5f, 0.9f, 0.09f, 0.74f, 0.007f, 0.083f, 0.18f, 0.49f);
        s.bell(165, 0.3f, 0.22f, 0.57f, 0.098f);
    });
    // ---- ambience beds: 8 s synthesized, looped at 7.5 s with a 0.5 s crossfade (see Synth::loop); RMS-levelled
    auto bed = [&](int b, u64 seed, float rms, auto gen) {
        Synth s(8.0f, seed);
        gen(s);
        s.loop(BED_FADE);
        s.normRms(rms, 0.9f);
        beds[b].d = std::move(s.buf);
    };
    bed(BED_WIND, 11, 0.05f, [](Synth& s) {   // a broad moan that gusts: two swells per loop, with a whistle on the strongest gusts
        float y1 = 0, y2 = 0;
        Bq wb; wb.set(2, 650, 3.0f);
        s.add(0, 8, [&](float tt, float) {
            float w = s.rng.f(-1, 1);
            y1 += (w - y1) * 0.08f; y2 += (y1 - y2) * 0.3f;
            float gust = 0.55f + 0.3f * std::sin(TAU * tt / BED_LOOP) + 0.15f * std::sin(TAU * 3 * tt / BED_LOOP + 1.3f);
            return y2 * gust + wb(w) * 0.25f * gust * gust;
        });
    });
    bed(BED_SEA, 12, 0.08f, [](Synth& s) {   // swells of filtered noise (two per loop) and two soft crashes near their peaks
        Bq b; b.set(0, 900, 0.7f);
        s.add(0, 8, [&](float tt, float) {
            float sw = 0.5f - 0.5f * std::cos(TAU * 2 * tt / BED_LOOP);
            return b(s.rng.f(-1, 1)) * (0.15f + 0.85f * std::pow(sw, 1.4f));
        });
        for (int c = 0; c < 2; c++) {
            float t0 = 1.6f + c * 3.75f + s.rng.f(-0.2f, 0.2f);
            Bq cb; cb.set(2, 1800, 0.7f);
            s.add(t0, 2.2f, [&](float tt, float) { return cb(s.rng.f(-1, 1)) * 0.6f * Synth::ad(tt, 0.08f, 0.6f); });
        }
    });
    bed(BED_RAIN, 13, 0.06f, [](Synth& s) {   // a dense high-passed drizzle with droplet ticks
        Bq h; h.set(1, 2200, 0.6f);
        s.add(0, 8, [&](float tt, float) { return h(s.rng.f(-1, 1)) * (0.8f + 0.2f * std::sin(TAU * tt / BED_LOOP)); });
        s.drops(0, 8, 260, 0.35f, 2800, 6500);
    });
    bed(BED_STORM, 14, 0.1f, [](Synth& s) {   // strong gusty wind under heavy rain
        float y1 = 0, y2 = 0;
        Bq h; h.set(1, 1500, 0.6f);
        s.add(0, 8, [&](float tt, float) {
            float w = s.rng.f(-1, 1);
            y1 += (w - y1) * 0.08f; y2 += (y1 - y2) * 0.3f;
            float g = 0.35f + 0.65f * std::pow(0.5f + 0.5f * std::sin(TAU * 3 * tt / BED_LOOP), 2.0f) + 0.2f * std::sin(TAU * tt / BED_LOOP);
            return y2 * g * 1.5f + h(w) * 0.7f;
        });
        s.drops(0, 8, 700, 0.45f, 2500, 7000);
    });
    bed(BED_BATTLE, 15, 0.05f, [](Synth& s) {   // a low rumble that swells and eases, with far thuds and small arms
        s.brown(1.0f, 0, 8, [](float tt, float) { return 0.75f + 0.25f * std::sin(TAU * 2 * tt / BED_LOOP); });
        for (int c = 0; c < 5; c++) {
            float t0 = c * 1.5f + s.rng.f(0, 1.2f), a = s.rng.f(0.5f, 1.0f);
            s.sweep(70, 35, a, 0.01f, 0.25f, 0, t0, 1.0f);
            Bq tb; tb.set(0, 500, 0.7f);
            s.add(t0, 0.5f, [&](float tt, float) { return tb(s.rng.f(-1, 1)) * 0.5f * a * Synth::ad(tt, 0.005f, 0.1f); });
        }
        s.crackle(0, 8, 5, 0.05f, 0.01f, 1400);
    });
    beds[BED_WIND].target = 0.35f;   // the wind runs from the start
    score.prepare();
    synthMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

// ------------------------------------------------------------ device
void Audio::callback(void* ud, u8* stream, int len) {
    Audio& a = *static_cast<Audio*>(ud);
    std::memset(stream, 0, len);
    float* out = reinterpret_cast<float*>(stream);
    int frames = len / int(sizeof(float) * 2);
    // Most devices use the requested 512-frame block. Splitting a larger
    // block keeps all scratch memory fixed, even for a different backend.
    while (frames > 0) {
        int n = std::min(frames, BLOCK_FRAMES);
        a.mixInto(out, n);
        out += 2 * n;
        frames -= n;
    }
}

void Audio::mixInto(float* out, int frames) {
    std::fill_n(bus.begin(), frames, 0.0f);
    // ambience beds: each glides to its target over ~0.4 s and loops on its own clock
    float glide = 1 - std::exp(-frames / (0.4f * AUDIO_RATE));
    for (auto& b : beds) {
        b.level += (b.target - b.level) * glide;
        if (b.d.empty()) continue;
        size_t n = b.d.size();
        if (b.level < 1e-5f && b.target == 0) {
            b.level = 0;
            b.pos += frames;
            if (b.pos >= n) b.pos -= n;
            continue;
        }
        for (int i = 0; i < frames; i++) {
            float v = b.d[b.pos] * b.level;
            out[i * 2] += v; out[i * 2 + 1] += v;
            if (++b.pos >= n) b.pos = 0;
        }
    }
    // voices: fractional read with linear interpolation, one-pole low-pass, constant-power pan, and a send to the room
    bool radio = false;
    float impact = 0;
    for (auto& v : voices) {
        if (v.clip < 0) continue;
        const std::vector<float>& d = clips[v.clip].var[v.var];
        int size = (int)d.size();
        float strength = std::max(v.gainL, v.gainR);
        radio |= v.priority >= 2 && v.delay < frames;
        if (v.send > 0) impact = std::max(impact, v.env);
        for (int i = 0; i < frames; i++) {
            if (v.delay > 0) { v.delay--; continue; }
            int idx = (int)v.pos;
            if (idx >= size - 1) { v.clip = -1; break; }
            float s = d[idx] + (d[idx + 1] - d[idx]) * (v.pos - idx);
            v.pos += v.rate;
            v.lp += (s - v.lp) * v.lpA;
            v.env = std::max(std::abs(v.lp) * strength, v.env * 0.99993f);
            out[i * 2] += v.lp * v.gainL; out[i * 2 + 1] += v.lp * v.gainR;
            bus[i] += v.lp * v.send;
        }
    }
    float targetDuck = radio ? 0.46f : 1.0f - std::min(impact * 0.75f, 0.34f);
    duck += (targetDuck - duck) * (1 - std::exp(-frames / ((targetDuck < duck ? 0.06f : 0.55f) * AUDIO_RATE)));
    score.mix(out, frames, scorePressure, musicEnabled() ? scorePresence * duck : 0.0f);

    // room, then a limiter: the gain drops at once when the peak passes 0.9 and climbs back over ~0.15 s; the knee keeps every sample under 1
    const float lim = 0.9f, relK = 1 - std::exp(-1 / (0.15f * AUDIO_RATE));
    const float masterTarget = isMuted() ? 0.0f : MASTER_LEVEL;
    const float masterStep = MASTER_LEVEL / (0.028f * AUDIO_RATE);
    const float masterEnd = masterLevel + clampf(masterTarget - masterLevel, -masterStep * frames, masterStep * frames);
    const float masterDelta = (masterEnd - masterLevel) / frames;
    for (int i = 0; i < frames; i++) {
        float wl, wr;
        reverb.process(bus[i], wl, wr);
        float L = (out[i * 2] + wl * 0.6f) * masterLevel;
        float R = (out[i * 2 + 1] + wr * 0.6f) * masterLevel;
        float peak = std::max(std::abs(L), std::abs(R));
        float target = peak > lim ? lim / peak : 1.0f;
        if (target < limGain) limGain = target; else limGain += (target - limGain) * relK;
        out[i * 2] = knee(L * limGain); out[i * 2 + 1] = knee(R * limGain);
        masterLevel += masterDelta;
    }
    masterLevel = masterEnd;
    clock += frames;
}

bool Audio::init() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { fprintf(stderr, "audio: %s\n", SDL_GetError()); return false; }
    synthAll();
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = AUDIO_RATE; want.format = AUDIO_F32SYS; want.channels = 2; want.samples = 512;
    want.callback = callback; want.userdata = this;
    dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!dev) { fprintf(stderr, "audio: open failed: %s (continuing without sound)\n", SDL_GetError()); return false; }
    SDL_PauseAudioDevice(dev, 0);
    ok = true;
    return true;
}

void Audio::shutdown() {
    if (dev) { SDL_CloseAudioDevice(dev); dev = 0; }
    ok = false;
}

// ------------------------------------------------------------ playing
void Audio::playAt(int s, Vec2 pos, bool isUi, float gain, float wet, float delaySec, float fcOverride) {
    if (!ok || s <= SND_NONE || s >= CLIPS || clips[s].nv == 0 || isMuted()) return;
    float gl = gain * 0.7f, gr = gain * 0.7f, fc = 16000.0f, attenuation = 1;
    if (!isUi) {
        // attenuate by distance outside the view; the farther, the quieter and the duller (a one-pole low-pass)
        float dx = 0, dy = 0;
        if (pos.x < camX) dx = camX - pos.x; else if (pos.x > camX + vw) dx = pos.x - camX - vw;
        if (pos.y < camY) dy = camY - pos.y; else if (pos.y > camY + vh) dy = pos.y - camY - vh;
        float d = std::sqrt(dx * dx + dy * dy);
        float dist = clampf(d / 700.0f, 0.0f, 1.0f);
        float att = 1.0f - dist;
        if (att <= 0.02f) return;
        att *= att;
        attenuation = att;
        float pan = clampf((pos.x - camX - vw * 0.5f) / (vw * 0.7f), -1, 1);
        float th = (pan + 1) * 0.25f * 3.14159265f;   // constant power: cos^2 + sin^2 = 1 across the stereo field
        gl = gain * att * 0.7f * std::cos(th);
        gr = gain * att * 0.7f * std::sin(th);
        fc = 16000.0f * std::pow(1400.0f / 16000.0f, dist);
    }
    if (fcOverride > 0) fc = fcOverride;
    int priority = isUi ? 1 : 0;
    if (s >= SND_COUNT || s == SND_ATTACKED || s == SND_LOWPOWER || s == SND_NUKE) priority = 2;
    if (s == SND_VICTORY || s == SND_DEFEAT) priority = 3;
    if (dev) SDL_LockAudioDevice(dev);
    // Throttle repeats without losing a clip played before the first callback.
    if (delaySec <= 0 && lastPlay[s] && clock + 1 - lastPlay[s] < AUDIO_RATE * 30 / 1000) {
        if (dev) SDL_UnlockAudioDevice(dev);
        return;
    }
    // a voice: a free one, unless this sound already has its share; otherwise steal the quietest (then the oldest) of this sound, or of all
    int same = 0;
    for (auto& v : voices) if (v.clip == s) same++;
    int slot = -1;
    if (same < PER_SOUND) for (int i = 0; i < MAX_VOICES; i++) if (voices[i].clip < 0) { slot = i; break; }
    if (slot < 0) {
        int weakest = priority;
        float quietest = 1e18f;
        u64 oldest = UINT64_MAX;
        for (int i = 0; i < MAX_VOICES; i++) {
            const Voice& v = voices[i];
            if (same >= PER_SOUND && v.clip != s) continue;
            if (v.priority > weakest) continue;
            if (v.priority < weakest || v.env < quietest || (v.env == quietest && v.start < oldest)) {
                weakest = v.priority;
                quietest = v.env;
                oldest = v.start;
                slot = i;
            }
        }
    }
    if (slot < 0) {
        if (dev) SDL_UnlockAudioDevice(dev);
        return;
    }
    lastPlay[s] = clock + 1;
    Voice& v = voices[slot];
    v.clip = s;
    v.priority = priority;
    v.var = mixRng.range(0, clips[s].nv - 1);
    v.pos = 0;
    v.rate = isUi ? 1.0f : 1.0f + mixRng.f(-0.05f, 0.05f);
    v.gainL = gl; v.gainR = gr;
    v.send = wet * gain * attenuation;
    v.lp = 0;
    v.lpA = 1 - std::exp(-TAU * fc / AUDIO_RATE);
    v.env = std::max(gl, gr) * 0.3f;   // a prior until the mixer has measured it
    v.start = clock;
    v.delay = (int)(delaySec * AUDIO_RATE);
    if (dev) SDL_UnlockAudioDevice(dev);
}

void Audio::play(Sound s, Vec2 pos, bool isUi, float gain) {
    if (s <= SND_NONE || s >= SND_COUNT) return;
    playAt(s, pos, isUi, gain, isUi ? 0.0f : sendOf(s));
}

void Audio::signalCue(int kind) {
    if (kind >= 0 && kind < CUES) playAt(SND_COUNT + kind, Vec2(), true, 1.0f, 0.07f);
}

void Audio::explosion(Vec2 pos, float size) {
    Sound s = size < 20 ? SND_EXPLODE_S : (size < 45 ? SND_EXPLODE_M : SND_EXPLODE_L);
    float g = clampf(0.45f + size / 120.0f, 0.45f, 1.0f);
    float wet = clampf(0.15f + size / 150.0f, 0.15f, 0.6f);
    playAt(s, pos, false, g, wet);
}

void Audio::thunder(float d) {
    d = clampf(d, 0, 1);
    // a far strike loses its crack (the low-pass takes the top off) and arrives later: the sound travels about 3 s a km
    playAt(SND_THUNDER, Vec2(), true, 1.0f - 0.4f * d, 0.5f, 0.2f + 2.5f * d, 16000.0f * std::pow(200.0f / 16000.0f, d));
}

void Audio::nuke(Vec2 pos) {
    playAt(SND_NUKE, pos, false, 1.0f, sendOf(SND_NUKE));
}

void Audio::setAmbience(float sea, float rain, float storm, float battle, float pressure, float presence) {
    auto quantize = [](float x) { return int(clampf(x, 0, 1) * 64 + 0.5f); };
    const std::array<int, 6> scene = {quantize(sea), quantize(rain), quantize(storm), quantize(battle),
                                     quantize(pressure), quantize(presence)};
    if (scene == lastAmbience) return;
    lastAmbience = scene;
    if (dev) SDL_LockAudioDevice(dev);
    beds[BED_WIND].target = 0.35f + 0.5f * (scene[2] / 64.f);
    beds[BED_SEA].target = scene[0] / 64.f;
    beds[BED_RAIN].target = scene[1] / 64.f;
    beds[BED_STORM].target = scene[2] / 64.f;
    beds[BED_BATTLE].target = scene[3] / 64.f;
    scorePressure = scene[4] / 64.f;
    scorePresence = scene[5] / 64.f;
    if (dev) SDL_UnlockAudioDevice(dev);
}

// ------------------------------------------------------------ checks
double Audio::benchMix(float seconds) {
    // a busy battle: every voice holds a long clip, panned, with the room send; the beds run at full level
    static const Sound busy[8] = { SND_EXPLODE_L, SND_CANNON, SND_LASER, SND_MG, SND_RIFLE, SND_ROCKET, SND_RAIL, SND_ARC };
    for (auto& b : beds) { b.target = 1; b.level = 1; }
    for (auto& v : voices) v.clip = -1;
    score.reset();
    scorePresence = scorePressure = 1;
    const int frames = BLOCK_FRAMES;
    std::vector<float> out(frames * 2);
    int blocks = (int)(seconds * AUDIO_RATE / frames);
    double spent = 0;
    for (int b = 0; b < blocks; b++) {
        for (int i = 0; i < MAX_VOICES; i++) {
            Voice& v = voices[i];
            if (v.clip >= 0) continue;
            v.clip = busy[i % 8]; v.var = i % clips[v.clip].nv; v.pos = 0; v.rate = 1.01f;
            v.gainL = v.gainR = 0.4f; v.send = 0.3f; v.lpA = 0.3f; v.lp = 0; v.env = 0.3f; v.start = clock;
        }
        memset(out.data(), 0, out.size() * sizeof(float));
        auto t0 = std::chrono::steady_clock::now();
        mixInto(out.data(), frames);
        spent += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    }
    for (auto& v : voices) v.clip = -1;
    return spent / seconds;
}

bool Audio::debugStats() {
    if (dev) { fprintf(stderr, "soundcheck requires a closed audio device\n"); return false; }
    if (clips[SND_RIFLE].nv == 0) synthAll();
    static const char* NAMES[SND_COUNT] = { "none", "rifle", "mg", "laser", "laser_heavy", "arc", "cannon", "rocket", "rail", "explode_s", "explode_l", "hit", "select", "order", "place", "build_done", "unit_ready", "nofunds", "lowpower", "attacked", "victory", "defeat", "click", "emp", "supply", "air", "cant", "jet", "explode_m", "nuke", "thunder", "splash", "shiphorn", "collapse", "shell_impact" };
    static const char* BED_NAMES[BEDS] = { "wind", "sea", "rain", "storm", "battle" };
    static const char* CUE_NAMES[CUES] = {"signal_active", "signal_friendly", "signal_disputed", "signal_enemy"};
    const char* dump = getenv("ONEHOUR_SOUNDDUMP");
    // one line per id: length of the first take, how many takes, and peak / RMS / clipped samples over all takes
    auto line = [](const std::string& name, const std::vector<float>* takes, int nt) {
        float peak = 0; double sq = 0; size_t cnt = 0; int clipped = 0;
        for (int t = 0; t < nt; t++)
            for (float v : takes[t]) { peak = std::max(peak, std::abs(v)); sq += v * v; cnt++; if (std::abs(v) >= 0.999f) clipped++; }
        printf("  %-14s %5.2fs x%d peak %.2f rms %.3f clipped %d\n", name.c_str(), takes[0].size() / (float)AUDIO_RATE, nt,
               peak, std::sqrt(sq / std::max<size_t>(1, cnt)), clipped);
    };
    int clipCount = 0, bedCount = 0;
    for (int i = 1; i < CLIPS; i++) {
        if (clips[i].nv == 0) continue;
        const char* name = i < SND_COUNT ? NAMES[i] : CUE_NAMES[i - SND_COUNT];
        line(name, clips[i].var, clips[i].nv);
        clipCount++;
        if (dump) for (int v = 0; v < clips[i].nv; v++) writeWav(std::string(dump) + "/" + name + "_" + std::to_string(v) + ".wav", clips[i].var[v]);
    }
    for (int b = 0; b < BEDS; b++) {
        if (beds[b].d.empty()) continue;
        line(std::string("bed ") + BED_NAMES[b], &beds[b].d, 1);
        bedCount++;
        if (dump) writeWav(std::string(dump) + "/bed_" + BED_NAMES[b] + ".wav", beds[b].d);
    }
    printf("synth %.0f ms for %d clips, %d ambience beds and score\n", synthMs, clipCount, bedCount);
    setMusic(false);
    double dry = benchMix(2.0f);
    setMusic(true);
    double scored = benchMix(2.0f);
    printf("mixer: %.2f%% of one core with score, %.2f%% without (%d busy voices, reverb and beds on)\n",
           scored * 100, dry * 100, MAX_VOICES);
    const bool verified = checkScore(dump);
    if (dump) printf("sound dump written to %s\n", dump);
    return verified;
}

bool Audio::checkScore(const char* dump) {
    struct Meter {
        double energy = 0, separation = 0;
        float peak = 0, last[2] = {};
        size_t count = 0;
        bool finite = true;
        void push(const float* samples, int frames) {
            for (int n = 0; n < frames; ++n) {
                float difference = samples[n * 2] - samples[n * 2 + 1];
                separation += double(difference) * difference;
                for (int ch = 0; ch < 2; ++ch) {
                    float v = samples[n * 2 + ch];
                    finite &= std::isfinite(v);
                    peak = std::max(peak, std::abs(v));
                    energy += double(v) * v;
                    last[ch] = v;
                }
            }
            count += frames;
        }
        double rms() const { return count ? std::sqrt(energy / (count * 2)) : 0; }
        double stereoDifference() const { return count ? std::sqrt(separation / count) : 0; }
    };
    std::array<float, 2 * BLOCK_FRAMES> out;
    Meter quiet, engaged;
    float seam = 0;
    constexpr int crossfadeStart = AUDIO_RATE * 9;
    constexpr int previewFrames = AUDIO_RATE * 28;
    std::vector<float> preview;
    if (dump) preview.reserve(previewFrames * 2);
    const int renderFrames = Score::LOOP_FRAMES + BLOCK_FRAMES;
    for (int mode = 0; mode < 2; ++mode) {
        score.reset();
        Meter& meter = mode == 0 ? quiet : engaged;
        for (int at = 0; at < renderFrames; ) {
            // Split at the loop boundary so the exact sample jump is checked.
            int frames = std::min(BLOCK_FRAMES, (at < Score::LOOP_FRAMES ? Score::LOOP_FRAMES : renderFrames) - at);
            out.fill(0);
            score.mix(out.data(), frames, float(mode), 1);
            if (at == Score::LOOP_FRAMES) {
                seam = std::max({seam, std::abs(out[0] - meter.last[0]), std::abs(out[1] - meter.last[1])});
            }
            meter.push(out.data(), frames);
            at += frames;
        }
    }
    if (dump) {
        score.reset();
        for (int at = 0; at < previewFrames; at += BLOCK_FRAMES) {
            int frames = std::min(BLOCK_FRAMES, previewFrames - at);
            out.fill(0);
            float pressure = at < crossfadeStart ? 0.0f : at < AUDIO_RATE * 21 ? 1.0f : 0.0f;
            score.mix(out.data(), frames, pressure, 1);
            preview.insert(preview.end(), out.begin(), out.begin() + frames * 2);
        }
        writeWav(std::string(dump) + "/score_adaptive.wav", preview, true);
    }
    printf("score: %d bars, %.2f s, %.0f KiB samples, peak %.3f/%.3f, RMS %.4f/%.4f (quiet/combat), seam %.5f\n",
           Score::BAR_COUNT, Score::LOOP_FRAMES / float(AUDIO_RATE), score.sampleBytes() / 1024.0,
           quiet.peak, engaged.peak, quiet.rms(), engaged.rms(), seam);

    // Check the actual callback mixer. Stop the beds to isolate score and radio.
    for (auto& bed : beds) bed.level = bed.target = 0;
    for (auto& voice : voices) voice = {};
    reverb.init();
    score.reset();
    scorePressure = 0.75f;
    scorePresence = 1;
    masterLevel = MASTER_LEVEL;
    setMuted(false);
    setMusic(true);
    auto render = [&](int blocks) {
        Meter meter;
        for (int n = 0; n < blocks; ++n) {
            out.fill(0);
            mixInto(out.data(), BLOCK_FRAMES);
            meter.push(out.data(), BLOCK_FRAMES);
        }
        return meter;
    };
    const Meter running = render(100);
    setMusic(false);
    render(200);   // after the musical release, radio and game sounds still play
    const Meter silent = render(4);
    ok = true;    // local check with no SDL device
    bool cues = true;
    for (int cue = 0; cue < CUES; ++cue) {
        signalCue(cue);
        const Meter signal = render(76);
        cues &= signal.finite && signal.peak > 0.08f && signal.peak < 0.45f;
    }
    signalCue(3);
    setMuted(true);
    render(4);
    const Meter mutedTail = render(8);
    setMuted(false);
    setMusic(true);
    ok = false;

    const bool verified = quiet.finite && engaged.finite && quiet.rms() > 0.005 &&
        engaged.rms() > quiet.rms() * 1.18 && engaged.peak < 0.50f && quiet.peak < 0.50f &&
        quiet.stereoDifference() > 0.001 && seam < 0.025f && running.peak > 0.015f &&
        silent.peak < 0.0001f && cues && mutedTail.peak == 0.0f;
    printf("score check: %s (stereo difference %.4f, music off peak %.6f, radio %s, muted tail %.6f)\n",
           verified ? "pass" : "FAIL", quiet.stereoDifference(), silent.peak, cues ? "pass" : "FAIL", mutedTail.peak);
    return verified;
}
