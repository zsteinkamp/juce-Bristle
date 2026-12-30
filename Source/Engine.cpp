#include "Engine.h"

#include <algorithm>

namespace
{
constexpr float nearest = 0.5f, farthest = 6.0f; // any closer and single impulses spike over the stroke
constexpr float lowestCutoff = 200.0f, highestCutoff = 20000.0f;
constexpr float levelJitter = 0.3f;
constexpr double soundSpeed = 343.0;

// Complex y += a * b, where each holds n real parts and then n imaginary ones.
// This is where nearly all the time goes. With the parts kept apart and the
// pointers marked as separate, every compiler does several bins at once;
// interleaved, MSVC may not.
void addProduct (float* __restrict y, const float* __restrict a, const float* __restrict b, int n)
{
    float* __restrict yi = y + n;
    const float* __restrict ai = a + n;
    const float* __restrict bi = b + n;
    for (int i = 0; i < n; ++i)
    {
        y[i] += a[i] * b[i] - ai[i] * bi[i];
        yi[i] += a[i] * bi[i] + ai[i] * b[i];
    }
}

float gaussian (juce::Random& r)
{
    return std::sqrt (-2.0f * std::log (1.0f - r.nextFloat())) * std::cos (juce::MathConstants<float>::twoPi * r.nextFloat());
}

// Skew-normal scaled to a standard deviation of 1 with its PEAK at 0, so Skew
// changes the shape of a stroke without moving it.
struct SkewShape
{
    float d, mode, sd;

    explicit SkewShape (float skew)
    {
        d = skew / std::sqrt (1.0f + skew * skew);
        const float mean = d * std::sqrt (2.0f / juce::MathConstants<float>::pi);
        sd = std::sqrt (1.0f - mean * mean);
        mode = 0.0f;
        if (std::abs (skew) > 1.0e-3f)
        {
            const float ratio = mean / sd;
            const float g = (4.0f - juce::MathConstants<float>::pi) / 2.0f * ratio * ratio * ratio;
            mode = mean - g * sd / 2.0f
                   - (skew > 0.0f ? 0.5f : -0.5f) * std::exp (-juce::MathConstants<float>::twoPi / std::abs (skew));
        }
    }

    float draw (juce::Random& r) const
    {
        return (d * std::abs (gaussian (r)) + std::sqrt (1.0f - d * d) * gaussian (r) - mode) / sd;
    }

    // How much of a wave turning w radians per standard deviation survives
    // adding up copies with these arrival times (squared, 0..1): the
    // distribution's characteristic function, exp(-t^2)(1 + erfi(x)^2).
    double coherence (double w) const
    {
        const double t = w / sd;
        const double x = std::abs (d) * t / juce::MathConstants<double>::sqrt2;
        // erfi through Dawson's integral (Rybicki's method), which can't overflow.
        double dawson = 0.0;
        if (x < 0.2)
        {
            dawson = x * (1.0 - 2.0 / 3.0 * x * x);
        }
        else
        {
            const double h = 0.4;
            const int n0 = 2 * (int) (0.5 * x / h + 0.5);
            const double xp = x - n0 * h;
            for (int i = 0; i < 6; ++i)
            {
                const double a = (2 * i + 1) * h;
                dawson += std::exp (-(xp - a) * (xp - a)) / (n0 + 2 * i + 1) + std::exp (-(xp + a) * (xp + a)) / (n0 - 2 * i - 1);
            }
            dawson *= 0.5641895835; // 1/sqrt(pi)
        }
        const double e = 2.0 * 0.5641895835 * dawson * std::exp (x * x - t * t / 2.0);
        return std::exp (-t * t) + e * e;
    }
};
} // namespace

void Engine::prepare (double sampleRate)
{
    sr = sampleRate;
    const int order = sr > 128000.0 ? 12 : sr > 64000.0 ? 11 : 10;
    blockSize = 1 << order;
    partSize = 2 * (blockSize + 1); // complex bins of a transform twice the block
    fft = std::make_unique<juce::dsp::FFT> (order + 1);
    work.assign ((size_t) blockSize * 4, 0.0f);
    product.assign ((size_t) partSize, 0.0f);
    pool.calloc ((size_t) poolParts * (size_t) partSize); // only touched pages use memory
    freeParts.clear();
    freeParts.reserve (poolParts);
    for (int i = poolParts; --i >= 0;)
        freeParts.push_back (i);

    longestTick = 0;
    for (int f = 0; f < numFilters; ++f)
    {
        const double hz = lowestCutoff * std::pow (highestCutoff / lowestCutoff, f / (double) (numFilters - 1));
        const double k = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * hz / sr);
        auto& shape = tickShape[(size_t) f];
        shape.clear();
        double a = 0.0, b = 0.0;
        do
        {
            a += k * ((shape.empty() ? 1.0 : 0.0) - a);
            b += k * (a - b);
            shape.push_back ((float) b);
        } while (a + b > 1.0e-4 * k);
        longestTick = juce::jmax (longestTick, (int) shape.size());
    }

    const auto maxEar = (size_t) (0.0004 * sr) + 2;
    for (auto& v : voices)
    {
        v.active = false;
        v.numStreams = 0;
        v.ticks.resize (maxImpulses);
        for (auto& st : v.streams)
            for (int b = 0; b < numBuses; ++b)
            {
                st.out[b].assign ((size_t) blockSize, 0.0f);
                st.tail[b].assign ((size_t) blockSize, 0.0f);
                st.carry[b].assign ((size_t) blockSize * 2 + (size_t) longestTick + maxEar, 0.0f);
            }
    }
    dots.reserve (1024);

    static constexpr int lengths[] { 887, 1123, 1361, 1571, 1777, 1993, 2251, 2503 }; // at 48 kHz
    for (size_t i = 0; i < lines.size(); ++i)
        lines[i].assign ((size_t) (lengths[i] * sr / 48000.0), 0.0f);
    roomDamp = 1.0f - (float) std::exp (-juce::MathConstants<double>::twoPi * 4500.0 / sr);
    dcCoeff = (float) std::exp (-juce::MathConstants<double>::twoPi * 20.0 / sr);
    reset();
}

void Engine::silenceVoices()
{
    for (auto& v : voices)
        endVoice (v);
}

void Engine::reset()
{
    silenceVoices();
    for (auto& l : lines)
        std::fill (l.begin(), l.end(), 0.0f);
    linePos.fill (0);
    lineLp.fill (0.0f);
    juce::zeromem (dcX, sizeof (dcX));
    juce::zeromem (dcY, sizeof (dcY));
}

int Engine::activeVoices() const
{
    return (int) std::count_if (voices.begin(), voices.end(), [] (const Voice& v) { return v.active; });
}

// Evens out the level: the same velocity gives about the same loudness whatever
// the impulse, count or spread. Impulses add up like noise where their timing is
// scattered against the wavelength, but pile straight up below that (think of
// thousands of 808 kicks within 14 ms), so both are summed over the spectrum.
float Engine::strokeGain (const Impulse& imp, const StrokeSettings& s, double sampleRate)
{
    const SkewShape shape (s.skew);
    const double pitch = std::pow (2.0, s.semitones / 12.0);
    const double step = pitch * imp.sampleRate / sampleRate;
    const double n = s.count;
    const double meanSquare = std::exp (2.0 * levelJitter * levelJitter);
    const double squareMean = std::exp ((double) levelJitter * levelJitter);
    double energy = 0.0;
    for (int b = 0; b < Impulse::numBands; ++b)
    {
        const double hz = Impulse::bandFrequency (b) * pitch;
        const double lp = 1.0 + (hz / s.cutoff) * (hz / s.cutoff);
        const double together = n * (n - 1.0) * s.thump * s.thump * squareMean
                                * shape.coherence (juce::MathConstants<double>::twoPi * hz * s.spreadMs * 0.001);
        energy += imp.bandEnergy[(size_t) b] / (lp * lp) * (n * meanSquare + together);
    }

    const double seconds = imp.length / (step * sampleRate);
    const double heard = juce::jlimit (0.0, 1.0, s.lengthMs * 0.001 / seconds) * Impulse::numEnergySteps;
    const int k = juce::jmin (Impulse::numEnergySteps - 1, (int) heard);
    const double share = imp.energyUpTo[(size_t) k]
                         + (heard - k) * (imp.energyUpTo[(size_t) k + 1] - imp.energyUpTo[(size_t) k]);
    energy *= juce::jmax (0.02, share) / step;

    // The ear sums energy over about 200 ms; past that, hold the level instead.
    const double duration = 2.5 * s.spreadMs * 0.001 + juce::jmin (seconds, s.lengthMs * 0.001) * 0.3;
    const double target = 0.002 * sampleRate * juce::jmax (1.0, duration / 0.2);
    // A few short impulses can't carry that much energy without clipping, so a
    // single one never goes over 0.8.
    return s.velocity * juce::jmin (0.8f, (float) std::sqrt (target / juce::jmax (1.0e-9, energy)));
}

int Engine::takePart()
{
    if (freeParts.empty())
        return -1;
    const int i = freeParts.back();
    freeParts.pop_back();
    return i;
}

void Engine::storePart (int index)
{
    float* p = part (index);
    for (int i = 0; i < partSize / 2; ++i)
    {
        p[i] = work[(size_t) i * 2];
        p[i + partSize / 2] = work[(size_t) i * 2 + 1];
    }
}

void Engine::endVoice (Voice& v)
{
    auto release = [this] (int& i) {
        if (i >= 0)
            freeParts.push_back (i);
        i = -1;
    };
    for (int n = 0; n < v.numStreams; ++n)
    {
        auto& st = v.streams[(size_t) n];
        for (auto& bus : st.train)
            for (int i = 0; i <= st.lastTrainPart; ++i)
                release (bus[(size_t) i]);
        for (int i = 0; i < juce::jmin (st.block, st.numImpulseParts); ++i)
            release (st.impulse[(size_t) i]);
        st.active = false;
    }
    v.numStreams = 0;
    v.active = false;
}

juce::uint32 Engine::noteOn (const Impulse& imp, const StrokeSettings& s, bool lookAhead)
{
    Voice* voice = nullptr;
    Voice* oldest = nullptr;
    int sounding = 0;
    for (auto& v : voices)
    {
        if (! v.active)
        {
            voice = &v;
        }
        else if (v.gainStep >= 0.0f)
        {
            ++sounding;
            if (oldest == nullptr || v.age < oldest->age)
                oldest = &v;
        }
    }
    // Fade the oldest while there are still free voices, so nothing is cut hard.
    if (oldest != nullptr && (sounding >= maxVoices - 3 || freeParts.size() < poolParts / 4))
        oldest->gainStep = -1.0f / (float) (0.02 * sr);
    if (voice == nullptr)
        voice = &*std::min_element (voices.begin(), voices.end(), [] (auto& a, auto& b) { return a.age < b.age; });
    endVoice (*voice);

    const SkewShape shape (s.skew);
    const float gain = strokeGain (imp, s, sr);
    const double origin = lookAhead ? lookAheadSeconds : 0.0;
    const float filterScale = (numFilters - 1) / std::log (highestCutoff / lowestCutoff);
    const int wanted = juce::jlimit (1, maxImpulses, s.count);
    const int dotEvery = juce::jmax (1, wanted / 500);
    const int numStreams = s.scatter > 0.0f ? juce::jmin (maxStreams, wanted) : 1;

    const float push = s.width > 1.0f ? 1.0f / juce::jmax (1.0e-6f, 2.0f - s.width) : 1.0f;
    int count = 0;
    dots.clear();
    for (int i = 0; i < wanted; ++i)
    {
        const float distance = juce::jlimit (nearest, farthest, s.distance + gaussian (random) * s.depth);
        double t = 0.0;
        bool fits = false;
        for (int attempt = 0; attempt < 8 && ! fits; ++attempt)
        {
            const double ms = (wanted == 1 ? 0.0 : shape.draw (random) * s.spreadMs) - s.earlyMs;
            t = origin + ms * 0.001 + (distance - s.distance) / soundSpeed;
            fits = ! lookAhead || t >= 0.0; // nothing can land before the look-ahead begins
        }
        if (! fits)
            continue;

        const float pan = juce::jlimit (-1.0f, 1.0f, (s.pan + gaussian (random) * juce::jmin (1.0f, s.width)) * push);
        const float angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        const float amp = gain * std::exp (gaussian (random) * levelJitter)
                          * (random.nextFloat() < (1.0f + s.thump) * 0.5f ? 1.0f : -1.0f);
        const float cut = juce::jlimit (lowestCutoff, highestCutoff, s.cutoff / std::pow (distance, 1.2f));

        auto& tick = voice->ticks[(size_t) count++];
        tick.start = (int) std::lround (t * sr);
        tick.level[busL] = amp * std::cos (angle) / distance;
        tick.level[busR] = amp * std::sin (angle) / distance;
        tick.level[busRoom] = amp * (s.expressive ? 1.0f : s.reverb); // the room doesn't fall off with distance, so far impulses sound wetter
        tick.filter = (juce::uint8) juce::roundToInt (std::log (cut / lowestCutoff) * filterScale);
        const float ear = pan * 0.0003f * (float) sr; // the far ear hears it later
        tick.earL = (juce::uint8) juce::roundToInt (juce::jmax (0.0f, ear));
        tick.earR = (juce::uint8) juce::roundToInt (juce::jmax (0.0f, -ear));
        tick.stream = (juce::uint8) (i % numStreams);
        if (i % dotEvery == 0 && dots.size() < dots.capacity())
            dots.push_back ({ (float) ((t - origin) * 1000.0), pan, distance });
    }
    if (count == 0)
        return 0;

    const auto begin = voice->ticks.begin(), end = begin + count;
    if (! lookAhead)
    {
        // Playing live there is no "before the note", so the whole stroke slides
        // later until its first impulses land as the key goes down.
        const auto first = begin + count / 100;
        std::nth_element (begin, first, end, [] (const Tick& a, const Tick& b) { return a.start < b.start; });
        const int shift = first->start;
        for (auto t = begin; t != end; ++t)
            t->start = juce::jmax (0, t->start - shift);
        for (auto& dot : dots)
            dot.ms = juce::jmax (0.0f, dot.ms - (float) (shift * 1000.0 / sr));
    }

    voice->numStreams = numStreams;
    startVoice (*voice, imp, s, count);

    auto& x = voice->shaper;
    x.on = s.expressive;
    if (x.on)
    {
        const float fall = std::pow (juce::jlimit (nearest, farthest, s.distance), 1.2f);
        x.primed = false;
        x.now = x.target = { 1.0f, 1.0f, s.reverb, 0.0f, 0.0f, 0.0f };
        x.cutoff = s.cutoff / fall;
        x.zero = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jlimit (lowestCutoff, highestCutoff, x.cutoff) / (float) sr);
        // A dark note opened wide would blow up, so it may grow by 6 dB at most.
        auto open = s;
        open.cutoff = highestCutoff;
        x.openLog = juce::jmax (0.1f, std::log (highestCutoff / x.cutoff));
        x.openLoss = juce::jmin (0.0f, std::log (2.0f * strokeGain (imp, open, sr) / juce::jmax (1.0e-9f, gain)));
        x.slope.fill (0.0f);
        x.phase = 0;
        x.position = 0.0;
        x.history = {};
        x.filter = {};
        x.clock = 0;
        x.laterStart = x.laterCount = 0;
        stepShaper (x);
        for (size_t i = 0; i < x.line.size(); ++i) // start there instead of sliding there
        {
            x.line[i] += x.slope[i] * (float) expressionStep;
            x.slope[i] = 0.0f;
        }
    }
    return voice->age;
}

void Engine::express (juce::uint32 id, const Expression& e, bool lookAhead)
{
    for (auto& v : voices)
    {
        auto& x = v.shaper;
        if (id == 0 || ! v.active || v.age != id || ! x.on)
            continue;
        const std::array<float, Shaper::numTargets> values {
            e.level, e.direct, e.room, juce::jlimit (-2.0f, 2.0f, e.pan), juce::jlimit (-maxBend, maxBend, e.semitones),
            std::log (juce::jmax (1.0e-4f, e.brightness))
        };
        if (! lookAhead)
        {
            x.target = values;
            return;
        }
        const int size = (int) x.later.size();
        const auto due = x.clock + (juce::int64) (lookAheadSeconds * sr);
        const auto gap = (juce::int64) (lookAheadSeconds * sr) / (size - 2);
        if (x.laterCount > 0)
        {
            auto& last = x.later[(size_t) ((x.laterStart + x.laterCount - 1) % size)];
            if (due - last.due < gap || x.laterCount == size) // finer than anyone can hear
            {
                last.values = values;
                return;
            }
        }
        x.later[(size_t) ((x.laterStart + x.laterCount++) % size)] = { due, values };
        return;
    }
}

void Engine::stepShaper (Shaper& x)
{
    while (x.laterCount > 0 && x.later[(size_t) x.laterStart].due <= x.clock)
    {
        x.target = x.later[(size_t) x.laterStart].values;
        x.laterStart = (x.laterStart + 1) % (int) x.later.size();
        --x.laterCount;
    }
    const float glide = 1.0f - std::exp (-(float) expressionStep / (0.006f * (float) sr));
    for (size_t i = 0; i < x.now.size(); ++i)
        x.now[i] = std::abs (x.target[i] - x.now[i]) < 1.0e-5f ? x.target[i] : x.now[i] + glide * (x.target[i] - x.now[i]);

    const float turn = x.now[Shaper::pan] * juce::MathConstants<float>::pi * 0.25f;
    const float level = x.now[Shaper::level] * std::exp (x.openLoss * juce::jlimit (0.0f, 1.0f, x.now[Shaper::brightness] / x.openLog));
    const float direct = level * x.now[Shaper::direct];
    const float hz = juce::jlimit (lowestCutoff * 0.25f, highestCutoff, x.cutoff * std::exp (x.now[Shaper::brightness]));
    const std::array<float, Shaper::numLines> next {
        direct * std::cos (turn), direct * std::sin (turn), level * x.now[Shaper::room],
        std::pow (2.0f, x.now[Shaper::semitones] / 12.0f),
        1.0f - std::exp (-juce::MathConstants<float>::twoPi * hz / (float) sr)
    };
    for (size_t i = 0; i < next.size(); ++i)
        x.slope[i] = (next[i] - x.line[i]) / (float) expressionStep;
}

void Engine::startVoice (Voice& v, const Impulse& imp, const StrokeSettings& s, int count)
{
    // Streams start their blocks at staggered moments, so the work is spread out.
    auto offsetOf = [&] (int stream) { return stream * blockSize / v.numStreams; };
    const int limit = blockSize * maxTrainParts - 1;
    for (int i = 0; i < count; ++i)
        v.ticks[(size_t) i].start = juce::jmin (limit, v.ticks[(size_t) i].start + offsetOf (v.ticks[(size_t) i].stream));
    std::sort (v.ticks.begin(), v.ticks.begin() + count, [] (const Tick& a, const Tick& b) {
        return a.stream != b.stream ? a.stream < b.stream : a.start < b.start;
    });

    const double baseStep = std::pow (2.0, s.semitones / 12.0) * imp.sampleRate / sr;
    const int lengthLimit = juce::jlimit (8, blockSize * maxImpulseParts, (int) (s.lengthMs * 0.001 * sr));
    int tick = 0;
    for (int n = 0; n < v.numStreams; ++n)
    {
        auto& st = v.streams[(size_t) n];
        st.active = true;
        st.step = baseStep * (v.numStreams > 1 ? std::pow (2.0, gaussian (random) * s.scatter / 12.0) : 1.0);
        const int whole = juce::jmax (1, (int) juce::jmin (1.0e9, imp.length / st.step));
        st.length = juce::jmin (whole, lengthLimit);
        st.fade = whole > lengthLimit ? st.length / 2 : 0;
        st.numImpulseParts = (st.length + blockSize - 1) / blockSize;
        st.nextTick = tick;
        while (tick < count && v.ticks[(size_t) tick].stream == n)
            ++tick;
        st.endTick = tick;
        st.block = 0;
        st.lastTrainPart = -1;
        for (int b = 0; b < numBuses; ++b)
        {
            std::fill (st.tail[b].begin(), st.tail[b].end(), 0.0f);
            std::fill (st.carry[b].begin(), st.carry[b].end(), 0.0f);
        }
        nextBlock (v, st, imp);
        st.read = offsetOf (n);
    }
    v.gain = 1.0f;
    v.gainStep = 0.0f;
    v.age = ++ageCounter;
    v.active = true;
}

// Works out the stream's next `blockSize` samples: partitioned convolution, overlap-add.
void Engine::nextBlock (Voice& v, Stream& st, const Impulse& imp)
{
    const int m = st.block++;
    st.read = 0;

    if (m < st.numImpulseParts)
    {
        // The next stretch of the impulse, at this stream's pitch.
        std::fill (work.begin(), work.end(), 0.0f);
        const int start = m * blockSize, end = juce::jmin (st.length, start + blockSize);
        for (int i = start; i < end; ++i)
        {
            const double pos = i * st.step;
            const int k = (int) pos;
            if (k >= imp.length)
                break;
            const float t = (float) (pos - k);
            const float y0 = k > 0 ? imp.data[(size_t) k - 1] : 0.0f, y1 = imp.data[(size_t) k], y2 = imp.data[(size_t) k + 1],
                        y3 = k + 2 <= imp.length + 1 ? imp.data[(size_t) k + 2] : 0.0f;
            const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            const float fade = st.fade > 0 && i > st.length - st.fade ? (float) (st.length - i) / (float) st.fade : 1.0f;
            work[(size_t) (i - start)] = (((c3 * t + c2) * t + c1) * t + y1) * fade;
        }
        fft->performRealOnlyForwardTransform (work.data(), true);
        const int p = takePart();
        st.impulse[(size_t) m] = p;
        if (p >= 0)
            storePart (p);
    }

    // The next stretch of the train.
    bool landed = false;
    const int blockEnd = (m + 1) * blockSize;
    for (; st.nextTick < st.endTick && v.ticks[(size_t) st.nextTick].start < blockEnd; ++st.nextTick)
    {
        const auto& t = v.ticks[(size_t) st.nextTick];
        const auto& shape = tickShape[t.filter];
        const int at = t.start - m * blockSize;
        const int ear[numBuses] { t.earL, t.earR, 0 };
        for (int b = 0; b < numBuses; ++b)
            juce::FloatVectorOperations::addWithMultiply (st.carry[b].data() + at + ear[b], shape.data(), t.level[b], (int) shape.size());
        landed = true;
    }
    if (m < maxTrainParts)
    {
        const bool any = landed || std::any_of (std::begin (st.carry), std::end (st.carry), [this] (const auto& c) {
            const auto r = juce::FloatVectorOperations::findMinAndMax (c.data(), blockSize);
            return r.getStart() < 0.0f || r.getEnd() > 0.0f;
        });
        for (int b = 0; b < numBuses; ++b)
        {
            auto& index = st.train[(size_t) b][(size_t) m];
            index = any ? takePart() : -1;
            if (index >= 0)
            {
                std::copy_n (st.carry[b].begin(), blockSize, work.begin());
                std::fill (work.begin() + blockSize, work.end(), 0.0f);
                fft->performRealOnlyForwardTransform (work.data(), true);
                storePart (index);
            }
            auto& c = st.carry[b];
            std::copy (c.begin() + blockSize, c.end(), c.begin());
            std::fill (c.end() - blockSize, c.end(), 0.0f);
        }
        if (any)
            st.lastTrainPart = m; // silent parts before it are marked -1
    }

    for (int b = 0; b < numBuses; ++b)
    {
        std::fill (work.begin(), work.end(), 0.0f);
        std::fill (product.begin(), product.end(), 0.0f);
        bool any = false;
        for (int p = juce::jmax (0, m - st.lastTrainPart); p < juce::jmin (m + 1, st.numImpulseParts); ++p)
        {
            const int x = st.train[(size_t) b][(size_t) (m - p)], h = st.impulse[(size_t) p];
            if (x < 0 || h < 0)
                continue;
            any = true;
            addProduct (product.data(), part (x), part (h), partSize / 2);
        }
        if (any)
        {
            for (int i = 0; i < partSize / 2; ++i)
            {
                work[(size_t) i * 2] = product[(size_t) i];
                work[(size_t) i * 2 + 1] = product[(size_t) (i + partSize / 2)];
            }
            fft->performRealOnlyInverseTransform (work.data());
        }
        for (int i = 0; i < blockSize; ++i)
        {
            st.out[b][(size_t) i] = work[(size_t) i] + st.tail[b][(size_t) i];
            st.tail[b][(size_t) i] = work[(size_t) (i + blockSize)];
        }
    }
}

// A small room: eight delay lines feeding each other, losing highs each time round.
void Engine::renderRoom (const float* in, float* outL, float* outR, int n, float seconds)
{
    float feedback[8];
    for (size_t j = 0; j < 8; ++j)
        feedback[j] = std::pow (10.0f, -3.0f * (float) lines[j].size() / (float) sr / juce::jmax (0.05f, seconds));
    for (int i = 0; i < n; ++i)
    {
        float y[8], sum = 0.0f, side[2] { 0.0f, 0.0f };
        for (size_t j = 0; j < 8; ++j)
        {
            lineLp[j] += roomDamp * (lines[j][(size_t) linePos[j]] - lineLp[j]);
            y[j] = lineLp[j] * feedback[j];
            sum += y[j];
            side[j & 1] += (j & 2) != 0 ? -lineLp[j] : lineLp[j];
        }
        for (size_t j = 0; j < 8; ++j)
        {
            lines[j][(size_t) linePos[j]] = y[j] - sum * 0.25f + in[i];
            if (++linePos[j] >= (int) lines[j].size())
                linePos[j] = 0;
        }
        outL[i] += side[0];
        outR[i] += side[1];
    }
}

bool Engine::pull (Voice& v, const Impulse& imp, float* const* dest, int n)
{
    for (int b = 0; b < numBuses; ++b)
        juce::FloatVectorOperations::clear (dest[b], n);
    bool playing = false;
    for (int k = 0; k < v.numStreams; ++k)
    {
        auto& st = v.streams[(size_t) k];
        if (! st.active)
            continue;
        for (int i = 0; i < n;)
        {
            if (st.read == blockSize)
            {
                // Over once every tick has rung out, one block after the last overlap.
                if (st.nextTick >= st.endTick && st.block > st.lastTrainPart + st.numImpulseParts)
                {
                    st.active = false;
                    break;
                }
                nextBlock (v, st, imp);
            }
            const int run = juce::jmin (n - i, blockSize - st.read);
            for (int b = 0; b < numBuses; ++b)
                juce::FloatVectorOperations::add (dest[b] + i, st.out[b].data() + st.read, run);
            st.read += run;
            i += run;
        }
        playing = playing || st.active;
    }
    return playing;
}

// Bends, filters, levels and turns the note on its way out. Bending can read
// ahead without latency, because the rest of the note is already decided.
bool Engine::pullShaped (Voice& v, const Impulse& imp, float* const* dest, int n)
{
    auto& x = v.shaper;
    float source[numBuses][maxPull];
    bool playing = true;
    if (! x.primed)
    {
        float* to[numBuses];
        for (int b = 0; b < numBuses; ++b)
            to[b] = x.history[(size_t) b].data() + 1;
        playing = pull (v, imp, to, 3);
        x.primed = true;
    }

    for (int done = 0; done < n;)
    {
        if (x.phase == 0)
            stepShaper (x);
        const int run = juce::jmin (n - done, expressionStep - x.phase);

        // Where each output sample falls in the source.
        int index[expressionStep];
        float between[expressionStep];
        float ratio = x.line[Shaper::ratio];
        double position = x.position;
        for (int i = 0; i < run; ++i)
        {
            index[i] = (int) position;
            between[i] = (float) (position - index[i]);
            position += ratio;
            ratio += x.slope[Shaper::ratio];
        }
        const int need = juce::jmin (maxPull - 4, (int) position);
        x.position = position - need;
        float* to[numBuses];
        for (int b = 0; b < numBuses; ++b)
        {
            std::copy_n (x.history[(size_t) b].begin(), 4, source[b]);
            to[b] = source[b] + 4;
        }
        if (need > 0)
            playing = pull (v, imp, to, need);

        for (int b = 0; b < numBuses; ++b)
        {
            std::copy_n (source[b] + need, 4, x.history[(size_t) b].begin());
            auto& f = x.filter[(size_t) b];
            float pole = x.line[Shaper::pole];
            for (int i = 0; i < run; ++i)
            {
                const float* y = source[b] + index[i];
                const float t = between[i];
                const float c1 = 0.5f * (y[2] - y[0]), c2 = y[0] - 2.5f * y[1] + 2.0f * y[2] - 0.5f * y[3],
                            c3 = 0.5f * (y[3] - y[0]) + 1.5f * (y[1] - y[2]);
                float s = ((c3 * t + c2) * t + c1) * t + y[1];
                // Swaps each of the two low-passes the ticks went through for one at the new frequency.
                pole += x.slope[Shaper::pole];
                const float gain = pole / x.zero;
                for (size_t k = 0; k < 4; k += 2)
                {
                    const float out = gain * (s - (1.0f - x.zero) * f[k]) + (1.0f - pole) * f[k + 1];
                    f[k] = s;
                    f[k + 1] = out;
                    s = out;
                }
                dest[b][done + i] = s;
            }
        }

        float keep = x.line[Shaper::leftToLeft], cross = x.line[Shaper::rightToLeft], room = x.line[Shaper::roomGain];
        for (int i = done; i < done + run; ++i)
        {
            keep += x.slope[Shaper::leftToLeft];
            cross += x.slope[Shaper::rightToLeft];
            room += x.slope[Shaper::roomGain];
            const float l = dest[busL][i], r = dest[busR][i];
            dest[busL][i] = l * keep - r * cross;
            dest[busR][i] = l * cross + r * keep;
            dest[busRoom][i] *= room;
        }
        for (size_t i = 0; i < x.line.size(); ++i)
            x.line[i] += x.slope[i] * (float) run;
        x.phase = (x.phase + run) % expressionStep;
        x.clock += run;
        done += run;
    }
    return playing;
}

void Engine::render (const Impulse* imp, float* outL, float* outR, int numSamples, float roomSeconds)
{
    while (numSamples > 0)
    {
        const int n = juce::jmin (numSamples, chunk);
        float room[chunk] {};
        juce::FloatVectorOperations::clear (outL, n);
        juce::FloatVectorOperations::clear (outR, n);
        float* dest[numBuses] { outL, outR, room };

        for (auto& v : voices)
        {
            if (! v.active || imp == nullptr)
                continue;
            float note[numBuses][chunk];
            float* to[numBuses] { note[busL], note[busR], note[busRoom] };
            const bool playing = v.shaper.on ? pullShaped (v, *imp, to, n) : pull (v, *imp, to, n);
            for (int b = 0; b < numBuses; ++b)
            {
                if (v.gainStep < 0.0f)
                    for (int i = 0; i < n; ++i)
                        dest[b][i] += note[b][i] * juce::jmax (0.0f, v.gain + v.gainStep * (float) i);
                else
                    juce::FloatVectorOperations::add (dest[b], note[b], n);
            }
            v.gain += v.gainStep * (float) n;
            if (! playing || v.gain <= 0.0f)
                endVoice (v);
        }

        renderRoom (room, outL, outR, n, roomSeconds);

        float* out[2] { outL, outR };
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float x = out[c][i];
                dcY[c] = dcCoeff * (dcY[c] + x - dcX[c]);
                dcX[c] = x;
                out[c][i] = dcY[c];
            }
        outL += n;
        outR += n;
        numSamples -= n;
    }
}
