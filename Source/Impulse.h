#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <memory>
#include <vector>

// The sound each bristle makes. Mono, because every impulse gets its own place
// in the stereo field. Immutable once it reaches the audio thread.
struct Impulse
{
    static constexpr double maxSeconds = 3.0;
    static constexpr int numBands = 48; // log-spaced, 20 Hz .. 20 kHz
    static constexpr int numEnergySteps = 64;

    std::vector<float> data; // `length` samples plus two zeros, so interpolation can read past the end
    int length = 0;
    double sampleRate = 44100.0;
    juce::String name;
    int factoryIndex = -1; // -1 = dropped in by the user

    // What the level calculation needs (see Engine::strokeGain).
    std::array<float, numBands> bandEnergy {};
    std::array<float, numEnergySteps + 1> energyUpTo {}; // share of the energy in the first k/64ths
    static float bandFrequency (int band);

    static std::shared_ptr<const Impulse> make (std::vector<float> samples, double sampleRate, const juce::String& name, int factoryIndex);
    // Mixes to mono, trims silence from the front, keeps up to maxSeconds. Null if unreadable or silent.
    static std::shared_ptr<const Impulse> read (juce::AudioFormatReader&, const juce::String& name, int factoryIndex);
};

struct FactoryImpulse
{
    const char* category;
    const char* name;
    const char* file; // null = the built-in click
};

const std::vector<FactoryImpulse>& factoryImpulses();
std::shared_ptr<const Impulse> loadFactoryImpulse (int index);
