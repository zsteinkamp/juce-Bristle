#include "../Source/PluginEditor.h"

#include <iostream>
#include <pffft.h>

// BristleTests                    every check
// BristleTests Timing             one section, so they can run side by side
// BristleTests Export <folder>    a WAV of each impulse and ui.png
namespace
{
constexpr double sr = 48000.0;
int failures = 0;

void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
    failures += ! ok;
}

void set (BristleProcessor& p, const juce::String& id, float value)
{
    auto* param = p.apvts.getParameter (id);
    jassert (param != nullptr);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

struct Event
{
    double seconds;
    juce::MidiMessage message;
};

juce::AudioBuffer<float> render (BristleProcessor& p, const std::vector<Event>& events, double seconds, int block = 512)
{
    juce::AudioBuffer<float> out (2, (int) (seconds * sr));
    for (int pos = 0; pos < out.getNumSamples(); pos += block)
    {
        const int n = juce::jmin (block, out.getNumSamples() - pos);
        juce::MidiBuffer midi;
        for (auto& e : events)
            if (const int at = (int) (e.seconds * sr) - pos; at >= 0 && at < n)
                midi.addEvent (e.message, at);
        juce::AudioBuffer<float> slice (out.getArrayOfWritePointers(), 2, pos, n);
        p.processBlock (slice, midi);
    }
    return out;
}

juce::AudioBuffer<float> hit (BristleProcessor& p, int note = 60, float velocity = 1.0f, double seconds = 1.0, int block = 512)
{
    p.prepareToPlay (sr, 512);
    p.getEngineForTests().random.setSeed (7);
    return render (p, { { 0.05, juce::MidiMessage::noteOn (1, note, velocity) } }, seconds, block);
}

double energy (const juce::AudioBuffer<float>& b, int ch, double from = 0.0, double to = 1.0e9)
{
    double e = 0.0;
    for (int i = juce::jmax (0, (int) (from * sr)); i < juce::jmin (b.getNumSamples(), (int) juce::jmin (1.0e9, to * sr)); ++i)
        e += (double) b.getSample (ch, i) * b.getSample (ch, i);
    return e;
}

double db (double e) { return 10.0 * std::log10 (e + 1.0e-20); }

// Zero crossings per second: a rough brightness/pitch reading.
double crossings (const juce::AudioBuffer<float>& b)
{
    int n = 0;
    for (int i = 1; i < b.getNumSamples(); ++i)
        n += (b.getSample (0, i) > 0.0f) != (b.getSample (0, i - 1) > 0.0f);
    return n;
}

void dryDefaults (BristleProcessor& p)
{
    set (p, "reverb", 0);
}

void writeWav (const juce::File& f, const juce::AudioBuffer<float>& b)
{
    f.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), sr, 2, 24, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String only (argc > 1 ? argv[1] : "");
    auto section = [&] (const char* name, const char* about, bool byDefault = true) {
        const bool wanted = only.isEmpty() ? byDefault : only == name;
        if (wanted)
            std::cout << name << about << std::endl;
        return wanted;
    };

    if (section ("Impulses", ""))
    {
    for (int i = 0; i < (int) factoryImpulses().size(); ++i)
    {
        const auto imp = loadFactoryImpulse (i);
        double inBands = 0.0, total = 0.0;
        if (imp != nullptr)
        {
            for (float e : imp->bandEnergy)
                inBands += e;
            for (float v : imp->data)
                total += (double) v * v;
        }
        check (imp != nullptr && imp->length > 100 && std::abs (inBands / total - 1.0) < 0.05, factoryImpulses()[(size_t) i].name);
    }

    }
    if (section ("Level", ": every impulse, sparse to dense, tight to loose"))
    {
    for (int i = 0; i < (int) factoryImpulses().size(); ++i)
    {
        juce::String line = juce::String (factoryImpulses()[(size_t) i].name).paddedRight (' ', 15);
        double lo = 1.0e9, hi = -1.0e9, peak = 0.0;
        for (float count : { 1.0f, 100.0f, 1500.0f, 6000.0f })
            for (float spread : { 2.0f, 14.0f, 100.0f })
            {
                BristleProcessor p;
                p.loadFactory (i);
                dryDefaults (p);
                set (p, "count", count);
                set (p, "spread", spread);
                const auto out = hit (p, 60, 1.0f, 2.0);
                const double level = db (energy (out, 0) + energy (out, 1));
                if (count > 1.0f) // one short sound can only be so loud
                    lo = juce::jmin (lo, level);
                hi = juce::jmax (hi, level);
                peak = juce::jmax (peak, (double) out.getMagnitude (0, out.getNumSamples()));
            }
        std::cout << "        " << line << " " << juce::String (lo, 1) << " to " << juce::String (hi, 1) << " dB, peak " << juce::String (peak, 2) << "\n";
        check (hi - lo < 14.0 && lo > 5.0 && peak < 1.0, line + "stays in range");
    }

    }
    if (section ("Timing", ""))
    {
    {
        BristleProcessor p;
        dryDefaults (p);
        set (p, "depth", 0);
        auto spreadOf = [&] (float skew, bool ahead) {
            set (p, "skew", skew);
            set (p, "early", 0);
            set (p, "lookahead", ahead ? 1.0f : 0.0f);
            hit (p);
            BristleProcessor::Stroke s;
            p.copyStroke (s);
            std::vector<float> ms;
            for (auto& d : s.dots)
                ms.push_back (d.ms);
            std::sort (ms.begin(), ms.end());
            return ms;
        };
        auto at = [] (const std::vector<float>& v, double q) { return v[(size_t) (q * (double) (v.size() - 1))]; };
        const auto even = spreadOf (0, true), early = spreadOf (-5, true), late = spreadOf (5, true), live = spreadOf (-5, false);
        std::cout << "        5/50/95%: even " << at (even, .05) << " " << at (even, .5) << " " << at (even, .95) << " | skewed " << at (early, .05)
                  << " " << at (early, .5) << " " << at (early, .95) << "\n";
        check (std::abs (at (even, .5)) < 2.0f, "no skew is centered on the note");
        check (at (early, .95) > -2.0f * at (early, .05), "skew left has a sharp front and a long tail");
        check (at (late, .05) < -2.0f * at (late, .95), "skew right builds up instead");
        check (at (live, 0) >= 0.0f && at (live, .02) < 2.0f, "live: starts right at the note");
    }
    {
        BristleProcessor p;
        dryDefaults (p);
        set (p, "count", 1);
        set (p, "early", 0);
        set (p, "depth", 0);
        set (p, "width", 0);
        for (int ahead = 0; ahead < 2; ++ahead)
        {
            set (p, "lookahead", (float) ahead);
            const auto out = hit (p);
            int peakAt = 0;
            for (int i = 0; i < out.getNumSamples(); ++i)
                if (std::abs (out.getSample (0, i)) > std::abs (out.getSample (0, peakAt)))
                    peakAt = i;
            const int expected = (int) (0.05 * sr) + (ahead ? p.getLatencySamples() : 0);
            check (std::abs (peakAt - expected) <= 6, juce::String (ahead ? "look-ahead" : "live") + ": a single impulse lands on the note (off by " + juce::String (peakAt - expected) + " samples)");
        }
        check (p.getLatencySamples() == 4800, "look-ahead reports 100 ms to the host");
    }

    }
    if (section ("Space", ""))
    {
    {
        BristleProcessor p;
        dryDefaults (p);
        set (p, "width", 10);
        set (p, "pan", -80);
        const auto left = hit (p);
        check (db (energy (left, 0)) > db (energy (left, 1)) + 6, "pan left is louder on the left");
        // How many impulses are hard left, hard right, and in between.
        auto sides = [&] (float width, float pan) {
            set (p, "width", width);
            set (p, "pan", pan);
            hit (p);
            BristleProcessor::Stroke s;
            p.copyStroke (s);
            std::array<double, 3> n {};
            for (auto& d : s.dots)
                n[d.pan <= -1.0f ? 0 : d.pan >= 1.0f ? 1 : 2] += 100.0 / (double) s.dots.size();
            return n;
        };
        const auto wide = sides (100, 0), wider = sides (150, 0), widest = sides (200, 0), leaning = sides (200, 50);
        std::cout << "        % between the sides: " << wide[2] << " at 100, " << wider[2] << " at 150, " << widest[2] << " at 200\n";
        check (widest[2] == 0.0 && std::abs (widest[0] - 50.0) < 8.0, "width 200% puts every impulse hard left or right, evenly");
        check (wide[2] > wider[2] + 10 && wider[2] > 10, "...and gets there gradually");
        check (leaning[2] == 0.0 && leaning[1] > 60.0, "...with Pan leaning the odds (" + juce::String (leaning[1], 0) + "% right)");
        set (p, "width", 10);
        set (p, "pan", 0);
        const auto near = hit (p);
        set (p, "distance", 5);
        const auto far = hit (p);
        check (energy (far, 0) < energy (near, 0) * 0.2, "far is quieter");
        check (crossings (far) < crossings (near) * 0.9, "far is duller");
        set (p, "reverb", 60);
        set (p, "distance", 1);
        const auto wet = hit (p);
        check (energy (wet, 0, 0.4) > energy (near, 0, 0.4) * 100, "reverb rings on");
    }

    }
    if (section ("Notes", ""))
    {
    {
        BristleProcessor p;
        dryDefaults (p);
        p.loadFactory (13); // Kalimba
        set (p, "count", 1);
        const auto lowNote = hit (p, 60, 1.0f, 0.2), highNote = hit (p, 72, 1.0f, 0.2);
        const double ratio = crossings (highNote) / crossings (lowNote);
        check (ratio > 1.7 && ratio < 2.3, "an octave up doubles the pitch (" + juce::String (ratio, 2) + "x)");
        set (p, "keytrack", 0);
        check (std::abs (crossings (hit (p, 72, 1.0f, 0.2)) / crossings (hit (p, 60, 1.0f, 0.2)) - 1.0) < 0.05, "key track off keeps the pitch");
    }
    {
        BristleProcessor p;
        dryDefaults (p);
        set (p, "keytrack", 0);
        set (p, "width", 10);
        set (p, "mod1source", msKey);
        set (p, "mod1target", kPan);
        set (p, "mod1amount", 50);
        const auto low = hit (p, 36), high = hit (p, 84);
        check (energy (low, 0) > 4 * energy (low, 1) && energy (high, 1) > 4 * energy (high, 0), "Key modulates pan");

        set (p, "mod1source", msModKeys);
        set (p, "mod1amount", -50);
        set (p, "modkeys", 48);
        p.prepareToPlay (sr, 512);
        const auto silent = render (p, { { 0.05, juce::MidiMessage::noteOn (1, 47, 1.0f) } }, 0.5);
        check (silent.getMagnitude (0, silent.getNumSamples()) < 1.0e-4f, "mod keys make no sound");
        const auto after = render (p, { { 0.05, juce::MidiMessage::noteOn (1, 60, 1.0f) } }, 0.5);
        check (energy (after, 0) > 4 * energy (after, 1), "...but steer the next note");
    }

    }
    if (section ("Expression", ": MPE and the rest of the hand"))
    {
    using M = juce::MidiMessage;
    auto bend = [] (int ch, float semitones, float range) { return M::pitchWheel (ch, juce::jlimit (0, 16383, 8192 + juce::roundToInt (semitones / range * 8192.0f))); };
    auto slice = [] (const juce::AudioBuffer<float>& b, double from, double to) {
        juce::AudioBuffer<float> part (2, (int) ((to - from) * sr));
        for (int c = 0; c < 2; ++c)
            part.copyFrom (c, 0, b, c, (int) (from * sr), part.getNumSamples());
        return part;
    };
    auto play = [] (BristleProcessor& p, const std::vector<Event>& e, double seconds = 1.2, int block = 512) {
        p.prepareToPlay (sr, 512);
        p.getEngineForTests().random.setSeed (7);
        return render (p, e, seconds, block);
    };
    auto fresh = [] (BristleProcessor& p) { // one long hand bell, nothing modulating
        p.loadFactory (14);
        dryDefaults (p);
        set (p, "count", 1);
        set (p, "width", 0);
        set (p, "depth", 0);
        set (p, "mod5source", msOff);
        set (p, "mod6source", msOff);
    };
    // Pitch by autocorrelation around where it's expected: the bend from `a` to `b`, in semitones.
    auto pitchOf = [] (const juce::AudioBuffer<float>& b, double lowHz, double highHz) {
        double best = -1.0e9, hz = 0.0;
        for (int lag = (int) (sr / highHz); lag <= (int) (sr / lowHz); ++lag)
        {
            double sum = 0.0;
            for (int i = 0; i + lag < b.getNumSamples(); ++i)
                sum += (double) b.getSample (0, i) * b.getSample (0, i + lag);
            sum /= b.getNumSamples() - lag;
            if (sum > best)
            {
                best = sum;
                hz = sr / lag;
            }
        }
        return hz;
    };
    {
        // A sine makes pitch easy to read.
        std::vector<float> sine (132300);
        for (size_t i = 0; i < sine.size(); ++i)
            sine[i] = 0.5f * std::sin ((float) i * juce::MathConstants<float>::twoPi * 300.0f / 44100.0f);
        const auto tone = Impulse::make (sine, 44100.0, "Sine", -1);
        BristleProcessor p;
        fresh (p);
        p.setImpulse (tone);
        const auto out = play (p, { { 0.05, M::noteOn (2, 60, 1.0f) }, { 0.05, M::noteOn (3, 72, 1.0f) }, { 0.4, bend (2, 7, 48) } });
        juce::ignoreUnused (out);
        auto one = [&] (int ch, std::vector<Event> extra) {
            extra.insert (extra.begin(), { 0.05, M::noteOn (ch, 60, 1.0f) });
            return play (p, extra);
        };
        auto semis = [&] (const juce::AudioBuffer<float>& b, double from, double to) { return 12.0 * std::log2 (pitchOf (slice (b, from, to), 250, 500) / 300.0); };
        const auto glided = one (2, { { 0.4, bend (2, 7, 48) } });
        check (std::abs (semis (glided, 0.1, 0.39)) < 0.2 && std::abs (semis (glided, 0.5, 0.9) - 7.0) < 0.2, "a finger bends its sounding note by 7 semitones (" + juce::String (semis (glided, 0.5, 0.9), 2) + ")");
        check (std::abs (semis (one (2, { { 0.4, bend (3, 7, 48) } }), 0.5, 0.9)) < 0.2, "...but not a note under another finger");
        check (std::abs (semis (one (2, { { 0.3, M::noteOff (2, 60) }, { 0.4, bend (2, 7, 48) } }), 0.5, 0.9)) < 0.2, "...nor one it has let go of");
        check (std::abs (semis (one (2, { { 0.02, bend (2, 7, 48) } }), 0.1, 0.9) - 7.0) < 0.2, "a note can start bent");
        check (std::abs (semis (one (1, { { 0.4, bend (1, 2, 2) } }), 0.5, 0.9) - 2.0) < 0.2, "the wheel bends every note by Bend Range");
        set (p, "gliderange", 0);
        check (std::abs (semis (one (2, { { 0.4, bend (2, 7, 48) } }), 0.5, 0.9)) < 0.2, "Glide Range 0 keeps the pitch");
        set (p, "gliderange", 48);
        // Every sample of the sine should follow the one before: no clicks while bending.
        const auto swept = one (2, { { 0.2, bend (2, 12, 48) }, { 0.3, bend (2, -12, 48) }, { 0.45, bend (2, 3, 48) } });
        float jump = 0.0f, top = 0.0f;
        for (int i = (int) (0.1 * sr); i < (int) (0.9 * sr); ++i)
        {
            jump = juce::jmax (jump, std::abs (swept.getSample (0, i + 1) - 2 * swept.getSample (0, i) + swept.getSample (0, i - 1)));
            top = juce::jmax (top, std::abs (swept.getSample (0, i)));
        }
        check (jump < top * 0.02f, "bending doesn't click");
        set (p, "lookahead", 1);
        const auto late = one (2, { { 0.4, bend (2, 7, 48) } });
        check (std::abs (semis (late, 0.2, 0.49)) < 0.2 && std::abs (semis (late, 0.55, 0.95) - 7.0) < 0.2, "with look-ahead, the bend waits for the sound");
    }
    {
        BristleProcessor p;
        fresh (p);
        auto change = [&] (int source, int target, float amount, const M& message) {
            set (p, "mod1source", (float) source);
            set (p, "mod1target", (float) target);
            set (p, "mod1amount", amount);
            const auto still = play (p, { { 0.05, M::noteOn (2, 60, 0.5f) } });
            const auto moved = play (p, { { 0.05, M::noteOn (2, 60, 0.5f) }, { 0.3, message } });
            struct Result { double before, left, right, bright; };
            return Result { db (energy (moved, 0, 0, 0.3)) - db (energy (still, 0, 0, 0.3)),
                            db (energy (moved, 0, 0.35)) - db (energy (still, 0, 0.35)), db (energy (moved, 1, 0.35)) - db (energy (still, 1, 0.35)),
                            crossings (slice (moved, 0.35, 0.8)) / crossings (slice (still, 0.35, 0.8)) };
        };
        const auto press = M::channelPressureChange (2, 127), up = M::controllerEvent (2, 74, 127), down = M::controllerEvent (2, 74, 0);
        auto r = change (msPressure, kLevel, 20, press);
        check (std::abs (r.before) < 0.1 && std::abs (r.left - 9.6) < 1.0, "Pressure swells a sounding note (" + juce::String (r.left, 1) + " dB)");
        r = change (msSlide, kPan, 50, up);
        check (r.left < -20 && r.right > 2, "Slide moves it right");
        r = change (msSlide, kCutoff, 60, down);
        check (r.left < -3 && r.bright < 0.98, "Slide down darkens it (" + juce::String (r.left, 1) + " dB)");
        const auto open = change (msSlide, kCutoff, 60, up);
        check (open.left > 0.0 && open.left < 12.0, "Slide up brightens it (" + juce::String (open.left, 1) + " dB)");
        for (float count : { 1.0f, 1500.0f }) // a very dark note, opened wide, against one that started bright
        {
            set (p, "count", count);
            set (p, "cutoff", 200);
            set (p, "mod1amount", 100);
            const auto opened = play (p, { { 0.05, M::noteOn (2, 60, 0.5f) }, { 0.3, up } });
            set (p, "cutoff", 20000);
            const auto bright = play (p, { { 0.05, M::noteOn (2, 60, 0.5f) } });
            const double extra = db (energy (opened, 0, 0.35)) - db (energy (bright, 0, 0.35));
            check (std::abs (extra) < 9.0 && opened.getMagnitude (0, opened.getNumSamples()) < 0.99f, "opening a very dark note ends up like a bright one (" + juce::String (extra, 1) + " dB)");
        }
        set (p, "count", 1);
        set (p, "cutoff", 9000);
        r = change (msSlide, kDistance, 100, up);
        check (r.left < -10, "Slide moves it away (" + juce::String (r.left, 1) + " dB)");
        r = change (msLift, kLevel, -100, M::noteOff (2, 60, 1.0f));
        check (r.left < -20, "Lift damps it");
        r = change (msGlide, kLevel, -100, bend (2, 12, 48));
        check (r.left < -20, "Glide is a source too: an octave is 100%");
        r = change (msPressure, kReverb, 100, press);
        check (std::abs (r.before) < 0.1 && r.right > 0.5, "Pressure can bring in the room");
        r = change (msPressure, kSpread, 100, press);
        check (std::abs (r.left) < 0.1, "Spread is settled when the note starts");
        r = change (msPressure, kLevel, 20, M::aftertouchChange (2, 60, 127));
        check (std::abs (r.left - 9.6) < 1.0, "per-key aftertouch counts as Pressure");
        r = change (msPressure, kLevel, 20, M::aftertouchChange (2, 61, 127));
        check (std::abs (r.left) < 0.1, "...on its own key only");
    }
    {
        BristleProcessor p;
        std::array<float, numKnobs> at {};
        auto shown = [&] (Knob k) {
            p.effectiveKnobs (at);
            return p.apvts.getParameter (knobInfo()[k].id)->convertFrom0to1 (at[k]);
        };
        check (! p.effectiveKnobs (at), "dials show no modulation before a note");
        set (p, "mod1source", msVelocity);
        set (p, "mod1target", kPan);
        set (p, "mod1amount", 50);
        play (p, { { 0.05, M::noteOn (2, 60, 0.5f) }, { 0.2, bend (2, 7, 48) }, { 0.2, M::channelPressureChange (2, 127) } }, 0.4);
        check (std::abs (shown (kPan) - 50.0f) < 1.0f && std::abs (shown (kTune) - 7.0f) < 0.1f && std::abs (shown (kLevel) - 12.0f) < 0.1f,
               "dials show modulation, bends and pressure (" + juce::String (shown (kPan), 1) + ", " + juce::String (shown (kTune), 1) + ", " + juce::String (shown (kLevel), 1) + ")");
        set (p, "pan", -50);
        check (std::abs (shown (kPan)) < 1.0f, "...and follow the knob after the note");
    }
    {
        // Rendering bright and closing down must sound like not doing that.
        BristleProcessor plain, routed;
        for (auto* p : { &plain, &routed })
        {
            dryDefaults (*p);
            set (*p, "mod5source", msOff);
            set (*p, "mod6source", msOff);
            set (*p, "cutoff", 3000);
        }
        set (plain, "bendrange", 0);
        set (routed, "mod6source", msSlide);
        const auto a = hit (plain), b = hit (routed);
        std::cout << "        plain vs routed: " << db (energy (a, 0)) - db (energy (b, 0)) << " dB, crossings x" << crossings (a) / crossings (b) << "\n";
        check (std::abs (db (energy (a, 0)) - db (energy (b, 0))) < 0.5 && std::abs (crossings (a) / crossings (b) - 1.0) < 0.05, "a route that isn't moving doesn't change the sound");
        set (plain, "mod1source", msKey);
        set (plain, "mod1target", kRoom);
        set (plain, "mod1amount", 100);
        set (plain, "reverb", 60);
        const auto shortRoom = hit (plain, 36), longRoom = hit (plain, 84);
        check (energy (longRoom, 0, 0.6) > 10 * energy (shortRoom, 0, 0.6), "Room can be modulated");
    }

    }
    if (section ("Robustness", ""))
    {
    check (isNewerVersion ("2027.1.3", "2026.12.29") && isNewerVersion ("2026.12.30", "2026.12.29") && isNewerVersion ("2026.12.29.1", "2026.12.29"), "a later version is an update");
    check (! isNewerVersion ("2026.12.29", "2026.12.29") && ! isNewerVersion ("2026.9.30", "2026.12.29"), "the same or an earlier one isn't");
    check (! isNewerVersion ("", "2026.12.29") && ! isNewerVersion ("<html>9999</html>", "2026.12.29"), "a broken answer isn't an update");
    { UpdateCheck updates; updates.start(); } // closing the song mid-check must not hang or crash
    check (true, "a check can be abandoned");
    {
        BristleProcessor p;
        const auto a = hit (p, 60, 1.0f, 1.0, 512), b = hit (p, 60, 1.0f, 1.0, 37);
        double diff = 0.0;
        for (int i = 0; i < a.getNumSamples(); ++i)
            diff = juce::jmax (diff, (double) std::abs (a.getSample (0, i) - b.getSample (0, i)));
        check (diff < 1.0e-3, "block size doesn't change the sound");

        juce::Random r (3);
        std::vector<Event> events;
        for (int i = 0; i < 120; ++i)
        {
            const double t = r.nextFloat() * 3.0;
            const int ch = 1 + r.nextInt (16), note = r.nextInt (128);
            events.push_back ({ t, juce::MidiMessage::noteOn (ch, note, 0.2f + 0.8f * r.nextFloat()) });
            events.push_back ({ t + r.nextFloat(), juce::MidiMessage::noteOff (ch, note, r.nextFloat()) });
            for (int k = 0; k < 8; ++k)
            {
                events.push_back ({ t + r.nextFloat(), juce::MidiMessage::pitchWheel (ch, r.nextInt (16384)) });
                events.push_back ({ t + r.nextFloat(), juce::MidiMessage::controllerEvent (ch, 74, r.nextInt (128)) });
                events.push_back ({ t + r.nextFloat(), juce::MidiMessage::channelPressureChange (ch, r.nextInt (128)) });
            }
        }
        bool finite = true;
        for (int i = 0; i < 12; ++i)
        {
            for (auto& k : knobInfo())
                p.apvts.getParameter (k.id)->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, r.nextFloat() * 1.4f - 0.2f));
            set (p, "count", juce::jmin (800.0f, p.apvts.getRawParameterValue ("count")->load()));
            p.loadFactory (r.nextInt ((int) factoryImpulses().size()));
            for (int m = 1; m <= numModSlots; ++m)
                for (auto* part : { "source", "target", "amount" })
                    p.apvts.getParameter ("mod" + juce::String (m) + part)->setValueNotifyingHost (r.nextFloat());
            set (p, "gliderange", (float) r.nextInt (97));
            set (p, "lookahead", (float) (i % 2));
            const auto out = render (p, events, 1.0);
            for (int s = 0; s < out.getNumSamples(); ++s)
                finite = finite && std::isfinite (out.getSample (0, s)) && std::abs (out.getSample (0, s)) <= 1.0f;
        }
        check (finite, "random settings and notes stay finite and within full scale");
    }
    {
        const auto file = juce::File::createTempFile (".wav");
        juce::AudioBuffer<float> b (2, 24000);
        b.clear();
        for (int i = 12000; i < 24000; ++i)
            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, 0.3f * std::sin ((float) i * 0.1f));
        writeWav (file, b);
        BristleProcessor p;
        check (p.loadFile (file), "a dropped WAV loads");
        check (std::abs (p.getImpulse()->length - 12048) < 20, "...with the silence in front trimmed");
        set (p, "spread", 77);
        juce::MemoryBlock state;
        p.getStateInformation (state);
        file.deleteFile();
        BristleProcessor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        bool same = q.getImpulse()->length == p.getImpulse()->length && q.getImpulse()->factoryIndex < 0;
        for (int i = 0; same && i < q.getImpulse()->length; ++i)
            same = std::abs (q.getImpulse()->data[(size_t) i] - p.getImpulse()->data[(size_t) i]) < 1.0e-3f;
        check (same && std::abs (q.apvts.getRawParameterValue ("spread")->load() - 77.0f) < 0.1f, "a saved song keeps the sound even after the file is gone");
        const auto junk = juce::File::createTempFile (".wav");
        junk.replaceWithText ("not audio");
        check (! p.loadFile (junk), "a file that isn't audio is refused");
        junk.deleteFile();
        q.loadFactory (5);
        q.getStateInformation (state);
        p.setStateInformation (state.getData(), (int) state.getSize());
        check (p.getImpulse()->factoryIndex == 5, "built-in impulses are remembered");
    }

    }
    if (section ("Speed", " (share of one core, playing 8 notes a second)"))
    {
    check (pffft_simd_size() == 4, "the FFT uses SIMD");
    struct Load { int impulse, count, spread, scatter; bool moving = false; };
    for (auto [impulse, count, spread, scatter, moving] : { Load { 0, 1500, 14, 0 }, Load { 5, 1500, 14, 0 }, Load { 14, 1500, 14, 0 }, Load { 14, 6000, 14, 0 },
                                                    Load { 14, 6000, 14, 3 }, Load { 14, 6000, 500, 0 }, Load { 14, 6000, 500, 3 },
                                                    Load { 14, 1500, 14, 0, true }, Load { 14, 6000, 500, 3, true } })
    {
        BristleProcessor p;
        p.loadFactory (impulse);
        set (p, "count", (float) count);
        set (p, "spread", (float) spread);
        set (p, "scatter", (float) scatter);
        p.prepareToPlay (sr, 128);
        std::vector<Event> events;
        for (int i = 0; i < 16; ++i)
            events.push_back ({ i / 8.0, juce::MidiMessage::noteOn (moving ? 2 + i % 15 : 1, 60, 0.8f) });
        const double start = juce::Time::getMillisecondCounterHiRes();
        double worst = 0.0;
        for (int i = 0; i < 1125; ++i)
        {
            juce::MidiBuffer midi;
            for (auto& e : events)
                if (const int at = (int) (e.seconds * sr) - i * 128; at >= 0 && at < 128)
                    midi.addEvent (e.message, at);
            for (int ch = 2; moving && ch <= 16; ++ch) // every finger, every buffer
            {
                const float turn = std::sin ((float) i * 0.05f + (float) ch);
                midi.addEvent (juce::MidiMessage::pitchWheel (ch, 8192 + (int) (turn * 2000.0f)), 0);
                midi.addEvent (juce::MidiMessage::controllerEvent (ch, 74, 64 + (int) (turn * 60.0f)), 0);
                midi.addEvent (juce::MidiMessage::channelPressureChange (ch, 64 + (int) (turn * 60.0f)), 0);
            }
            juce::AudioBuffer<float> out (2, 128);
            const double t = juce::Time::getMillisecondCounterHiRes();
            p.processBlock (out, midi);
            worst = juce::jmax (worst, juce::Time::getMillisecondCounterHiRes() - t);
        }
        const double share = (juce::Time::getMillisecondCounterHiRes() - start) / 30.0;
        check (share < 60.0, "keeps up, longest 128-sample buffer took " + juce::String (worst, 2) + " of 2.67 ms");
        std::cout << "        " << juce::String (factoryImpulses()[(size_t) impulse].name).paddedRight (' ', 15) << count << " impulses, " << spread << " ms, scatter " << scatter << ": " << juce::String (share, 1) << "%\n";
    }

    }
    if (section ("Export", ": sounds and a picture of the window", false))
    {
        const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 2 ? argv[2] : "dist/demo");
        dir.createDirectory();
        BristleProcessor p;
        p.loadFactory (13);
        set (p, "mod1source", msKey);
        set (p, "mod1target", kSpread);
        p.prepareToPlay (sr, 512);
        render (p, { { 0.05, juce::MidiMessage::noteOn (2, 67, 0.8f) }, { 0.1, juce::MidiMessage::controllerEvent (2, 74, 20) },
                     { 0.1, juce::MidiMessage::pitchWheel (2, 9500) }, { 0.1, juce::MidiMessage::channelPressureChange (2, 90) } }, 0.4);
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
        const auto png = dir.getChildFile ("ui.png");
        png.deleteFile();
        juce::FileOutputStream stream (png);
        juce::PNGImageFormat().writeImageToStream (image, stream);
        for (auto* version : { BR_VERSION, "2020.1.1" }) // needs the network; prints, doesn't judge
        {
            UpdateCheck updates (version);
            AboutPanel about (updates);
            about.setBounds (editor->getLocalBounds());
            about.open();
            for (int i = 0; i < 50 && updates.getStatus() == UpdateCheck::Status::checking; ++i)
                juce::Thread::sleep (100);
            about.refresh();
            std::cout << "  " << version << ": status " << (int) updates.getStatus() << ", latest " << updates.getLatest() << std::endl;
            const auto file = dir.getChildFile ("about-" + juce::String (version) + ".png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (about.createComponentSnapshot (about.getLocalBounds(), true, 2.0f), out);
        }
        for (int i = 0; i < (int) factoryImpulses().size(); ++i)
        {
            p.loadFactory (i);
            writeWav (dir.getChildFile (juce::String (factoryImpulses()[(size_t) i].name) + ".wav"), hit (p, 60, 0.8f, 2.0));
        }
    }

    std::cout << (failures == 0 ? "All passed\n" : juce::String (failures) + " FAILED\n");
    return failures == 0 ? 0 : 1;
}
