#include "PluginProcessor.h"
#include "PluginEditor.h"

const std::array<KnobInfo, numKnobs>& knobInfo()
{
    static const std::array<KnobInfo, numKnobs> info { {
        { "count", "Impulses", 1, Engine::maxImpulses, 1500, 1000, "How many copies of the impulse each note scatters" },
        { "spread", "Spread", 0, 500, 14, 60, "How smeared in time the stroke is" },
        { "skew", "Skew", -20, 20, -5, 0, "Left: impulses bunch up early and trail off. Right: they build up to the end" },
        { "early", "Early", -50, 80, 4, 0, "How far ahead of the note the densest moment lands. Needs Look-ahead" },
        { "thump", "Thump", 0, 100, 50, 0, "How much the impulses push the same way: hiss at 0, weight at 100" },
        { "tune", "Tune", -36, 36, 0, 0, "Pitch of the impulse, in semitones" },
        { "keytrack", "Key Track", 0, 100, 100, 0, "How closely pitch follows the keys. At 0, notes only modulate" },
        { "scatter", "Scatter", 0, 12, 0, 2, "Random pitch for each impulse, in semitones" },
        { "length", "Length", 2, 3000, 3000, 250, "Cuts each impulse short" },
        { "pan", "Pan", -100, 100, 0, 0, "Center of the stroke, left to right" },
        { "width", "Width", 0, 200, 35, 0, "How far impulses scatter left and right. At 200%, each one is hard left or hard right" },
        { "distance", "Distance", 0.5f, 6, 1, 2, "Center of the stroke, near to far. Far is quieter, duller and wetter" },
        { "depth", "Depth", 0, 3, 0.35f, 0.7f, "How far impulses scatter near and far" },
        { "cutoff", "Low-pass", 200, 20000, 9000, 3000, "Brightness at 1 m. It falls with distance" },
        { "reverb", "Reverb", 0, 100, 16, 0, "How much of the room you hear" },
        { "room", "Room", 0.1f, 6, 0.7f, 1.2f, "How long the room rings" },
        { "level", "Level", -36, 12, 0, 0, "Output level" },
    } };
    return info;
}

juce::StringArray modSourceNames()
{
    return { "Off", "Key", "Velocity", "Mod Keys", "Mod Wheel", "Pitch Bend", "Pressure", "Random", "Slide", "Glide", "Lift" };
}

juce::String modId (int slot, const char* part) { return "mod" + juce::String (slot + 1) + part; }

namespace
{
constexpr int defaultGlideRange = 48; // what MPE controllers send unless told otherwise
constexpr float fullGlide = 12.0f;    // semitones of finger travel that count as 100% when Glide modulates

// These keep following their sources while a note sounds. The rest shape how it
// scatters, which is settled when it starts.
constexpr Knob liveKnobs[] { kTune, kPan, kDistance, kCutoff, kReverb, kLevel };
constexpr ModSource liveSources[] { msModWheel, msPitchBend, msPressure, msSlide, msGlide, msLift };

template <typename List>
bool isOneOf (const List& list, int value)
{
    return std::any_of (std::begin (list), std::end (list), [value] (auto v) { return (int) v == value; });
}

juce::String signedNumber (float v, int decimals) { return (v > 0 ? "+" : "") + juce::String (v, decimals); }

juce::String knobText (int knob, float v)
{
    switch (knob)
    {
        case kCount: return juce::String (juce::roundToInt (v));
        case kSpread:
        case kEarly:
        case kLength: return juce::String (v, std::abs (v) < 100.0f && knob != kLength ? 1 : 0) + " ms";
        case kSkew: return juce::String (v, 1);
        case kTune: return signedNumber (v, 1) + " st";
        case kScatter: return juce::String (v, 2) + " st";
        case kPan: return std::abs (v) < 0.5f ? juce::String ("C") : juce::String (juce::roundToInt (std::abs (v))) + (v < 0 ? "L" : "R");
        case kDistance:
        case kDepth: return juce::String (v, 2) + " m";
        case kCutoff: return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, 1) + " kHz";
        case kRoom: return juce::String (v, 2) + " s";
        case kLevel: return signedNumber (v, 1) + " dB";
        default: return juce::String (juce::roundToInt (v)) + " %";
    }
}

float knobFromText (int knob, const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    if (knob == kPan)
        return t.startsWith ("c") ? 0.0f : t.endsWith ("l") ? -std::abs (t.getFloatValue()) : t.getFloatValue();
    if (knob == kCutoff && t.contains ("k"))
        return t.getFloatValue() * 1000.0f;
    return t.getFloatValue();
}
} // namespace

//==============================================================================
BristleProcessor::BristleProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createLayout())
{
    formats.registerBasicFormats();
    for (size_t k = 0; k < numKnobs; ++k)
    {
        knobs[k] = apvts.getParameter (knobInfo()[k].id);
        knobValues[k] = apvts.getRawParameterValue (knobInfo()[k].id);
    }
    for (int s = 0; s < numModSlots; ++s)
        modSlots[(size_t) s] = { apvts.getRawParameterValue (modId (s, "source")), apvts.getRawParameterValue (modId (s, "target")),
                                 apvts.getRawParameterValue (modId (s, "amount")) };
    lookAheadParam = apvts.getRawParameterValue (ParamIds::lookAhead);
    modKeysParam = apvts.getRawParameterValue (ParamIds::modKeys);
    bendRangeParam = apvts.getRawParameterValue (ParamIds::bendRange);
    glideRangeParam = apvts.getRawParameterValue (ParamIds::glideRange);
    apvts.addParameterListener (ParamIds::lookAhead, this);
    stroke.dots.reserve (1024);
    loadFactory (0);
}

BristleProcessor::~BristleProcessor()
{
    apvts.removeParameterListener (ParamIds::lookAhead, this);
    cancelPendingUpdate();
}

juce::AudioProcessorValueTreeState::ParameterLayout BristleProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    StringArray targets;
    for (int k = 0; k < numKnobs; ++k)
    {
        const auto& i = knobInfo()[(size_t) k];
        NormalisableRange<float> range (i.min, i.max, k == kCount ? 1.0f : 0.0f);
        if (i.centre > 0.0f)
            range.setSkewForCentre (i.centre);
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { i.id, 1 }, i.name, range, i.initial,
            AudioParameterFloatAttributes()
                .withStringFromValueFunction ([k] (float v, int) { return knobText (k, v); })
                .withValueFromStringFunction ([k] (const String& t) { return knobFromText (k, t); })));
        targets.add (i.name);
    }
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIds::lookAhead, 1 }, "Look-ahead", false));
    layout.add (std::make_unique<AudioParameterInt> (
        ParameterID { ParamIds::modKeys, 1 }, "Mod Keys Below", 0, 96, 0,
        AudioParameterIntAttributes().withStringFromValueFunction (
            [] (int v, int) { return v == 0 ? String ("Off") : MidiMessage::getMidiNoteName (v, true, true, 3); })));

    const auto semitones = AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return v == 0 ? String ("Off") : String (v) + " st"; });
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ParamIds::bendRange, 1 }, "Bend Range", 0, 24, 2, semitones));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { ParamIds::glideRange, 1 }, "Glide Range", 0, 96, defaultGlideRange, semitones));

    // The last two are ready for an MPE controller: press to swell, slide to brighten.
    static constexpr int defaultTargets[numModSlots] { kLevel, kSpread, kCutoff, kPan, kLevel, kCutoff };
    static constexpr int defaultSources[numModSlots] { msOff, msOff, msOff, msOff, msPressure, msSlide };
    static constexpr float defaultAmounts[numModSlots] { 50, 50, 50, 50, 25, 50 };
    for (int s = 0; s < numModSlots; ++s)
    {
        const String name = "Mod " + String (s + 1);
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { modId (s, "source"), 1 }, name + " Source", modSourceNames(), defaultSources[s]));
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { modId (s, "target"), 1 }, name + " Target", targets, defaultTargets[s]));
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { modId (s, "amount"), 1 }, name + " Amount", NormalisableRange<float> (-100.0f, 100.0f), defaultAmounts[s],
            AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return signedNumber (v, 0) + " %"; })));
    }
    return layout;
}

//==============================================================================
bool BristleProcessor::loadFile (const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    auto next = reader != nullptr ? Impulse::read (*reader, file.getFileNameWithoutExtension(), -1) : nullptr;
    if (next == nullptr)
        return false;
    setImpulse (std::move (next));
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    return true;
}

void BristleProcessor::loadFactory (int index) { setImpulse (loadFactoryImpulse (index)); }

void BristleProcessor::setImpulse (std::shared_ptr<const Impulse> next)
{
    if (next == nullptr)
        return;
    {
        const juce::SpinLock::ScopedLockType lock (impulseLock);
        engine.silenceVoices(); // they were reading the old one
        impulse.swap (next);
    }
    ++impulseVersion;
    // The old impulse is freed here, off the audio thread.
}

//==============================================================================
void BristleProcessor::updateLatency()
{
    setLatencySamples (lookAheadOn() ? juce::roundToInt (Engine::lookAheadSeconds * currentRate) : 0);
}

void BristleProcessor::prepareToPlay (double sampleRate, int)
{
    currentRate = sampleRate;
    engine.prepare (sampleRate);
    touches = {};
    playing = {};
    outputGain = juce::Decibels::decibelsToGain (knobValues[kLevel]->load());
    updateLatency();
}

bool BristleProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void BristleProcessor::handleMidi (const juce::MidiMessage& m)
{
    const int channel = m.getChannel();
    auto& touch = touches[(size_t) channel];
    if (m.isNoteOn())
    {
        const int split = (int) modKeysParam->load();
        if (m.getNoteNumber() < split)
            modKeyValue = juce::jlimit (0.0f, 1.0f, (float) (m.getNoteNumber() - (split - modKeySpan)) / (float) (modKeySpan - 1));
        else
            playNote (channel, m.getNoteNumber(), m.getFloatVelocity());
    }
    else if (m.isNoteOff())
    {
        releaseNote (channel, m.getNoteNumber(), m.getFloatVelocity());
    }
    else if (m.isControllerOfType (1))
    {
        modWheel = (float) m.getControllerValue() / 127.0f;
        touchChanged (wholeKeyboard);
    }
    else if (m.isControllerOfType (74))
    {
        const auto v = (float) (m.getControllerValue() - 64);
        touch.slide = v / (v < 0.0f ? 64.0f : 63.0f);
        touchChanged (channel);
    }
    else if (m.isPitchWheel())
    {
        const auto v = (float) (m.getPitchWheelValue() - 8192);
        touch.bend = v / (v < 0.0f ? 8192.0f : 8191.0f);
        touchChanged (channel);
    }
    else if (m.isChannelPressure())
    {
        touch.pressure = (float) m.getChannelPressureValue() / 127.0f;
        touchChanged (channel);
    }
    else if (m.isAftertouch()) // per key, from keyboards that aren't MPE
    {
        for (auto& p : playing)
            if (p.held && p.channel == channel && p.note == m.getNoteNumber())
                p.touch.pressure = (float) m.getAfterTouchValue() / 127.0f;
        touchChanged (channel, m.getNoteNumber());
    }
    else if (m.isResetAllControllers())
    {
        touch = {};
        touchChanged (channel);
    }
    else if (m.isAllSoundOff())
    {
        engine.reset();
        playing = {};
        touches = {};
    }
}

void BristleProcessor::touchChanged (int channel, int note)
{
    for (auto& p : playing)
    {
        // A finger that has left can't move its note any more, but the whole keyboard still can.
        if (p.id == 0 || (channel != wholeKeyboard && ! (p.held && p.channel == channel)) || (note >= 0 && ! (p.held && p.note == note)))
            continue;
        if (note < 0 && channel != wholeKeyboard)
            p.touch = touches[(size_t) channel];
        express (p);
    }
}

void BristleProcessor::releaseNote (int channel, int note, float velocity)
{
    for (auto& p : playing)
        if (p.held && p.channel == channel && p.note == note)
        {
            p.sources[msLift] = velocity;
            express (p);
            p.held = false;
        }
}

// Turns bends, slides and pressure into modulation sources.
void BristleProcessor::readTouch (Playing& p) const
{
    const auto& all = touches[wholeKeyboard];
    const float range = glideRangeParam->load() > 0.0f ? glideRangeParam->load() : (float) defaultGlideRange;
    p.sources[msModWheel] = modWheel;
    p.sources[msPitchBend] = all.bend;
    p.sources[msPressure] = juce::jmax (all.pressure, p.touch.pressure);
    p.sources[msSlide] = juce::jlimit (-1.0f, 1.0f, all.slide + p.touch.slide);
    p.sources[msGlide] = juce::jlimit (-1.0f, 1.0f, p.touch.bend * range / fullGlide);
    // Gliding is moving along the keys, so it follows Key Track as they do.
    p.bend = all.bend * bendRangeParam->load() + p.touch.bend * glideRangeParam->load() * p.keyTrack;
}

// Modulation moves the knob: 100% is its full travel.
std::array<float, numKnobs> BristleProcessor::modulated (const Sources& sources) const
{
    std::array<float, numKnobs> at {};
    for (size_t k = 0; k < numKnobs; ++k)
        at[k] = knobs[k]->convertTo0to1 (knobValues[k]->load());
    for (auto& slot : modSlots)
        at[(size_t) slot.target->load()] += sources[(size_t) slot.source->load()] * slot.amount->load() * 0.01f;
    for (auto& v : at)
        v = juce::jlimit (0.0f, 1.0f, v);
    return at;
}

BristleProcessor::Settings BristleProcessor::settingsFor (const Playing& p) const
{
    const auto at = modulated (p.sources);
    Settings s;
    for (size_t k = 0; k < numKnobs; ++k)
        s.knob[k] = knobs[k]->convertFrom0to1 (at[k]);
    s.semitones = s.knob[kTune] + p.bend;
    return s;
}

void BristleProcessor::show (const Playing& p)
{
    for (size_t i = 0; i < p.sources.size(); ++i)
        shownSources[i] = p.sources[i];
    shownBend = p.bend;
    hasPlayed = true;
}

bool BristleProcessor::effectiveKnobs (std::array<float, numKnobs>& at) const
{
    Sources sources;
    for (size_t i = 0; i < sources.size(); ++i)
        sources[i] = shownSources[i];
    at = modulated (sources);
    // Bends aren't modulation, but they do move the pitch.
    const float tune = knobs[kTune]->convertFrom0to1 (at[kTune]) + shownBend;
    at[kTune] = knobs[kTune]->convertTo0to1 (juce::jlimit (knobInfo()[kTune].min, knobInfo()[kTune].max, tune));
    return hasPlayed;
}

// Moves a sounding note from how it started to where its sources are now.
void BristleProcessor::express (Playing& p)
{
    readTouch (p);
    if (p.id == lastPlayed)
        show (p);
    const auto now = settingsFor (p);
    const auto& was = p.start;
    Expression e;
    e.level = juce::Decibels::decibelsToGain (now.knob[kLevel] - was.knob[kLevel]);
    e.direct = was.knob[kDistance] / now.knob[kDistance];
    e.room = now.knob[kReverb] * 0.01f;
    e.pan = (now.knob[kPan] - was.knob[kPan]) * 0.01f;
    e.semitones = now.semitones - was.semitones;
    e.brightness = now.knob[kCutoff] / was.knob[kCutoff] * std::pow (e.direct, 1.2f); // farther is duller
    engine.express (p.id, e, lookAheadOn());
}

void BristleProcessor::playNote (int channel, int note, float velocity)
{
    if (impulse == nullptr)
        return;

    const float key = (float) (note - rootNote);
    Playing p;
    p.channel = channel;
    p.note = note;
    p.held = channel > 0;
    if (channel > wholeKeyboard)
        p.touch = touches[(size_t) channel];
    p.sources[msKey] = juce::jlimit (-1.0f, 1.0f, key / 24.0f);
    p.sources[msVelocity] = velocity;
    p.sources[msModKeys] = modKeyValue;
    p.sources[msRandom] = engine.random.nextFloat() * 2.0f - 1.0f;
    readTouch (p);
    p.keyTrack = settingsFor (p).knob[kKeyTrack] * 0.01f;
    readTouch (p); // again, now that Key Track is known
    p.start = settingsFor (p);
    const auto& v = p.start.knob;

    StrokeSettings s;
    s.count = juce::roundToInt (v[kCount]);
    s.spreadMs = v[kSpread];
    s.skew = -v[kSkew]; // the knob points to where the impulses bunch up; the math counts the tail
    s.earlyMs = v[kEarly];
    s.thump = v[kThump] * 0.01f;
    s.semitones = p.start.semitones + key * p.keyTrack;
    s.scatter = v[kScatter];
    s.lengthMs = v[kLength];
    s.pan = v[kPan] * 0.01f;
    s.width = v[kWidth] * 0.01f;
    s.distance = v[kDistance];
    s.depth = v[kDepth];
    s.cutoff = v[kCutoff];
    s.reverb = v[kReverb] * 0.01f;
    // The Level knob itself is applied to the whole output; only its modulation belongs to the note.
    s.velocity = std::pow (velocity, 1.5f) * juce::Decibels::decibelsToGain (v[kLevel] - knobValues[kLevel]->load());
    roomTurn = knobs[kRoom]->convertTo0to1 (v[kRoom]) - knobs[kRoom]->convertTo0to1 (knobValues[kRoom]->load());

    // Can anything move while it sounds?
    s.expressive = bendRangeParam->load() > 0.0f || (channel > wholeKeyboard && glideRangeParam->load() > 0.0f);
    for (auto& slot : modSlots)
        s.expressive = s.expressive
                       || (! juce::exactlyEqual (slot.amount->load(), 0.0f) && isOneOf (liveSources, (int) slot.source->load())
                           && isOneOf (liveKnobs, (int) slot.target->load()));

    const bool lookAhead = lookAheadOn();
    p.id = engine.noteOn (*impulse, s, lookAhead);
    lastPlayed = p.id;
    show (p);
    playing[nextPlaying] = p; // twice as many as the engine has voices, so only dead ones are written over
    nextPlaying = (nextPlaying + 1) % playing.size();

    samplesSinceStroke = lookAhead ? -(juce::int64) (Engine::lookAheadSeconds * currentRate) : 0;
    const juce::SpinLock::ScopedTryLockType lock (strokeLock);
    if (lock.isLocked())
    {
        stroke.dots.assign (engine.lastDots().begin(), engine.lastDots().end()); // reserved, so no allocation
        ++stroke.number;
    }
}

void BristleProcessor::copyStroke (Stroke& out) const
{
    const juce::SpinLock::ScopedLockType lock (strokeLock);
    if (out.number != stroke.number)
        out = stroke;
}

void BristleProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    const juce::SpinLock::ScopedTryLockType lock (impulseLock);
    if (! lock.isLocked())
        return; // a new impulse is being swapped in

    float* outL = buffer.getWritePointer (0);
    float* outR = buffer.getWritePointer (1);

    if (auditionRequested.exchange (false))
        playNote (0, rootNote, 0.8f); // no channel, so nothing holds it
    // Room is shared by every note, so the last one played decides how it's turned.
    auto room = [this] { return knobs[kRoom]->convertFrom0to1 (juce::jlimit (0.0f, 1.0f, knobs[kRoom]->convertTo0to1 (knobValues[kRoom]->load()) + roomTurn)); };

    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = juce::jlimit (pos, numSamples, meta.samplePosition);
        if (at > pos)
            engine.render (impulse.get(), outL + pos, outR + pos, at - pos, room());
        samplesSinceStroke += at - pos;
        pos = at;
        handleMidi (meta.getMessage());
    }
    if (pos < numSamples)
        engine.render (impulse.get(), outL + pos, outR + pos, numSamples - pos, room());
    samplesSinceStroke += numSamples - pos;
    strokeAgeMs = (float) ((double) samplesSinceStroke * 1000.0 / currentRate);

    // Level, then a soft ceiling for chords of dense strokes.
    const float target = juce::Decibels::decibelsToGain (knobValues[kLevel]->load());
    const float step = (target - outputGain) / (float) juce::jmax (1, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        outputGain += step;
        outL[i] = std::tanh (outL[i] * outputGain);
        outR[i] = std::tanh (outR[i] * outputGain);
    }
    outputGain = target;
}

//==============================================================================
void BristleProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement xml ("Bristle");
    xml.addChildElement (apvts.copyState().createXml().release());
    if (impulse != nullptr)
    {
        auto* e = xml.createNewChildElement ("Impulse");
        e->setAttribute ("name", impulse->name);
        e->setAttribute ("factory", impulse->factoryIndex >= 0);
        if (impulse->factoryIndex < 0)
        {
            // Dropped sounds travel inside the song, so moving the file can't break it.
            juce::MemoryBlock pcm ((size_t) impulse->length * 2);
            auto* p = static_cast<juce::int16*> (pcm.getData());
            for (int i = 0; i < impulse->length; ++i)
                p[i] = (juce::int16) juce::ByteOrder::swapIfBigEndian (
                    (juce::uint16) (juce::int16) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, impulse->data[(size_t) i]) * 32767.0f));
            e->setAttribute ("rate", impulse->sampleRate);
            e->setAttribute ("pcm16", juce::Base64::toBase64 (pcm.getData(), pcm.getSize()));
        }
    }
    copyXmlToBinary (xml, dest);
}

void BristleProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("Bristle"))
        return;
    if (auto* params = xml->getChildByName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*params));
    updateLatency();

    auto* e = xml->getChildByName ("Impulse");
    if (e == nullptr)
        return;
    const auto name = e->getStringAttribute ("name");
    if (e->getBoolAttribute ("factory"))
    {
        const auto& list = factoryImpulses();
        for (size_t i = 0; i < list.size(); ++i)
            if (name == list[i].name)
                return loadFactory ((int) i);
        return;
    }
    juce::MemoryOutputStream pcm;
    const double rate = e->getDoubleAttribute ("rate");
    if (! juce::Base64::convertFromBase64 (pcm, e->getStringAttribute ("pcm16")) || pcm.getDataSize() < 4 || rate < 1000.0)
        return;
    const auto* p = static_cast<const char*> (pcm.getData());
    std::vector<float> samples (pcm.getDataSize() / 2);
    for (size_t i = 0; i < samples.size(); ++i)
        samples[i] = (float) (juce::int16) juce::ByteOrder::littleEndianShort (p + i * 2) / 32767.0f;
    setImpulse (Impulse::make (std::move (samples), rate, name, -1));
}

juce::AudioProcessorEditor* BristleProcessor::createEditor() { return new BristleEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BristleProcessor(); }
