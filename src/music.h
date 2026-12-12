// Sample-based adaptive score. The voice bank is built before the SDL callback starts.
#pragma once
#include "common.h"
#include <array>

class Score {
public:
    static constexpr int OUTPUT_RATE = 44100;
    static constexpr int STEPS_PER_BAR = 16;
    static constexpr int BAR_COUNT = 64;
    static constexpr int STEP_FRAMES = (OUTPUT_RATE * 60 + 192) / 384;  // 96 BPM, sixteenth notes
    static constexpr int LOOP_FRAMES = STEP_FRAMES * STEPS_PER_BAR * BAR_COUNT;

    void prepare();
    void reset();
    void mix(float* stereo, int frames, float pressure, float presence);
    size_t sampleBytes() const;

private:
    enum Instrument { STRINGS, BASS, GLASS, DRUM, TICK, INSTRUMENTS };
    enum Layer { HARMONY, MOVEMENT, COMBAT, LAYERS };
    struct Voice {
        int instrument = -1;
        int layer = HARMONY;
        float position = 0, rate = 0, left = 0, right = 0;
    };

    std::array<std::vector<float>, INSTRUMENTS> bank;
    std::array<float, 128> pitchRate{};
    std::array<Voice, 28> voices;
    float pressureLevel = 0, presenceLevel = 0;
    int step = 0, untilStep = 0;

    void schedule(int next);
    void note(Instrument instrument, Layer layer, int midi, float gain, float pan);
};
