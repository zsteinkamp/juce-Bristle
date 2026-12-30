#pragma once

#include "UpdateCheck.h"
#include "Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

// Every knob, in display order. Any of them can be a modulation target.
enum Knob
{
    kCount,
    kSpread,
    kSkew,
    kEarly,
    kThump,
    kTune,
    kKeyTrack,
    kScatter,
    kLength,
    kPan,
    kWidth,
    kDistance,
    kDepth,
    kCutoff,
    kReverb,
    kRoom,
    kLevel,
    numKnobs
};

struct KnobInfo
{
    const char* id;
    const char* name;
    float min, max, initial;
    float centre; // value at the middle of the knob, 0 = linear
    const char* help;
};
const std::array<KnobInfo, numKnobs>& knobInfo();

enum ModSource
{
    msOff,
    msKey,
    msVelocity,
    msModKeys,
    msModWheel,
    msPitchBend,
    msPressure,
    msRandom,
    msSlide, // saved by position, so new ones go at the end
    msGlide,
    msLift,
    numModSources
};
juce::StringArray modSourceNames();
constexpr int numModSlots = 6;
juce::String modId (int slot, const char* part); // part: "source", "target", "amount"

namespace ParamIds
{
inline constexpr const char* lookAhead = "lookahead";
inline constexpr const char* modKeys = "modkeys";
inline constexpr const char* bendRange = "bendrange";
inline constexpr const char* glideRange = "gliderange";
} // namespace ParamIds

class BristleProcessor : public juce::AudioProcessor,
                         private juce::AudioProcessorValueTreeState::Listener,
                         private juce::AsyncUpdater
{
public:
    static constexpr int rootNote = 60; // plays the impulse at its own pitch (C3 in Live)
    static constexpr int modKeySpan = 24;

    BristleProcessor();
    ~BristleProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool supportsMPE() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::SharedResourcePointer<UpdateCheck> updates; // one for every Bristle in the song
    juce::AudioProcessorValueTreeState apvts;

    // --- Impulse (message thread) ---
    bool loadFile (const juce::File&); // false = not a readable sound
    void loadFactory (int index);
    void setImpulse (std::shared_ptr<const Impulse>);
    std::shared_ptr<const Impulse> getImpulse() const { return impulse; }
    juce::AudioFormatManager& getFormatManager() { return formats; }

    void audition() { auditionRequested = true; }

    // --- Display ---
    struct Stroke
    {
        std::vector<Engine::Dot> dots;
        int number = 0; // goes up with each stroke
    };
    void copyStroke (Stroke&) const;
    // Where modulation puts every knob for the last note played, 0..1 like the
    // knobs. Follows both the note and the knobs. False until something has played.
    bool effectiveKnobs (std::array<float, numKnobs>&) const;
    std::atomic<float> strokeAgeMs { 0.0f }; // since the note, negative during look-ahead
    std::atomic<int> impulseVersion { 0 };

    Engine& getEngineForTests() { return engine; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { updateLatency(); }
    void updateLatency();
    bool lookAheadOn() const { return lookAheadParam->load() >= 0.5f; }

    void handleMidi (const juce::MidiMessage&);
    // Channel 1 is the whole keyboard: its bends, slides and pressure reach every
    // note. Channels 2-16 carry one MPE finger each, so theirs reach only the
    // notes held there. That covers both kinds of controller without a switch.
    static constexpr int wholeKeyboard = 1;
    struct Touch
    {
        float bend = 0.0f, slide = 0.0f, pressure = 0.0f;
    };
    struct Settings // every knob a note reads, modulated
    {
        std::array<float, numKnobs> knob {};
        float semitones = 0.0f;
    };
    struct Playing
    {
        juce::uint32 id = 0; // the engine's; 0 = free
        int channel = 0, note = 0;
        bool held = false;
        float keyTrack = 1.0f;
        std::array<float, numModSources> sources {};
        float bend = 0.0f; // semitones, wheel and finger together
        Touch touch;
        Settings start;
    };
    void playNote (int channel, int note, float velocity);
    void releaseNote (int channel, int note, float velocity);
    void touchChanged (int channel, int note = -1); // -1 = every note on the channel
    void readTouch (Playing&) const;
    using Sources = std::array<float, numModSources>;
    std::array<float, numKnobs> modulated (const Sources&) const; // 0..1
    Settings settingsFor (const Playing&) const;
    void show (const Playing&);
    void express (Playing&);

    juce::AudioFormatManager formats;
    Engine engine;
    std::array<juce::RangedAudioParameter*, numKnobs> knobs {};
    std::array<std::atomic<float>*, numKnobs> knobValues {};
    struct ModSlot
    {
        std::atomic<float>*source, *target, *amount;
    };
    std::array<ModSlot, numModSlots> modSlots {};
    std::atomic<float>* lookAheadParam = nullptr;
    std::atomic<float>*modKeysParam = nullptr, *bendRangeParam = nullptr, *glideRangeParam = nullptr;

    // The message thread owns the impulse; the audio thread reads it under a try-lock.
    std::shared_ptr<const Impulse> impulse;
    juce::SpinLock impulseLock;

    // Audio thread
    float modKeyValue = 0.0f, modWheel = 0.0f;
    std::array<Touch, 17> touches {}; // by MIDI channel
    std::array<Playing, 32> playing {};
    size_t nextPlaying = 0;
    juce::uint32 lastPlayed = 0;
    float roomTurn = 0.0f; // how far the last note moved Room
    float outputGain = 1.0f;
    double currentRate = 44100.0;
    juce::int64 samplesSinceStroke = 0;
    std::atomic<bool> auditionRequested { false };

    std::array<std::atomic<float>, numModSources> shownSources {};
    std::atomic<float> shownBend { 0.0f };
    std::atomic<bool> hasPlayed { false };

    mutable juce::SpinLock strokeLock;
    Stroke stroke;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BristleProcessor)
};
