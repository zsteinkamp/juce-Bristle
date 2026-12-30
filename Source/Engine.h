#pragma once

#include "Impulse.h"

#include <juce_core/juce_core.h>

#include <array>
#include <memory>
#include <vector>

struct PFFFT_Setup;

// One stroke's settings, after modulation.
struct StrokeSettings
{
    int count = 1000;
    float spreadMs = 14.0f;   // standard deviation of arrival
    float skew = 5.0f;        // 0 = symmetric; higher = sharper front, longer tail
    float earlyMs = 4.0f;     // the densest moment lands this far ahead of the note
    float thump = 0.5f;       // 0 = impulses push both ways (hiss), 1 = all one way
    float semitones = 0.0f;
    float scatter = 0.0f;     // semitones, standard deviation per impulse
    float lengthMs = 3000.0f; // each impulse is faded out by here
    float pan = 0.0f;         // -1 .. 1
    float width = 0.35f;      // standard deviation up to 1; from there to 2, impulses are pushed out until each is hard left or right
    float distance = 1.0f;    // m
    float depth = 0.35f;      // m, standard deviation
    float cutoff = 9000.0f;   // Hz at 1 m, falls with distance
    float reverb = 0.16f;
    float velocity = 1.0f;    // linear gain
    bool expressive = false;  // can be shaped while it sounds (see Expression)
};

// What can change while a note sounds, relative to how it started unless noted.
struct Expression
{
    float level = 1.0f;      // everything
    float direct = 1.0f;     // everything but the room
    float room = 0.16f;      // absolute, like StrokeSettings::reverb
    float pan = 0.0f;        // -2 .. 2, turns the stereo picture
    float semitones = 0.0f;  // plays the rest of the note faster or slower
    float brightness = 1.0f; // times the low-pass frequency
};

// Plays strokes: each note scatters up to maxImpulses copies of the impulse in
// time, left/right and near/far. Real-time safe after prepare().
class Engine
{
public:
    static constexpr int maxImpulses = 6000;
    static constexpr int maxVoices = 12;
    static constexpr double lookAheadSeconds = 0.1;

    struct Dot // for the display
    {
        float ms, pan, distance;
    };

    void prepare (double sampleRate);
    void reset();
    void silenceVoices();
    // `lookAhead`: the note is really lookAheadSeconds from now, so impulses can land before it.
    // Returns the note's id for express(), 0 if nothing plays.
    juce::uint32 noteOn (const Impulse&, const StrokeSettings&, bool lookAhead);
    // Shapes a sounding note. Ignored if it has ended or wasn't `expressive`.
    void express (juce::uint32 id, const Expression&, bool lookAhead);
    // Overwrites outL/outR. The impulse must be the one the sounding voices were started with.
    void render (const Impulse*, float* outL, float* outR, int numSamples, float roomSeconds);

    const std::vector<Dot>& lastDots() const { return dots; }
    int activeVoices() const;
    static float strokeGain (const Impulse&, const StrokeSettings&, double sampleRate);

    juce::Random random;

private:
    // One note is a train of tiny ticks convolved with the impulse: every tick is
    // already low-passed, placed and leveled for its distance, so the number of
    // impulses costs almost nothing. The whole train is known when the note
    // starts, which lets each block be worked out at once with no added latency.
    // Scatter needs several pitches, and so several streams per note.
    static constexpr int chunk = 256;
    static constexpr int numFilters = 40;
    static constexpr int maxStreams = 12;     // pitches per note when Scatter is up
    static constexpr int maxTrainParts = 300; // about 6 s
    static constexpr int maxImpulseParts = 200;
    static constexpr int poolParts = 6144;

    enum
    {
        busL,
        busR,
        busRoom,
        numBuses
    };

    struct Tick
    {
        int start;
        float level[numBuses];
        juce::uint8 filter, earL, earR, stream;
    };
    struct Stream
    {
        bool active = false;
        double step = 1.0;
        int length = 0, fade = 0; // of the pitched impulse, in output samples
        int nextTick = 0, endTick = 0;
        int block = 0, numImpulseParts = 0, lastTrainPart = -1;
        int read = 0; // position in `out`
        std::array<std::array<int, maxTrainParts>, numBuses> train; // spectra, as pool indices; -1 = silent
        std::array<int, maxImpulseParts> impulse;
        std::vector<float> out[numBuses], tail[numBuses], carry[numBuses];
    };
    // Everything about a note that moves while it sounds. The values glide
    // towards their targets and are worked out every `expressionStep` samples,
    // then drawn as straight lines, so nothing zips.
    static constexpr int expressionStep = 32;
    static constexpr float maxBend = 48.0f; // semitones, either way
    static constexpr int maxPull = expressionStep * 16 + 8; // source samples for one step at full bend
    struct Shaper
    {
        enum
        {
            level,
            direct,
            room,
            pan,
            semitones,
            brightness, // log
            numTargets
        };
        enum
        {
            leftToLeft,
            rightToLeft,
            roomGain,
            ratio,
            pole,
            numLines
        };
        struct Later // for look-ahead: expression has to wait as long as the sound does
        {
            juce::int64 due;
            std::array<float, numTargets> values;
        };
        bool on = false, primed = false;
        std::array<float, numTargets> now {}, target {};
        std::array<float, numLines> line {}, slope {};
        int phase = 0;
        double position = 0.0;                      // between source samples
        std::array<std::array<float, 4>, numBuses> history {};
        float cutoff = 9000.0f, zero = 1.0f; // the low-pass at the center of the stroke, in Hz and as a coefficient
        float openLog = 1.0f, openLoss = 0.0f; // log of how much brighter it can get, and of the level it gives up there
        std::array<std::array<float, 4>, numBuses> filter {}; // x1, y1 of two stages
        juce::int64 clock = 0;
        std::array<Later, 64> later;
        int laterStart = 0, laterCount = 0;
    };
    struct Voice
    {
        Shaper shaper;
        std::vector<Tick> ticks; // sorted by stream, then start
        std::array<Stream, maxStreams> streams;
        int numStreams = 0;
        juce::uint32 age = 0;
        float gain = 1.0f, gainStep = 0.0f; // fades when stolen
        bool active = false;
    };

    void startVoice (Voice&, const Impulse&, const StrokeSettings&, int count);
    void endVoice (Voice&);
    void nextBlock (Voice&, Stream&, const Impulse&);
    // The next n samples of the note as it was scattered. False once it's over.
    bool pull (Voice&, const Impulse&, float* const* dest, int n);
    bool pullShaped (Voice&, const Impulse&, float* const* dest, int n);
    void stepShaper (Shaper&);
    int takePart();
    int transformWork(); // `work` into a new part, -1 if there's no room
    float* part (int index) { return pool + (size_t) index * (size_t) partSize; }
    void renderRoom (const float* in, float* outL, float* outR, int n, float seconds);

    double sr = 48000.0;
    int blockSize = 1024, partSize = 2048;
    struct FreeSetup
    {
        void operator() (PFFFT_Setup*) const;
    };
    std::unique_ptr<PFFFT_Setup, FreeSetup> fft;
    juce::HeapBlock<float> memory;
    float *work = nullptr, *product = nullptr, *scratch = nullptr, *pool = nullptr; // all in `memory`, aligned for SIMD
    std::vector<int> freeParts;
    std::array<std::vector<float>, numFilters> tickShape; // a click through each low-pass
    int longestTick = 0;

    std::array<Voice, maxVoices> voices;
    juce::uint32 ageCounter = 0;
    std::vector<Dot> dots;

    std::array<std::vector<float>, 8> lines;
    std::array<int, 8> linePos {};
    std::array<float, 8> lineLp {};
    float roomDamp = 0.0f;
    float dcCoeff = 0.0f, dcX[2] {}, dcY[2] {};
};
