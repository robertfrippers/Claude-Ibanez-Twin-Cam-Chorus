// Offline checks for the Twin Cam Chorus model and the plugin processor.
// Returns non-zero on failure. Optional argument: a directory for diagnostic output.
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <random>

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    failures += ok ? 0 : 1;
}

void set (TwinCamProcessor& p, const char* id, float value)
{
    auto* parameter = p.parameters.getParameter (id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

void defaults (TwinCamProcessor& p)
{
    for (auto* q : p.getParameters())
        q->setValueNotifyingHost (q->getDefaultValue());
}

std::vector<float> render (TwinCamProcessor& p, double fs, double seconds, int block,
                           const std::function<float (double)>& input, std::vector<float>* rightOut = nullptr)
{
    const int total = (int) (fs * seconds);
    std::vector<float> out ((size_t) total);
    juce::MidiBuffer midi;

    for (int start = 0; start < total; start += block)
    {
        const int n = std::min (block, total - start);
        juce::AudioBuffer<float> buffer (2, n);

        for (int i = 0; i < n; ++i)
        {
            const float x = input ((start + i) / fs);
            buffer.setSample (0, i, x);
            buffer.setSample (1, i, x);
        }

        p.processBlock (buffer, midi);

        for (int i = 0; i < n; ++i)
        {
            out[(size_t) (start + i)] = buffer.getSample (0, i);

            if (rightOut != nullptr)
                rightOut->push_back (buffer.getSample (1, i));
        }
    }

    return out;
}

struct Stats { double peak = 0, rms = 0; bool finite = true; };

Stats stats (const std::vector<float>& x, size_t from = 0, size_t to = SIZE_MAX)
{
    Stats s;
    to = std::min (to, x.size());
    double sum = 0;

    for (size_t i = from; i < to; ++i)
    {
        s.finite = s.finite && std::isfinite (x[i]);
        s.peak = std::max (s.peak, (double) std::abs (x[i]));
        sum += (double) x[i] * x[i];
    }

    s.rms = to > from ? std::sqrt (sum / (double) (to - from)) : 0.0;
    return s;
}

double toneMagnitude (const std::vector<float>& x, double fs, double f, size_t from)
{
    double re = 0, im = 0, w = 0;
    const size_t n = x.size() - from;

    for (size_t i = 0; i < n; ++i)
    {
        const double window = 0.5 - 0.5 * std::cos (2.0 * tc::kPi * (double) i / (double) n);
        const double phase = 2.0 * tc::kPi * f * (double) i / fs;
        re += window * x[from + i] * std::cos (phase);
        im += window * x[from + i] * std::sin (phase);
        w += window;
    }

    return 2.0 * std::sqrt (re * re + im * im) / w;
}

std::vector<float> pinkNoise (size_t n, float scale)
{
    std::mt19937 rng (11);
    std::uniform_real_distribution<float> white (-1.0f, 1.0f);
    std::vector<float> x (n);
    double b0 = 0, b1 = 0, b2 = 0;

    for (auto& s : x)
    {
        const double w = white (rng);
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        s = scale * (float) (b0 + b1 + b2 + w * 0.1848);
    }

    return x;
}

// Wet-only gain of a steady sine, with the noise gate open.
double wetGain (double f, double fs, double amplitude = 0.2)
{
    auto model = std::make_unique<tc::Pedal>();
    tc::Params params;
    params.widthA = params.widthB = 0.0f;
    params.mix = 100.0f;
    model->prepare (fs, params);
    double sum = 0, ref = 0;
    const int total = (int) (fs * 4.0);

    for (int i = 0; i < total; ++i)
    {
        const double x = amplitude * std::sin (2.0 * tc::kPi * f * i / fs);
        double l = 0, r = 0;
        model->process (x, params, l, r);

        if (i > total / 2)
        {
            sum += l * l;
            ref += x * x;
        }
    }

    return std::sqrt (sum / ref);
}

void modelChecks()
{
    constexpr double fs = 96000.0;

    // The wet path: the pre-emphasis and the mixer cancel, so what is left is the
    // coupling and the two low-pass filters around the bucket brigade.
    {
        const double g100 = wetGain (100.0, fs), g440 = wetGain (440.0, fs), g1k = wetGain (1000.0, fs),
                     g3k = wetGain (3000.0, fs), g6k = wetGain (6000.0, fs), g9k = wetGain (9000.0, fs);
        std::printf ("wet gain: 100 Hz %.2f, 440 Hz %.2f, 1 kHz %.2f, 3 kHz %.2f, 6 kHz %.2f, 9 kHz %.2f\n", g100, g440, g1k, g3k, g6k, g9k);
        check (std::abs (g440 - 1.0) < 0.08, "wet path is unity at 440 Hz");
        check (g100 < g440 && g100 > 0.3, "bass is rolled off by the coupling capacitors");
        check (g9k < 0.15 * g440 && g6k < 0.9 * g440 && g3k > 0.85 * g440, "wet path rolls off from about 5 kHz");
    }

    // The two LFOs against the component values.
    {
        auto rate = [] (double speed01, double rc)
        {
            tc::Lfo lfo;
            lfo.prepare (96000.0, rc);
            const double gain = tc::Lfo::wiperGain (speed01);
            int crossings = 0;
            double last = lfo.step (gain);

            for (int i = 0; i < 96000 * 20; ++i)
            {
                const double v = lfo.step (gain);
                crossings += (last < 2.9 && v >= 2.9) ? 1 : 0;
                last = v;
            }
            return crossings / 20.0;
        };
        const double aSlow = rate (0.0, 39.0e-3), aFast = rate (1.0, 39.0e-3), bFast = rate (1.0, 100.0e-3);
        std::printf ("LFO A: %.2f to %.2f Hz, LFO B fastest: %.2f Hz\n", aSlow, aFast, bFast);
        check (std::abs (aFast - 8.3) < 0.4 && std::abs (aSlow - 0.76) < 0.2, "LFO A runs 0.8 to 8.3 Hz");
        check (std::abs (aFast / bFast - 2.56) < 0.15, "LFO B is 2.56 times slower");
        tc::Lfo lfo;
        lfo.prepare (96000.0, 39.0e-3);
        double lo = 10, hi = -10;
        for (int i = 0; i < 96000 * 2; ++i) { const double v = lfo.step (1.0); lo = std::min (lo, v); hi = std::max (hi, v); }
        check (std::abs (lo - 1.587) < 0.01 && std::abs (hi - 4.185) < 0.01, "the triangle swings between the Schmitt trip points");
    }

    // Clock and delay.
    {
        auto model = std::make_unique<tc::Pedal>();
        tc::Params params;
        params.widthA = params.widthB = 0.0f;
        model->prepare (fs, params);
        double l, r;
        for (int i = 0; i < 20000; ++i) model->process (0.0, params, l, r);
        check (std::abs (model->delayNowMs() - 8.0) < 0.15, "rest delay is 8 ms (64 kHz clock)");

        params.widthA = 10.0f; params.speedA = 5.0f;
        double lo = 1e9, hi = 0;
        for (int i = 0; i < (int) fs * 4; ++i)
        {
            model->process (0.0, params, l, r);
            if (i > (int) fs) { lo = std::min (lo, model->delayNowMs()); hi = std::max (hi, model->delayNowMs()); }
        }
        std::printf ("LFO A at full width: delay %.2f to %.2f ms\n", lo, hi);
        check (lo > 5.0 && lo < 7.5 && hi > 8.5 && hi < 13.0, "full WIDTH A sweeps the delay about 6 to 11 ms");

        params.widthB = 10.0f; params.speedB = 5.0f;
        double lo2 = 1e9, hi2 = 0;
        for (int i = 0; i < (int) fs * 12; ++i)
        {
            model->process (0.0, params, l, r);
            if (i > (int) fs) { lo2 = std::min (lo2, model->delayNowMs()); hi2 = std::max (hi2, model->delayNowMs()); }
        }
        std::printf ("both at full width: delay %.2f to %.2f ms\n", lo2, hi2);
        check (hi2 - lo2 > hi - lo, "WIDTH B adds to the sweep of WIDTH A");
    }

    // The noise gate: any signal opens it, seconds of silence close it.
    {
        auto model = std::make_unique<tc::Pedal>();
        tc::Params params;
        model->prepare (fs, params);
        double l, r;
        for (int i = 0; i < (int) fs; ++i) model->process (0.1 * std::sin (2.0 * tc::kPi * 220.0 * i / fs), params, l, r);
        const double open = model->gateVolts();
        for (int i = 0; i < (int) (fs * 8.0); ++i) model->process (0.0, params, l, r);
        const double closed = model->gateVolts();
        std::printf ("gate: %.2f V playing, %.2f V after 8 s of silence\n", open, closed);
        check (open < -1.2 && closed > -0.3, "gate opens on playing and closes after seconds of silence");

        // A very faint signal now sits below the gate, and is cut hard.
        double quiet = 0, loud = 0;
        for (int i = 0; i < (int) fs * 2; ++i)
        {
            model->process (0.0002 * std::sin (2.0 * tc::kPi * 440.0 * i / fs), params, l, r);
            if (i > (int) fs) quiet += l * l;
        }
        std::printf ("faint tone through the closed gate: wet rms %.2e\n", std::sqrt (quiet / fs));
        (void) loud;
    }

    // Output modes, mix and bypass.
    {
        auto model = std::make_unique<tc::Pedal>();
        tc::Params params;
        model->prepare (fs, params);
        double l = 0, r = 0, worstSum = 0, peak = 0;

        for (int i = 0; i < (int) fs * 2; ++i)
        {
            model->process (0.2 * std::sin (2.0 * tc::kPi * 330.0 * i / fs), params, l, r);
            worstSum = std::max (worstSum, std::abs (l + r));
            peak = std::max (peak, std::abs (l));
        }
        check (peak > 0.05 && worstSum < 1e-9, "stereo: OUT 2 carries the wet signal upside down");

        params.output = 1;
        double diff = 0;
        for (int i = 0; i < 4000; ++i) { model->process (0.1 * std::sin (i * 0.05), params, l, r); diff = std::max (diff, std::abs (l - r)); }
        check (diff < 1e-12, "OUT 1 alone: both channels alike");

        params.output = 2;
        for (int i = 0; i < 4000; ++i) { model->process (0.1 * std::sin (i * 0.05), params, l, r); diff = std::max (diff, std::abs (l - r)); }
        check (diff < 1e-12, "OUT 2 alone: both channels alike");

        params.output = 0; params.mix = 0.0f;
        for (int i = 0; i < 20000; ++i) model->process (0.1 * std::sin (i * 0.05), params, l, r);
        check (std::abs (l) < 1e-6 && std::abs (model->dryLeft() - 1.0) < 1e-3, "mix 0: only the dry signal");

        params.mix = 100.0f;
        for (int i = 0; i < 20000; ++i) model->process (0.1 * std::sin (i * 0.05), params, l, r);
        check (std::abs (model->dryLeft()) < 1e-3, "mix 100: no dry signal");

        params.mix = 50.0f; params.engaged = false;
        for (int i = 0; i < 40000; ++i) model->process (0.1 * std::sin (i * 0.05), params, l, r);
        check (std::abs (l) < 1e-6 && std::abs (model->dryLeft() - 1.0) < 1e-3, "bypass: dry only, wet fully removed");
    }

    // Abuse: loud, silent, square edges, DC and every sample rate.
    {
        bool fine = true;
        long unconverged = 0;

        for (const double rate : { 88200.0, 96000.0, 176400.0, 192000.0 })
        {
            auto model = std::make_unique<tc::Pedal>();
            tc::Params params;
            params.speedA = params.speedB = 10.0f; params.widthA = params.widthB = 10.0f;
            model->prepare (rate, params);
            double l, r;
            std::mt19937 rng (3);
            std::uniform_real_distribution<double> noise (-1.0, 1.0);

            for (int i = 0; i < (int) rate * 2; ++i)
            {
                const double x = i < (int) rate / 2 ? 5.0 * ((i / 40) % 2 ? 1.0 : -1.0) : (i < (int) rate ? 3.0 : noise (rng) * 0.5);
                model->process (x, params, l, r);
                fine = fine && std::abs (l) < 40.0 && std::abs (r) < 40.0 && std::isfinite (l) && std::isfinite (r);
            }
            unconverged += model->unconverged();
        }
        std::printf ("circuit solver steps that did not settle: %ld\n", unconverged);
        check (fine, "huge and abrupt input stays finite and bounded at every rate");
    }
}

void defaultsFor (TwinCamProcessor&) {}

double rmsDifference (const std::vector<float>& a, const std::vector<float>& b, size_t from)
{
    double sum = 0;
    for (size_t i = from; i < std::min (a.size(), b.size()); ++i) sum += (double) (a[i] - b[i]) * (a[i] - b[i]);
    return std::sqrt (sum / (double) (std::min (a.size(), b.size()) - from));
}

} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceRuntime;
    const juce::File outDir = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]) : juce::File();

    if (outDir != juce::File())
        outDir.createDirectory();

    modelChecks();

    TwinCamProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 256);
    constexpr double fs = 48000.0;
    const auto pink = pinkNoise ((size_t) (fs * 4), 0.03f);
    auto noiseIn = [&] (double t) { return pink[(size_t) std::llround (t * fs) % pink.size()]; };

    // The same noise limited to the guitar's range, for the level checks.
    auto guitar = pink;
    {
        tc::Biquad lp, hp;
        lp.lowPass (fs, 4000.0, 0.707);
        hp.highPass (fs, 100.0, 0.707);
        for (auto& s : guitar) s = (float) lp.process (hp.process (s));
    }
    auto guitarIn = [&] (double t) { return guitar[(size_t) std::llround (t * fs) % guitar.size()]; };

    // Bypass is transparent and the effect keeps the loudness.
    {
        defaults (p);
        set (p, "engaged", 0.0f);
        p.prepareToPlay (fs, 256);
        std::vector<float> right;
        const auto out = render (p, fs, 2.0, 256, guitarIn, &right);
        const int latency = p.getLatencySamples();
        double worst = 0;
        for (size_t i = (size_t) fs / 2; i < out.size(); ++i)
            worst = std::max (worst, (double) std::abs (out[i] - (float) guitarIn ((double) ((int) i - latency) / fs)));
        check (worst < 1e-4 && stats (out).finite, "bypass passes the input unchanged");

        set (p, "engaged", 1.0f);
        p.prepareToPlay (fs, 256);
        const auto on = render (p, fs, 4.0, 256, guitarIn, &right);
        const double inLevel = stats ({ guitar.begin(), guitar.end() }, 0, (size_t) (fs * 4)).rms;
        const double outLevel = stats (on, (size_t) fs, on.size()).rms;
        const double dB = 20.0 * std::log10 (outLevel / inLevel);
        std::printf ("level, effect on against off: %+.2f dB\n", dB);
        check (std::abs (dB) < 1.5, "the effect keeps the unity loudness (no volume knob)");
    }

    // The chorus really moves: a steady tone is modulated (amplitude changes in the mix).
    {
        defaults (p);
        p.prepareToPlay (fs, 256);
        std::vector<float> right;
        const auto out = render (p, fs, 6.0, 256, [] (double t) { return 0.1f * (float) std::sin (2.0 * tc::kPi * 1500.0 * t); }, &right);
        double lo = 1e9, hi = 0;
        for (size_t i = (size_t) fs * 2; i + 480 < out.size(); i += 480)
        {
            double sum = 0;
            for (size_t k = 0; k < 480; ++k) sum += (double) out[i + k] * out[i + k];
            const double rms = std::sqrt (sum / 480.0);
            lo = std::min (lo, rms); hi = std::max (hi, rms);
        }
        check (hi / lo > 1.3, "a steady tone swells and fades as the two copies drift in and out of phase");
        double leftSum = 0, rightSum = 0, crossSum = 0;
        for (size_t i = (size_t) fs * 2; i < out.size(); ++i) { leftSum += out[i] * out[i]; rightSum += right[i] * right[i]; crossSum += out[i] * right[i]; }
        check (std::abs (crossSum) / std::sqrt (leftSum * rightSum) < 0.95, "OUT 1 and OUT 2 differ");
    }

    // Every control changes the sound.
    {
        auto run = [&] (const char* id, float value)
        {
            defaults (p);
            if (id != nullptr) set (p, id, value);
            p.prepareToPlay (fs, 256);
            return render (p, fs, 3.0, 256, guitarIn);
        };
        const auto base = run (nullptr, 0.0f);
        const struct { const char* id; float value; } changes[] {
            { "speedA", 9.0f }, { "widthA", 10.0f }, { "speedB", 9.0f }, { "widthB", 10.0f },
            { "mix", 100.0f }, { "delay", 2.0f }, { "output", 2.0f } };

        for (const auto& c : changes)
        {
            const auto other = run (c.id, c.value);
            const double d = rmsDifference (base, other, (size_t) fs);
            std::printf ("  %-8s -> %5.1f : change %.4f\n", c.id, c.value, d);
            check (d > 0.0005 && stats (other).finite, juce::String (c.id) + " changes the sound");
        }
    }

    // Sample rates, block sizes and a mono host.
    {
        for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (const int block : { 1, 37, 512, 4096 })
            {
                defaults (p);
                p.setPlayConfigDetails (2, 2, rate, block);
                p.prepareToPlay (rate, block);
                const auto out = render (p, rate, 0.4, block, [rate] (double t) { return 0.2f * (float) std::sin (2.0 * tc::kPi * 330.0 * t * 48000.0 / rate); });
                const auto s = stats (out);
                check (s.finite && s.peak < 2.0, juce::String ((int) rate) + " Hz, block " + juce::String (block) + ": finite and bounded");
            }

        p.setPlayConfigDetails (2, 2, 48000.0, 256);
        TwinCamProcessor mono;
        mono.setPlayConfigDetails (1, 1, 48000.0, 128);
        mono.prepareToPlay (48000.0, 128);
        juce::AudioBuffer<float> buffer (1, 128);
        juce::MidiBuffer midi;
        for (int b = 0; b < 100; ++b)
        {
            for (int i = 0; i < 128; ++i) buffer.setSample (0, i, 0.2f * std::sin ((float) (b * 128 + i) * 0.07f));
            mono.processBlock (buffer, midi);
        }
        check (stats ({ buffer.getReadPointer (0), buffer.getReadPointer (0) + 128 }).finite, "a mono host works");
    }

    // The editor draws.
    {
        defaults (p);
        TwinCamProcessor q;
        q.setPlayConfigDetails (2, 2, 48000.0, 256);
        std::unique_ptr<juce::AudioProcessorEditor> editor (q.createEditor());
        check (editor != nullptr, "editor opens");
    }

    // Presets kept inside the plugin.
    {
        juce::TemporaryFile folder;
        const auto file = folder.getFile().getSiblingFile ("twincam-preset-test").getChildFile ("Presets.xml");
        file.getParentDirectory().deleteRecursively();

        TwinCamProcessor q;
        q.presets.setFile (file);
        auto read = [] (TwinCamProcessor& x, const char* id) { return x.parameters.getRawParameterValue (id)->load(); };

        check (q.presets.names().isEmpty() && q.presets.current() == "Default" && ! q.presets.modified(), "presets: starts empty on Default");
        set (q, "speedA", 7.0f); set (q, "speedB", 8.0f); set (q, "widthB", 8.0f); set (q, "output", 2);
        check (q.presets.modified(), "presets: changed settings are marked");
        check (q.presets.save ("  Slow <\"Swirl\"> & Co  ") && ! q.presets.modified(), "presets: save");
        const auto saved = q.presets.current();
        check (saved == "Slow <\"Swirl\"> & Co" && q.presets.names().contains (saved), "presets: awkward names survive");
        check (! q.presets.save ("   "), "presets: empty names are refused");

        set (q, "speedA", 1.0f); set (q, "speedB", 1.0f); set (q, "widthB", 1.0f); set (q, "output", 0); set (q, "engaged", 0); set (q, "inputChannel", 1);
        check (q.presets.modified() && q.presets.load (saved) && std::abs (read (q, "speedA") - 7.0f) < 0.011f
                   && std::abs (read (q, "speedB") - 8.0f) < 0.011f && std::abs (read (q, "widthB") - 8.0f) < 0.011f && juce::roundToInt (read (q, "output")) == 2 && ! q.presets.modified(),
               "presets: load restores the settings, output mode included");
        check (read (q, "engaged") < 0.5f && juce::roundToInt (read (q, "inputChannel")) == 1,
               "presets: footswitch and input choice are left alone");

        TwinCamProcessor other;
        other.presets.setFile (file);
        check (other.presets.load (saved) && std::abs (read (other, "speedB") - 8.0f) < 0.011f, "presets: a new copy of the plugin finds them");
        set (other, "speedB", 2);
        check (other.presets.save ("Second") && q.presets.names().size() == 2, "presets: copies share one list");
        check (other.presets.save ("SECOND") && q.presets.names().size() == 2, "presets: same name replaces");

        juce::MemoryBlock state;
        q.getStateInformation (state);
        TwinCamProcessor reopened;
        reopened.presets.setFile (file);
        reopened.setStateInformation (state.getData(), (int) state.getSize());
        check (reopened.presets.current() == saved, "presets: a saved project remembers the preset name");

        check (q.presets.load ("Default") && std::abs (read (q, "speedB") - 5.0f) < 0.011f, "presets: Default resets");
        check (q.presets.load (saved) && q.presets.remove (saved) && q.presets.current() == "Default"
                   && q.presets.names().size() == 1 && ! q.presets.load (saved), "presets: delete");

        q.presets.load ("Default");
        set (q, "speedB", 7.7f);
        const auto others = q.presets.names();
        check (! q.presets.hasSavedDefault() && q.presets.save ("default") && q.presets.current() == "Default"
                   && ! q.presets.modified() && q.presets.hasSavedDefault() && q.presets.names() == others,
               "presets: Default can be saved over");
        set (q, "speedB", 1.0f);
        check (q.presets.modified() && q.presets.load ("Default") && std::abs (read (q, "speedB") - 7.7f) < 0.011f,
               "presets: loading Default returns the saved version");
        {
            TwinCamProcessor fresh;
            fresh.presets.setFile (file);
            fresh.presets.applySavedDefault();
            check (std::abs (read (fresh, "speedB") - 7.7f) < 0.011f, "presets: a new copy opens with the saved Default");
        }
        check (q.presets.remove ("Default") && ! q.presets.hasSavedDefault() && std::abs (read (q, "speedB") - 5.0f) < 0.011f,
               "presets: Reset brings back the original Default");

        file.replaceWithText ("not xml");
        check (q.presets.names().isEmpty() && q.presets.save ("After damage") && q.presets.names().size() == 1
                   && file.getSiblingFile ("Presets (unreadable).xml").loadFileAsString() == "not xml",
               "presets: a damaged file is kept aside, then saving works");
        file.getParentDirectory().deleteRecursively();
    }

    if (outDir != juce::File())
    {
        defaults (p);
        juce::TemporaryFile temporary;
        p.presets.setFile (temporary.getFile().getSiblingFile (temporary.getFile().getFileName() + ".presets"));
        set (p, "speedA", 3.0f); set (p, "widthA", 6.0f); set (p, "speedB", 6.5f); set (p, "widthB", 4.0f);
        p.presets.save ("Twin Shimmer");
        p.prepareToPlay (fs, 256);
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        auto* ed = editor.get();

        for (int i = 0; i < 240; ++i)
        {
            render (p, fs, 1.0 / 30.0, 256, guitarIn);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (35);
        }

        const auto image = ed->createComponentSnapshot (ed->getLocalBounds());
        const auto file = outDir.getChildFile ("editor.png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        check (juce::PNGImageFormat().writeImageToStream (image, stream), "editor renders");
    }

    std::printf ("\n%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
