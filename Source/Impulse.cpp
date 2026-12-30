#include "Impulse.h"

#include <BinaryData.h>
#include <juce_dsp/juce_dsp.h>

float Impulse::bandFrequency (int band) { return 20.0f * std::pow (1000.0f, ((float) band + 0.5f) / (float) numBands); }

std::shared_ptr<const Impulse> Impulse::make (std::vector<float> samples, double rate, const juce::String& name, int factoryIndex)
{
    auto imp = std::make_shared<Impulse>();
    imp->length = (int) samples.size();
    imp->sampleRate = rate;
    imp->name = name;
    imp->factoryIndex = factoryIndex;

    double total = 1.0e-12;
    for (float v : samples)
        total += (double) v * v;
    double sum = 0.0;
    int i = 0;
    for (int k = 1; k <= numEnergySteps; ++k)
    {
        for (const int end = (int) ((juce::int64) imp->length * k / numEnergySteps); i < end; ++i)
            sum += (double) samples[(size_t) i] * samples[(size_t) i];
        imp->energyUpTo[(size_t) k] = (float) (sum / total);
    }

    int order = 10;
    while ((1 << order) < imp->length)
        ++order;
    const int size = 1 << order;
    std::vector<float> fft ((size_t) size * 2, 0.0f);
    std::copy (samples.begin(), samples.end(), fft.begin());
    juce::dsp::FFT (order).performFrequencyOnlyForwardTransform (fft.data(), true);
    for (int bin = 1; bin <= size / 2; ++bin)
    {
        const double hz = bin * rate / size;
        const int band = juce::jlimit (0, numBands - 1, (int) std::floor (std::log (hz / 20.0) / std::log (1000.0) * numBands));
        imp->bandEnergy[(size_t) band] += (float) (2.0 * (double) fft[(size_t) bin] * fft[(size_t) bin] / size);
    }

    samples.push_back (0.0f);
    samples.push_back (0.0f);
    imp->data = std::move (samples);
    return imp;
}

std::shared_ptr<const Impulse> Impulse::read (juce::AudioFormatReader& reader, const juce::String& name, int factoryIndex)
{
    if (reader.lengthInSamples < 2 || reader.sampleRate <= 0.0 || reader.numChannels < 1)
        return nullptr;

    // Look a while past the silence in front, but don't pull a whole song into memory.
    const int len = (int) juce::jmin (reader.lengthInSamples, (juce::int64) (reader.sampleRate * 30.0));
    juce::AudioBuffer<float> audio (juce::jmin (2, (int) reader.numChannels), len);
    audio.clear();
    reader.read (&audio, 0, len, 0, true, audio.getNumChannels() > 1);
    if (audio.getNumChannels() > 1)
        audio.addFrom (0, 0, audio, 1, 0, len);

    const float* x = audio.getReadPointer (0);
    const float peak = audio.getMagnitude (0, 0, len);
    if (! (peak > 1.0e-5f) || ! std::isfinite (peak))
        return nullptr;

    int start = 0;
    while (std::abs (x[start]) < peak * 0.01f)
        ++start;
    start = juce::jmax (0, start - (int) (reader.sampleRate * 0.001));
    const int length = juce::jmin (len - start, (int) (reader.sampleRate * maxSeconds));

    std::vector<float> out ((size_t) length);
    const int fade = length < len - start ? (int) (reader.sampleRate * 0.05) : 0; // only when cut short
    for (int i = 0; i < length; ++i)
        out[(size_t) i] = x[start + i] / peak * (i >= length - fade ? (float) (length - i) / (float) fade : 1.0f);
    return make (std::move (out), reader.sampleRate, name, factoryIndex);
}

const std::vector<FactoryImpulse>& factoryImpulses()
{
    // Saved songs refer to these by name, so don't rename one.
    static const std::vector<FactoryImpulse> list {
        { "BRISTLE", "Click", nullptr },
        { "NATURE", "Water Splash", "Water-Splash.wav" },
        { "NATURE", "Bird", "Bird.wav" },
        { "NATURE", "Crow", "Crow.wav" },
        { "DRUM MACHINE", "808 Kick", "808-Kick.wav" },
        { "DRUM MACHINE", "Electro Snare", "Electro-Snare.wav" },
        { "DRUM MACHINE", "Zap Hat", "Zap-Hat.wav" },
        { "DRUM MACHINE", "Blip", "Blip.wav" },
        { "FOLEY", "Clap", "Clap.wav" },
        { "FOLEY", "Finger Snap", "Finger-Snap.wav" },
        { "FOLEY", "Slapstick", "Slapstick.wav" },
        { "FOLEY", "Door", "Door.wav" },
        { "TUNED", "Woodblock", "Woodblock.wav" },
        { "TUNED", "Kalimba", "Kalimba.wav" },
        { "TUNED", "Hand Bell", "Hand-Bell.wav" },
        { "FX", "Swoosh", "Swoosh.wav" },
        { "FX", "Glitch", "Glitch.wav" },
        { "FX", "Vinyl Scratch", "Vinyl-Scratch.wav" },
        { "VOICE", "Hey", "Hey.wav" },
        { "VOICE", "Ha", "Ha.wav" },
        { "VOICE", "Wow", "Wow.wav" },
    };
    return list;
}

std::shared_ptr<const Impulse> loadFactoryImpulse (int index)
{
    const auto& entry = factoryImpulses()[(size_t) index];
    if (entry.file == nullptr)
    {
        // One full-scale sample through a 60 Hz high-pass: thousands landing on
        // the same side would otherwise push the speaker instead of clicking.
        std::vector<float> x (1024, 0.0f);
        x[0] = 1.0f;
        const float k = (float) std::exp (-juce::MathConstants<double>::twoPi * 60.0 / 48000.0);
        for (int pass = 0; pass < 2; ++pass)
        {
            float px = 0.0f, y = 0.0f;
            for (float& v : x)
            {
                y = k * (y + v - px);
                px = v;
                v = y;
            }
        }
        return Impulse::make (std::move (x), 48000.0, entry.name, index);
    }
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        if (juce::String (BinaryData::originalFilenames[i]) == entry.file)
        {
            int size = 0;
            const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            std::unique_ptr<juce::AudioFormatReader> reader (
                juce::WavAudioFormat().createReaderFor (new juce::MemoryInputStream (data, (size_t) size, false), true));
            return reader != nullptr ? Impulse::read (*reader, entry.name, index) : nullptr;
        }
    jassertfalse;
    return nullptr;
}
