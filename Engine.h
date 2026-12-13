#pragma once
// Runs the pedal model oversampled: mono in, stereo out.
#include <juce_dsp/juce_dsp.h>
#include "TwinCam.h"
#include <memory>
#include <vector>

namespace tc
{
class Engine
{
public:
    static constexpr int chunkSize = 64;

    void prepare (double sampleRate, const Params& params)
    {
        const int order = sampleRate <= 50000.0 ? 1 : 0; // the circuit is band-limited; 88 kHz or more is plenty
        oversampler = std::make_unique<juce::dsp::Oversampling<float>> (
            2, (size_t) order, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
        oversampler->initProcessing (chunkSize);
        latency = juce::roundToInt (oversampler->getLatencyInSamples());
        pedal = std::make_unique<Pedal>();
        pedal->prepare (sampleRate * (1 << order), params);
        delay.assign ((size_t) latency + 1, 0.0f);
        reset();
    }

    void reset()
    {
        if (pedal != nullptr)
        {
            pedal->reset();
            oversampler->reset();
        }

        std::fill (delay.begin(), delay.end(), 0.0f);
        position = 0;
        primed = false;
    }

    int latencySamples() const { return latency; }

    // left holds the mono input on entry; both buffers hold the output on return.
    void process (float* left, float* right, int numSamples, const Params& params)
    {
        for (int offset = 0; offset < numSamples; offset += chunkSize)
        {
            const int n = juce::jmin (chunkSize, numSamples - offset);
            juce::FloatVectorOperations::copy (right + offset, left + offset, n);

            // The dry signal, delayed to line up with the oversampled wet path.
            std::array<float, chunkSize> dry {};

            for (int i = 0; i < n; ++i)
            {
                delay[(size_t) position] = left[offset + i];
                position = (position + 1) % (int) delay.size();
                dry[(size_t) i] = delay[(size_t) position];
            }

            float* channels[] = { left + offset, right + offset };
            juce::dsp::AudioBlock<float> block (channels, 2, (size_t) n);
            auto up = oversampler->processSamplesUp (block);
            auto* l = up.getChannelPointer (0);
            auto* r = up.getChannelPointer (1);

            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                double a = 0.0, b = 0.0;
                pedal->process ((double) l[i], params, a, b);

                // Safety net: never let a numerical failure latch up the effect.
                if (! (std::abs (a) < 100.0 && std::abs (b) < 100.0))
                {
                    pedal->reset();
                    a = b = 0.0;
                    primed = false;
                }

                l[i] = (float) a;
                r[i] = (float) b;
            }

            oversampler->processSamplesDown (block);

            const float goalLeft = (float) pedal->dryLeft(), goalRight = (float) pedal->dryRight();

            if (! primed)
            {
                gainLeft = goalLeft;
                gainRight = goalRight;
                primed = true;
            }

            const float stepLeft = (goalLeft - gainLeft) / (float) n, stepRight = (goalRight - gainRight) / (float) n;

            for (int i = 0; i < n; ++i)
            {
                gainLeft += stepLeft;
                gainRight += stepRight;
                left[offset + i] += gainLeft * dry[(size_t) i];
                right[offset + i] += gainRight * dry[(size_t) i];
            }
        }
    }

    const Pedal& model() const { return *pedal; }

private:
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
    std::unique_ptr<Pedal> pedal;
    std::vector<float> delay;
    float gainLeft = 1.0f, gainRight = 1.0f;
    int latency = 0, position = 0;
    bool primed = false;
};
} // namespace tc
