#pragma once
// Model of the Ibanez TC10 Twin Cam Chorus, built from its schematic.
//
//   in -> Q1 follower -> IC1.B pre-emphasis (also the dry signal)
//      -> R8 / D1 D2 / C5 soft limiter -> Q2 low-pass -> MN3207 bucket brigade
//      -> Q3 reconstruction filter -> Q4 gate shunt -> Q5 switch -> wet
//   OUT 1 = dry + 1.11 wet, OUT 2 = dry - 1.11 wet (IC1.A / IC5 mixers)
//
// Two LFOs (a Schmitt trigger and an integrator each, IC4 and IC6) are summed by the
// WIDTH pots into the clock generator. The analogue stages run in the circuit solver
// (Mna.h); the bucket brigade is simulated clock tick by clock tick. README.md lists
// the values that had to be assumed. Run at 88 kHz or more (the plugin oversamples).
#include "Common.h"
#include "Mna.h"
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace tc
{
struct Params
{
    bool engaged = true;
    float speedA = 4.0f, widthA = 5.0f;   // 0..10
    float speedB = 5.0f, widthB = 3.0f;   // 0..10
    float mix = 50.0f;                    // percent; 50 is the pedal's own balance
    float delay = 1.0f;                   // trimmer VR1: multiplies the delay time
    int output = 0;                       // 0 stereo (OUT 1 left, OUT 2 right), 1 OUT 1, 2 OUT 2
};

//==============================================================================
// The bucket brigade, simulated clock tick by clock tick.
class BucketBrigade
{
public:
    static constexpr int baseStages = 512; // clock periods of delay for a 1024-stage device (MN3207)
    static constexpr int size = 2048;      // room for the extended "time" control

    void reset()
    {
        cells.fill (0.0);
        write = 0;
        clockPhase = held = previousInput = smear = 0.0;
    }

    // ticksPerSample: clock periods in this sample. length: delay in clock periods.
    double process (double input, double ticksPerSample, double length)
    {
        const double ticks = std::max (1.0e-6, ticksPerSample);
        double position = 0.0, sum = 0.0; // fractions of this sample
        double remaining = (1.0 - clockPhase) / ticks;

        while (position + remaining <= 1.0)
        {
            position += remaining;
            sum += held * remaining;

            // Sample the input at the instant of the clock edge.
            write = (write + 1) & (size - 1);
            cells[(size_t) write] = previousInput + position * (input - previousInput);

            // Read the cell that has travelled the whole line (fractional for glides).
            const int whole = (int) length;
            const double fraction = length - whole;
            const double a = cells[(size_t) ((write - whole) & (size - 1))];
            const double b = cells[(size_t) ((write - whole - 1) & (size - 1))];
            const double out = a + fraction * (b - a);

            // Incomplete charge transfer smears neighbouring samples a little.
            smear += 0.82 * (out - smear);

            held = smear;

            clockPhase = 0.0;
            remaining = 1.0 / ticks;
        }

        sum += held * (1.0 - position);
        clockPhase += (1.0 - position) * ticks;
        previousInput = input;
        return sum; // average of the staircase over the sample
    }

private:
    std::array<double, size> cells {};
    int write = 0;
    double clockPhase = 0.0, held = 0.0, previousInput = 0.0, smear = 0.0;
};

//==============================================================================
// IC4 / IC6: a Schmitt trigger and an inverting integrator. The Schmitt output swings
// between 0.1 V and 3.8 V around the 2.5 V reference, so the ramps are unequal.
class Lfo
{
public:
    static constexpr double reference = 2.5, high = 3.8, low = 0.1;
    static constexpr double upper = 4.185, lower = 1.587; // trip points of the Schmitt trigger

    void prepare (double fs, double rc) { rate = 1.0 / (fs * rc); reset(); }
    void reset() { volts = reference; outputHigh = true; }

    // Speed pot VR3 / VR5A (100k linear) with R70 / R77 (10k) at its low end. 0..1.
    static double wiperGain (double speed01) { return (10000.0 + 100000.0 * speed01) / 110000.0; }

    double step (double gain)
    {
        const double drive = outputHigh ? (high - reference) : (low - reference);
        volts -= drive * gain * rate; // inverting integrator

        if (outputHigh && volts <= lower) { volts = lower; outputHigh = false; }
        else if (! outputHigh && volts >= upper) { volts = upper; outputHigh = true; }

        return volts;
    }

    double voltage() const { return volts; }
    double position() const { return (volts - 0.5 * (upper + lower)) / (0.5 * (upper - lower)); } // -1..1

private:
    double rate = 0.0, volts = reference;
    bool outputHigh = true;
};

//==============================================================================
// Input follower Q1, pre-emphasis IC1.B, the diode limiter and the Q2 filter.
class InputStage
{
public:
    InputStage()
    {
        const int src = net.node(), jack = net.node(), b1 = net.node(), e1 = net.node(), n2 = net.node(),
                  c3 = net.node(), p6 = net.node(), p5 = net.node(), w1 = net.node(), nc5 = net.node(),
                  mid = net.node(), b2 = net.node(), vcc = net.node(), vb = net.node();
        p7 = net.node();
        e2 = net.node();

        net.input (vcc, 8.4);
        net.input (vb, 4.2);
        signal = net.input (src, 0.0);

        net.resistor (src, jack, 1000.0);                  // R1
        net.capacitor (jack, b1, 47.0e-9);                 // C1
        net.resistor (vb, b1, 510.0e3);                    // R2
        net.npn (b1, vcc, e1, q2sc2458());                 // Q1
        net.resistor (e1, ground, 10000.0);            // R3
        net.capacitor (e1, n2, 1.0e-6);                    // C2

        net.resistor (n2, p6, 91000.0);                    // R4
        net.capacitor (n2, c3, 2.2e-9);                    // C3
        net.resistor (c3, p6, 27000.0);                    // R5
        net.resistor (p6, p7, 91000.0);                    // R6
        net.capacitor (p6, p7, 47.0e-12);                  // C4
        net.resistor (p5, vb, 47000.0);                    // R7
        net.opamp (p5, p6, p7, jrc4558());                 // IC1.B

        net.resistor (p7, w1, 4700.0);                     // R8
        net.diode (w1, nc5, DiodeModel::silicon());        // D1
        net.diode (nc5, w1, DiodeModel::silicon());        // D2
        net.resistor (w1, nc5, 100.0e6);                   // leakage, keeps C5 charged to the bias
        net.capacitor (nc5, ground, 10.0e-6);          // C5
        net.resistor (w1, mid, 10000.0);                   // R9
        net.resistor (mid, b2, 10000.0);                   // R10
        net.capacitor (b2, ground, 270.0e-12);         // C7
        net.capacitor (mid, e2, 18.0e-9);                  // C6, bootstrap
        net.npn (b2, vcc, e2, q2sc2458());                 // Q2
        net.resistor (e2, ground, 10000.0);            // R11
    }

    static BjtModel q2sc2458() { return BjtModel {}; }
    static OpAmpModel jrc4558() { return { 2.0e5, 3.0e6, 2.8, 4.2 }; }

    void prepare (double fs) { net.prepare (fs); remember(); }
    void reset() { net.reset(); remember(); }

    // x in volts. Returns the dry node (IC1.B output, inverted) and the Q2 emitter, both with their bias removed.
    void process (double x, double& dry, double& wet)
    {
        net.setInput (signal, x);
        net.step();
        dry = net.voltage (p7) - restDry;
        wet = net.voltage (e2) - restWet;
    }

    long unconverged() const { return net.unconverged; }

private:
    void remember() { restDry = net.voltage (p7); restWet = net.voltage (e2); }

    Net net;
    int signal = 0, p7 = 0, e2 = 0;
    double restDry = 0.0, restWet = 0.0;
};

//==============================================================================
// Q3 reconstruction filter, the gate shunt Q4, the switch Q5 and the mixer inputs.
class OutputStage
{
public:
    OutputStage()
    {
        const int src = net.node(), n11 = net.node(), f1 = net.node(), f2 = net.node(), b3 = net.node(),
                  e3 = net.node(), q = net.node(), x = net.node(), z = net.node(), vcc = net.node(), vb = net.node();
        y = net.node();

        net.input (vcc, 8.4);
        net.input (vb, 4.2);
        signal = net.input (src, 0.0);

        net.capacitor (src, n11, 33.0e-9);                 // C11
        net.resistor (vcc, n11, 680.0e3);                  // R16
        net.resistor (n11, ground, 680.0e3);           // R17
        net.resistor (n11, f1, 10000.0);                   // R18
        net.capacitor (f1, ground, 2.7e-9);            // C12
        net.resistor (f1, f2, 10000.0);                    // R19
        net.capacitor (f2, e3, 10.0e-9);                   // C13
        net.resistor (f2, b3, 10000.0);                    // R20
        net.capacitor (b3, ground, 680.0e-12);         // C14
        net.npn (b3, vcc, e3, BjtModel {});                // Q3
        net.resistor (e3, ground, 10000.0);            // R21

        net.capacitor (e3, q, 68.0e-9);                    // C15
        net.resistor (q, x, 3900.0);                       // R22
        net.resistor (x, ground, 100.0e3);             // R23
        shunt = net.resistor (x, ground, 1.0e8);       // Q4
        net.capacitor (x, z, 68.0e-9);                     // C16
        net.resistor (z, vb, 1.0e6);                       // R24
        net.resistor (z, y, 300.0);                        // Q5, switched on
        net.resistor (y, vb, 41000.0);                     // R25 and R32 in parallel
    }

    void prepare (double fs) { net.prepare (fs); remember(); }
    void reset() { net.reset(); remember(); shuntOhms = 1.0e8; net.setResistor (shunt, shuntOhms); net.refresh(); }

    void setShunt (double ohms)
    {
        if (std::abs (std::log (ohms / shuntOhms)) > 0.03)
        {
            shuntOhms = ohms;
            net.setResistor (shunt, ohms);
            net.refresh();
        }
    }

    double process (double x)
    {
        net.setInput (signal, x);
        net.step();
        return net.voltage (y) - rest;
    }

    long unconverged() const { return net.unconverged; }

private:
    void remember() { rest = net.voltage (y); }

    Net net;
    int signal = 0, shunt = 0, y = 0;
    double rest = 0.0, shuntOhms = 1.0e8;
};

//==============================================================================
// IC7.B: a very high gain stage and a diode detector. Any signal at all charges C30
// (attack about 0.1 s); it leaks away through R48 over seconds. Q4 shunts the wet
// path once the gate voltage has climbed back above its pinch-off.
class NoiseGate
{
public:
    void prepare (double fs)
    {
        highpass.set (312.0, fs);                        // C25, R42
        attack = onePoleCoef (1.0 / (2.0 * kPi * 0.1), fs); // R47, C30
        release = onePoleCoef (1.0 / (2.0 * kPi * 3.3), fs); // R48, C30
        reset();
    }

    void reset() { highpass.reset(); volts = 0.0; }

    // Returns Q4's channel resistance.
    double process (double dry)
    {
        const double u = clampd (4314.0 * highpass.process (dry), -2.2, 2.2); // R43 / R42
        const double goal = std::min (0.0, u + 0.45);                          // diode drop

        if (goal < volts) volts += attack * (goal - volts);
        volts -= release * volts;

        constexpr double pinchOff = -1.0, beta = 8.0e-3; // 2SK118: Idss about 8 mA
        if (volts <= pinchOff) return 1.0e8;
        return std::min (1.0e8, 1.0 / (2.0 * beta * (volts - pinchOff)));
    }

    double gateVolts() const { return volts; }

private:
    OnePoleHP highpass;
    double attack = 0.0, release = 0.0, volts = 0.0;
};

//==============================================================================
class Pedal
{
public:
    static constexpr double baseClockHz = 64000.0;  // at rest (both WIDTH knobs at zero), VR1 centred
    static constexpr double wetLevel440 = 0.791;    // wet path gain at 440 Hz (measured in Tests.cpp), removed so Mix 50 % is wet = dry

    void prepare (double sampleRate, const Params& initial)
    {
        fs = sampleRate;
        input.prepare (fs);
        output.prepare (fs);
        lfoA.prepare (fs, 1.0e6 * 39.0e-9);   // R71, C38
        lfoB.prepare (fs, 1.0e6 * 100.0e-9);  // R78, C41
        bbdInput.set (48.0, fs);              // C8, R12
        smoothing = onePoleCoef (12.0, fs);
        baseSmoothing = onePoleCoef (145.0, fs); // C36 with the two 220k resistors
        gate.prepare (fs);

        // The mixer's feedback network: F(s) = (1 + s b) / (1 + s (a + b + c) + s^2 a b).
        const double a = 91000.0 * 47.0e-12, b = 27000.0 * 2.2e-9, c = 91000.0 * 2.2e-9, d = a + b + c, k = 2.0 * fs;
        mixer.set (1.0 + b * k, 2.0, 1.0 - b * k,
                   1.0 + d * k + a * b * k * k, 2.0 - 2.0 * a * b * k * k, 1.0 - d * k + a * b * k * k);

        current = goals (initial);
        reset();
    }

    void reset()
    {
        input.reset();
        output.reset();
        lfoA.reset();
        lfoB.reset();
        bbd.reset();
        bbdInput.reset();
        mixer.reset();
        gate.reset();
        baseVolts = Lfo::reference;
        clockNow = baseClockHz;
        tick = 0;
    }

    double lfoValueA() const { return lfoA.position(); }
    double lfoValueB() const { return lfoB.position(); }
    double clockHz() const { return clockNow; }
    double delayNowMs() const { return 1000.0 * delayPeriods / clockNow; }
    double gateVolts() const { return gate.gateVolts(); }
    long unconverged() const { return input.unconverged() + output.unconverged(); }

    // The plugin adds the dry signal itself, at the host rate.
    double dryLeft() const  { return dryGain; }
    double dryRight() const { return dryGain; }

    // x is the guitar signal in volts; left and right get the wet parts only.
    void process (double x, const Params& params, double& left, double& right)
    {
        if (++tick >= 16)
        {
            tick = 0;
            goal = goals (params);
        }

        current.gainA += smoothing * (goal.gainA - current.gainA);
        current.gainB += smoothing * (goal.gainB - current.gainB);
        current.widthA += smoothing * (goal.widthA - current.widthA);
        current.widthB += smoothing * (goal.widthB - current.widthB);
        current.trim += smoothing * (goal.trim - current.trim);
        current.wet += smoothing * (goal.wet - current.wet);
        current.dry += smoothing * (goal.dry - current.dry);
        current.fade += 0.5 * smoothing * (goal.fade - current.fade);

        // Both LFOs feed the clock generator through the WIDTH pots and R66 / R67.
        const double va = lfoA.step (current.gainA), vb = lfoB.step (current.gainB);
        const double wa = Lfo::reference + current.widthA * (va - Lfo::reference);
        const double wb = Lfo::reference + current.widthB * (vb - Lfo::reference);
        const double ra = 220000.0 + 100000.0 * current.widthA * (1.0 - current.widthA);
        const double rb = 220000.0 + 100000.0 * current.widthB * (1.0 - current.widthB);
        const double target = (wa / ra + wb / rb) / (1.0 / ra + 1.0 / rb);
        baseVolts += baseSmoothing * (target - baseVolts);

        // Q10 follower, R65 / R64, then the current into the clock generator.
        const double emitter = std::max (0.0, baseVolts - 0.65);
        const double drive = emitter * 4700.0 / (4700.0 + 100.0);
        clockNow = clampd (baseClockHz * (drive / restDrive) / current.trim, 12000.0, 110000.0);

        double dry = 0.0, wetIn = 0.0;
        input.process (x, dry, wetIn);
        output.setShunt (gate.process (dry));

        const double pre = bbdInput.process (wetIn);
        const double delayed = bbd.process (clampd (pre, -2.0, 2.0), clockNow / fs, delayPeriods);
        const double w = output.process (delayed);
        const double wet = -1.11 * mixer.process (w) / wetLevel440; // IC1.A: inverting, then F(s)

        const double out = current.fade * current.wet * wet;
        left = params.output == 2 ? -out : out;     // OUT 1 is in phase with the wet signal, OUT 2 opposite
        right = params.output == 1 ? out : -out;

        dryGain = 1.0 + current.fade * (current.dry - 1.0);
    }

private:
    static constexpr double delayPeriods = 512.0;
    static constexpr double restDrive = (Lfo::reference - 0.65) * 4700.0 / 4800.0;

    struct Goals { double gainA = 1, gainB = 1, widthA = 0, widthB = 0, trim = 1, wet = 1, dry = 1, fade = 1; };

    static Goals goals (const Params& p)
    {
        Goals g;
        g.gainA = Lfo::wiperGain (p.speedA / 10.0);
        g.gainB = Lfo::wiperGain (p.speedB / 10.0);
        g.widthA = p.widthA / 10.0;
        g.widthB = p.widthB / 10.0;
        g.trim = p.delay;
        const double m = p.mix / 100.0;
        g.wet = std::sin (0.5 * kPi * m); // equal power: Mix 50 % keeps the pedal's own wet : dry ratio at the same loudness
        g.dry = std::cos (0.5 * kPi * m);
        g.fade = p.engaged ? 1.0 : 0.0;
        return g;
    }

    double fs = 96000.0, smoothing = 0.0, baseSmoothing = 0.0, baseVolts = Lfo::reference, clockNow = baseClockHz, dryGain = 1.0;
    int tick = 0;
    Goals current, goal;
    InputStage input;
    OutputStage output;
    Lfo lfoA, lfoB;
    BucketBrigade bbd;
    OnePoleHP bbdInput;
    Biquad mixer;
    NoiseGate gate;
};
} // namespace tc
