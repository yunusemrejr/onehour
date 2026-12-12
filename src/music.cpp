#include "music.h"

namespace {

constexpr float tau = 6.28318530718f;
constexpr int sampleRate = Score::OUTPUT_RATE / 2;

// A single pass builds the common instrument samples. Their trailing fade
// makes a release continuous even when a voice is played several notes higher.
template <class Wave>
std::vector<float> sample(float seconds, float attack, float release, Wave wave) {
    std::vector<float> result(1 + int(seconds * sampleRate));
    for (size_t i = 0; i < result.size(); ++i) {
        float t = i / float(sampleRate);
        float a = std::min({1.0f, t / attack, float(result.size() - 1 - i) / (release * sampleRate)});
        result[i] = a * a * (3 - 2 * a) * wave(t);
    }
    return result;
}

struct Chord {
    int root;
    int notes[3];
};
constexpr Chord chords[] = {
    {38, {53, 57, 64}}, // Dm(add9)
    {34, {53, 57, 62}}, // Bbmaj7
    {41, {55, 57, 60}}, // F(add9)
    {36, {55, 62, 64}}, // C(add9)
    {43, {55, 58, 62}}, // Gm
    {41, {53, 57, 62}}, // Dm/F
    {45, {55, 61, 64}}, // A7
    {45, {55, 62, 64}}, // A7sus4
    {43, {55, 59, 64}}, // G6, the Dorian lift
    {36, {55, 58, 64}}, // C7
    {46, {57, 62, 65}}, // Bbmaj7, higher bass
    {38, {57, 64, 65}}, // Dm(add9), second inversion of the upper notes
};

constexpr u8 form[8][8] = {
    {0, 1, 2, 3, 4, 5, 7, 6},
    {0, 1, 2, 3, 8, 5, 1, 7},
    {11, 3, 10, 5, 4, 3, 7, 6},
    {0, 9, 2, 1, 8, 5, 7, 6},
    {4, 5, 1, 7, 11, 3, 10, 5},
    {0, 1, 2, 8, 4, 3, 7, 6},
    {11, 9, 2, 3, 8, 5, 10, 7},
    {0, 1, 2, 3, 4, 5, 7, 0},
};

struct Strike {
    u8 at, midi;
};

// Entries span two bars. An answer only appears in selected parts of the
// piece, leaving room for commands. The combat figure rides the same chords.
constexpr Strike motifs[][8] = {
    {{2,74},{8,69},{12,76},{16,77},{23,76},{29,69},{32,0}},
    {{4,72},{10,67},{16,74},{22,72},{27,67},{32,0}},
    {{0,70},{7,67},{13,62},{20,69},{26,65},{32,0}},
    {{4,67},{10,74},{16,73},{24,76},{29,69},{32,0}},
    {{2,76},{6,77},{11,81},{19,76},{28,72},{32,0}},
    {{0,74},{8,69},{14,65},{20,64},{27,62},{32,0}},
};

constexpr int lead[8][4] = {
    {0, 1, -1, 3}, {0, 1, 2, -1}, {-1, -1, -1, 3}, {0, -1, -1, 3},
    {2, -1, 4, -1}, {0, -1, -1, 3}, {4, 1, -1, -1}, {0, 1, 2, 5},
};

} // namespace

void Score::prepare() {
    static constexpr float a3 = 220.0f;
    for (int note = 0; note < 128; ++note)
        pitchRate[note] = 0.5f * std::exp2((note - 57) / 12.0f);

    // Bowed strings. The narrow detune and changing overtone balance let
    // two notes of the same chord breathe independently.
    bank[STRINGS] = sample(3.90f, 0.38f, 0.85f, [=](float t) {
        float phase = tau * a3 * t;
        float bow = 0.64f + 0.13f * std::sin(t * 1.9f);
        float bend = 0.32f * std::sin(t * 20.3f);
        return bow * (0.52f * std::sin(phase + bend) + 0.26f * std::sin(phase * 1.003f - 0.6f * bend)
                      + 0.135f * std::sin(phase * 2 + 0.4f) + 0.060f * std::sin(phase * 3.006f)
                      + 0.026f * std::sin(phase * 4 - 0.8f));
    });
    bank[BASS] = sample(0.43f, 0.016f, 0.14f, [=](float t) {
        float p = tau * a3 * t;
        return std::exp(-t * 5) * (0.84f * std::sin(p) + 0.24f * std::sin(p * 2)
               + std::exp(-t * 13) * (0.11f * std::sin(p * 3) + 0.08f * std::sin(p * 4)));
    });
    bank[GLASS] = sample(1.24f, 0.008f, 0.19f, [=](float t) {
        float p = tau * a3 * t;
        return 0.64f * std::exp(-3.8f * t) * std::sin(p + 0.4f * std::exp(-16 * t) * std::sin(p * 2))
               + 0.18f * std::exp(-8 * t) * std::sin(p * 2.008f)
               + 0.09f * std::exp(-12 * t) * std::sin(p * 3.01f)
               + 0.13f * std::exp(-5 * t) * std::sin(p * 0.996f);
    });
    Rng noise(0x2F0269u);
    float low = 0;
    bank[DRUM] = sample(0.35f, 0.004f, 0.056f, [&](float t) {
        low += 0.085f * (noise.f(-1, 1) - low);
        float phase = tau * (47 * t + 63 * (1 - std::exp(-27 * t)) / 27);
        return 0.73f * std::sin(phase) * std::exp(-17 * t) + 0.46f * low * std::exp(-29 * t);
    });
    low = 0;
    float filtered = 0;
    bank[TICK] = sample(0.14f, 0.002f, 0.028f, [&](float t) {
        low += 0.34f * (noise.f(-1, 1) - low);
        filtered += 0.065f * (low - filtered);
        return std::exp(-36 * t) * (1.2f * (low - filtered) + 0.19f * std::sin(tau * 1320 * t));
    });
    reset();
}

size_t Score::sampleBytes() const {
    size_t bytes = 0;
    for (const auto& s : bank) bytes += s.capacity() * sizeof(float);
    return bytes;
}

void Score::reset() {
    voices.fill({});
    step = untilStep = 0;
    pressureLevel = presenceLevel = 0;
}

void Score::note(Instrument instrument, Layer layer, int midi, float gain, float pan) {
    for (auto& v : voices) if (v.instrument < 0) {
        // Table lookup for pitch. These gains are for the layout of the
        // instruments, never computed per sample.
        v = {instrument, layer, 0.0f, pitchRate[midi], gain * (1 - pan), gain * pan};
        return;
    }
}

void Score::schedule(int next) {
    int bar = next / STEPS_PER_BAR;
    int beat = next % STEPS_PER_BAR;
    int phrase = bar / 8;
    int within = bar % 8;
    const Chord& chord = chords[form[phrase][within]];
    if (beat == 0) {
        // Low pads overlap the bar line, while the upper voice lets go first.
        note(STRINGS, HARMONY, chord.notes[0], 0.076f, 0.24f);
        note(STRINGS, HARMONY, chord.notes[1], 0.066f, 0.67f);
        note(STRINGS, HARMONY, chord.notes[2], 0.042f, 0.54f);
        note(BASS, HARMONY, chord.root + 12, 0.100f, 0.5f);
    }
    if (beat == 10 && within != 7) note(BASS, HARMONY, chord.root + 12, 0.060f, 0.5f);

    auto playMotif = [&](int sourceStep, float gain, float pan) {
        int sourceBar = sourceStep / STEPS_PER_BAR;
        int pairStep = sourceStep % (STEPS_PER_BAR * 2);
        int motif = lead[sourceBar / 8][sourceBar % 8 / 2];
        if (motif < 0) return;
        for (const auto& hit : motifs[motif]) {
            if (hit.at == pairStep) note(GLASS, HARMONY, hit.midi - 12, gain, pan);
            if (hit.at >= pairStep) break;
        }
    };
    playMotif(next, 0.107f, 0.34f);
    // The echo's source can be in the previous two-bar phrase.
    constexpr int cycleSteps = STEPS_PER_BAR * BAR_COUNT;
    playMotif((next + cycleSteps - 3) % cycleSteps, 0.040f, 0.75f);

    if (beat == 0 || beat == 6 || beat == 11 || (beat == 14 && within % 2 == 1)) {
        int octave = beat == 0 ? 0 : beat == 11 ? 19 : 12;
        note(BASS, MOVEMENT, chord.root + octave, beat == 0 ? 0.188f : 0.127f, 0.50f);
    }
    if (beat == 3 || beat == 8 || beat == 13) {
        int voice = beat == 3 ? 0 : beat == 8 ? 2 : 1;
        note(GLASS, MOVEMENT, chord.notes[voice] + 12, 0.106f, beat == 8 ? 0.76f : 0.35f);
    }
    if (beat == 0 || beat == 7 || beat == 10 || (beat == 14 && within == 7)) {
        note(DRUM, COMBAT, beat == 0 ? 57 : 61, beat == 0 ? 0.22f : 0.14f, 0.51f);
    }
    if (beat == 2 || beat == 5 || beat == 8 || (beat & 3) == 3) {
        note(TICK, COMBAT, beat < 8 ? 57 : 63, beat == 8 ? 0.16f : 0.075f, (beat & 1) ? 0.65f : 0.28f);
    }
}

void Score::mix(float* out, int frames, float pressure, float presence) {
    if (frames <= 0 || bank[STRINGS].empty()) return;
    // Slew separately. Combat enters over about a second and gives the
    // player several seconds of breathing room before fading away again.
    float mixTime = frames / float(OUTPUT_RATE);
    float newPressure = pressureLevel + (pressure - pressureLevel) *
        (1 - std::exp(-mixTime / (pressure > pressureLevel ? 0.9f : 4.0f)));
    float newPresence = presenceLevel + (presence - presenceLevel) *
        (1 - std::exp(-mixTime / (presence > presenceLevel ? 0.38f : 0.15f)));
    auto levels = [](float energy, float level) {
        float urgency = energy * energy;
        return std::array<float, LAYERS>{level * (1 - 0.15f * energy), level * energy, level * urgency};
    };
    auto gains = levels(pressureLevel, presenceLevel);
    auto target = levels(newPressure, newPresence);
    std::array<float, LAYERS> slopes;
    for (int n = 0; n < LAYERS; ++n) slopes[n] = (target[n] - gains[n]) / frames;
    presenceLevel = newPresence;
    pressureLevel = newPressure;
    if (presence <= 0.0f && gains[HARMONY] < 1e-5f) {
        // Stop once silent. On resuming, keep the next beat and all the
        // release tails in position.
        presenceLevel = 0;
        return;
    }
    while (frames) {
        if (!untilStep) {
            schedule(step);
            step = (step + 1) % (STEPS_PER_BAR * BAR_COUNT);
            untilStep = STEP_FRAMES;
        }
        int count = std::min(frames, untilStep);
        for (auto& v : voices) {
            if (v.instrument < 0) continue;
            const auto& data = bank[v.instrument];
            float gain = gains[v.layer], inc = slopes[v.layer];
            if (std::max(gain, gain + inc * count) <= 1e-5f) {
                v.position += v.rate * count;
                if (v.position >= data.size() - 1) v.instrument = -1;
                continue;
            }
            for (int i = 0; i < count; ++i) {
                int index = int(v.position);
                if (index >= int(data.size()) - 1) { v.instrument = -1; break; }
                float s = data[index] + (data[index + 1] - data[index]) * (v.position - index);
                float level = s * gain;
                out[i * 2] += level * v.left;
                out[i * 2 + 1] += level * v.right;
                gain += inc;
                v.position += v.rate;
            }
        }
        for (int n = 0; n < LAYERS; ++n) gains[n] += slopes[n] * count;
        out += count * 2;
        frames -= count;
        untilStep -= count;
    }
}
