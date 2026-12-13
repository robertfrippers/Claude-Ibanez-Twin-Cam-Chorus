#pragma once
// A small circuit solver for resistors, capacitors, voltage inputs, op-amps,
// diodes, n-channel JFETs and NPN transistors.
//
// The linear part (resistors, capacitors by the trapezoidal rule, op-amps as a
// one-pole amplifier) is inverted once, and again only when a potentiometer
// moves. The diodes, the JFET and the op-amp output limits are the only
// nonlinear parts: they are solved with Newton's method on their own few port
// voltages, so a sample costs two small matrix-vector products and a tiny solve.
// Nothing allocates after prepare().
#include "Common.h"
#include <array>
#include <cstdlib>
#include <vector>

namespace tc
{
constexpr int ground = -1;

struct DiodeModel
{
    double saturation, emission; // amps, and n times the thermal voltage in volts

    static DiodeModel silicon() { return { 2.52e-9, 1.752 * 0.025852 }; } // 1N4148
    static DiodeModel schottky() { return { 3.0e-7, 1.05 * 0.025852 }; }  // BAS33 style
    static DiodeModel led()     { return { 2.1e-18, 2.0 * 0.025852 }; }   // red, about 1.75 V at 1 mA
};

struct OpAmpModel
{
    double gain = 1.0e5;       // open-loop, at DC
    double bandwidth = 15.0e6; // gain-bandwidth product, Hz
    double swing = 3.0;        // volts either side of the bias point
    double center = 0.0;       // the bias point itself, when the circuit is solved at its real DC levels
};

// Shichman-Hodges channel with a soft cut-off, plus the two gate junctions.
struct JfetModel
{
    double pinchOff = -0.8;  // volts
    double beta = 0.9375e-3; // A/V^2, giving 0.6 mA at zero gate voltage
    double lambda = 0.005;   // 1/V
    bool insulatedGate = false; // a MOSFET: no gate current at all

    struct Result { double j1, j2, d11, d12, d21, d22; };

    static void junction (double v, double& i, double& g)
    {
        constexpr double saturation = 2.0e-15, vt = 0.025852, knee = 0.85;

        if (v < -0.1) { i = -saturation; g = 0.0; }
        else if (v < knee)
        {
            const double e = std::exp (v / vt);
            i = saturation * (e - 1.0);
            g = saturation * e / vt;
        }
        else // continue as a straight line to avoid overflow
        {
            const double e = std::exp (knee / vt);
            g = saturation * e / vt;
            i = saturation * (e - 1.0) + g * (v - knee);
        }

        i += 1.0e-12 * v;
        g += 1.0e-12;
    }

    void channel (double vgs, double vds, double& id, double& gm, double& gds) const
    {
        constexpr double soft = 0.01;
        const double over = vgs - pinchOff;
        const double root = std::sqrt (over * over + 4.0 * soft * soft);
        const double v = 0.5 * (over + root), dv = 0.5 * (1.0 + over / root);
        const double m = 1.0 + lambda * vds;

        if (vds >= v)
        {
            id = beta * v * v * m;
            gm = 2.0 * beta * v * m * dv;
            gds = beta * v * v * lambda;
        }
        else
        {
            const double q = (2.0 * v - vds) * vds;
            id = beta * q * m;
            gm = 2.0 * beta * vds * m * dv;
            gds = beta * (2.0 * (v - vds) * m + q * lambda);
        }
    }

    // Port 1 is gate to source, port 2 drain to source. j1 is the current from the
    // gate to the source, j2 from the drain to the source.
    Result evaluate (double vgs, double vds) const
    {
        double id, gm, gds;

        if (vds >= 0.0)
        {
            channel (vgs, vds, id, gm, gds);
        }
        else
        {
            double reversed, a, b;
            channel (vgs - vds, -vds, reversed, a, b);
            id = -reversed;
            gm = -a;
            gds = a + b;
        }

        if (insulatedGate)
            return { 1.0e-12 * vgs, id, 1.0e-12, 0.0, gm, gds };

        double igs, ggs, igd, ggd;
        junction (vgs, igs, ggs);
        junction (vgs - vds, igd, ggd);
        return { igs + igd, id - igd, ggs + ggd, -ggd, gm - ggd, gds + ggd };
    }
};

// Ebers-Moll NPN, in the same two-port form as the JFET: port 1 is base to emitter,
// port 2 collector to emitter. j1 is the base current, j2 the collector current.
struct BjtModel
{
    double saturation = 6.7e-15; // amps
    double betaF = 250.0, betaR = 4.0;

    static BjtModel n2n3904() { return {}; }

    static void junction (double v, double& i, double& g)
    {
        constexpr double vt = 0.025852, knee = 0.88;

        if (v < -0.4) { i = -1.0; g = 0.0; }
        else if (v < knee) { const double e = std::exp (v / vt); i = e - 1.0; g = e / vt; }
        else
        {
            const double e = std::exp (knee / vt);
            g = e / vt;
            i = e - 1.0 + g * (v - knee);
        }
    }

    JfetModel::Result evaluate (double vbe, double vce) const
    {
        double f, gf, r, gr;
        junction (vbe, f, gf);
        junction (vbe - vce, r, gr);
        f *= saturation; gf *= saturation; r *= saturation; gr *= saturation;

        const double ib = f / betaF + r / betaR, ic = f - r * (1.0 + 1.0 / betaR);
        const double rr = 1.0 + 1.0 / betaR;
        return { ib, ic, gf / betaF + gr / betaR, -gr / betaR, gf - gr * rr, gr * rr };
    }
};

class Net
{
public:
    static constexpr int maxDim = 44, maxPorts = 16;

    // Everything is added before prepare().
    int node() { return nodeCount++; }

    int resistor (int a, int b, double ohms)
    {
        resistors.push_back ({ a, b, 1.0 / ohms });
        return (int) resistors.size() - 1;
    }

    void setResistor (int handle, double ohms)
    {
        resistors[(size_t) handle].g = 1.0 / ohms;
        stale = true;
    }

    void capacitor (int a, int b, double farads) { capacitors.push_back ({ a, b, farads, 0, 0, 0 }); }

    // A voltage held at 'at' by an external source; returns the handle for setInput().
    int input (int at, double volts = 0.0)
    {
        inputs.push_back ({ at, volts, 0, volts });
        return (int) inputs.size() - 1;
    }

    void opamp (int plus, int minus, int out, OpAmpModel model = {})
    {
        opamps.push_back ({ plus, minus, out, model, 0, 0, 0, 0, 0, 0 });
    }

    int diode (int anode, int cathode, DiodeModel model, double parallel = 1.0)
    {
        diodes.push_back ({ anode, cathode, { model.saturation * parallel, model.emission }, 0, true });
        return (int) diodes.size() - 1;
    }

    // A diode that sits behind an open switch can be left out of the solution altogether.
    void setDiodeEnabled (int handle, bool on) { diodes[(size_t) handle].on = on; }

    void jfet (int gate, int drain, int source, JfetModel model = {}) { jfets.push_back ({ gate, drain, source, model, {}, false }); }
    void npn (int base, int collector, int emitter, BjtModel model = {}) { jfets.push_back ({ base, collector, emitter, {}, model, true }); }

    void setInput (int handle, double volts) { inputs[(size_t) handle].value = volts; }
    double voltage (int at) const { return at < 0 ? 0.0 : x[(size_t) at]; }

    void prepare (double sampleRate)
    {
        h = 1.0 / sampleRate;
        dim = nodeCount + (int) inputs.size() + (int) opamps.size();
        ports = (int) diodes.size() + 2 * (int) jfets.size() + (int) opamps.size();
        jassertDims();

        int row = nodeCount;
        for (auto& in : inputs) in.row = row++;
        for (auto& op : opamps) op.row = row++;

        for (auto& c : capacitors) c.g = 2.0 * c.value / h;

        for (auto& op : opamps)
        {
            op.tau = op.model.gain / (2.0 * kPi * op.model.bandwidth);
            op.transientGain = op.model.gain * h / (op.tau + h);
            op.history = op.tau / (op.tau + h);
        }

        // Find the resting state with the capacitors open, then carry on from there.
        build (true);
        rest();

        for (auto& c : capacitors) { c.v = voltage (c.a) - voltage (c.b); c.i = 0.0; }
        for (auto& op : opamps) op.u = op.model.gain * (voltage (op.plus) - voltage (op.minus));
        for (auto& op : opamps) op.u = clampd (op.u, -2.0 * op.model.swing, 2.0 * op.model.swing);

        build (false);
        stale = false;
    }

    // Rebuild after setResistor(). Cheap enough to call every few dozen samples.
    void refresh()
    {
        if (stale)
        {
            build (false);
            stale = false;
        }
    }

    // Back to the resting state (the one prepare() ended in).
    void reset()
    {
        for (auto& in : inputs) in.value = in.resting;   // signals back to rest, supplies keep their level
        for (auto& v : portVoltage) v = 0.0;
        build (true);
        rest();
        for (auto& c : capacitors) { c.v = voltage (c.a) - voltage (c.b); c.i = 0.0; }
        for (auto& op : opamps)
        {
            op.u = clampd (op.model.gain * (voltage (op.plus) - voltage (op.minus)), -2.0 * op.model.swing, 2.0 * op.model.swing);
        }
        build (false);
        stale = false;
    }

    void step() { solve (false); commit(); }

    // How many time steps ended without the nonlinear parts settling (for the tests).
    long unconverged = 0;

private:
    struct Resistor { int a, b; double g; };
    struct Capacitor { int a, b; double value, g, v, i; };
    struct Input { int at; double value; int row; double resting; };
    struct OpAmp { int plus, minus, out; OpAmpModel model; int row; double u, tau, transientGain; double history; int inner; };
    struct Diode { int a, b; DiodeModel model; double vcrit; bool on; };
    struct Jfet { int g, d, s; JfetModel model; BjtModel bjt; bool isBjt; };

    static double limitJunction (double vNew, double vOld, double vt, double vCrit)
    {
        if (vNew > vCrit && std::abs (vNew - vOld) > 2.0 * vt)
        {
            if (vOld > 0.0)
            {
                const double arg = (vNew - vOld) / vt;
                vNew = arg > 0.0 ? vOld + vt * (2.0 + std::log (std::max (arg - 2.0, 1.0e-3)))
                                 : vOld - vt * (2.0 + std::log (std::max (2.0 - arg, 1.0e-3)));
            }
            else
                vNew = vt * std::log (std::max (vNew / vt, 1.0e-3));
        }

        return vNew;
    }

    // Output limit: linear to 60 % of the swing, then bent smoothly to the swing. The
    // amplifier's own value can run far past it, so a hair of slope keeps it solvable.
    static void limiter (double u, double swing, double& s, double& slope)
    {
        const double a = 0.6 * swing, room = swing - a, m = std::abs (u);

        if (m <= a) { s = u; slope = 1.0; return; }

        constexpr double trickle = 2.0e-6;
        const double t = std::tanh ((m - a) / room);
        s = std::copysign (a + room * t + trickle * (m - a), u);
        slope = 1.0 - t * t + trickle;
    }

    void jassertDims() const { if (dim > maxDim || ports > maxPorts) std::abort(); }

    double& A (int r, int c)    { return matrix[(size_t) (r * maxDim + c)]; }
    double& Inv (int r, int c)  { return inverse[(size_t) (r * maxDim + c)]; }

    void stamp (int a, int b, double g)
    {
        if (a >= 0) A (a, a) += g;
        if (b >= 0) A (b, b) += g;
        if (a >= 0 && b >= 0) { A (a, b) -= g; A (b, a) -= g; }
    }

    void build (bool dc)
    {
        dcMode = dc;
        matrix.assign ((size_t) (maxDim * maxDim), 0.0);
        inverse.assign ((size_t) (maxDim * maxDim), 0.0);
        if (x.size() != (size_t) maxDim) x.assign ((size_t) maxDim, 0.0);

        for (int i = 0; i < nodeCount; ++i) A (i, i) += 1.0e-9; // keeps floating nodes defined
        for (auto& r : resistors) stamp (r.a, r.b, r.g);
        if (! dc)
            for (auto& c : capacitors) stamp (c.a, c.b, c.g);

        for (auto& in : inputs)
        {
            A (in.row, in.at) += 1.0;
            A (in.at, in.row) += 1.0;
        }

        for (auto& op : opamps)
        {
            const double kd = dc ? op.model.gain : op.transientGain;
            A (op.row, op.out) += 1.0;
            if (op.plus >= 0)  A (op.row, op.plus) -= kd;
            if (op.minus >= 0) A (op.row, op.minus) += kd;
            A (op.out, op.row) += 1.0;
        }

        invert();

        // Port definitions: P picks the port voltage out of the solution, N puts the
        // port current back in.
        P.assign ((size_t) (maxPorts * maxDim), 0.0);
        N.assign ((size_t) (maxDim * maxPorts), 0.0);
        int k = 0;

        auto p = [this] (int port, int at, double v) { if (at >= 0) P[(size_t) (port * maxDim + at)] += v; };
        auto n = [this] (int at, int port, double v) { if (at >= 0) N[(size_t) (at * maxPorts + port)] += v; };

        diodePort = k;
        for (auto& d : diodes)
        {
            p (k, d.a, 1.0); p (k, d.b, -1.0);
            n (d.a, k, -1.0); n (d.b, k, 1.0);
            d.vcrit = d.model.emission * std::log (d.model.emission / (1.41421356 * d.model.saturation));
            ++k;
        }

        jfetPort = k;
        for (auto& j : jfets)
        {
            p (k, j.g, 1.0); p (k, j.s, -1.0);
            n (j.g, k, -1.0); n (j.s, k, 1.0);
            ++k;
            p (k, j.d, 1.0); p (k, j.s, -1.0);
            n (j.d, k, -1.0); n (j.s, k, 1.0);
            ++k;
        }

        opampPort = k;
        for (auto& op : opamps)
        {
            const double kd = dc ? op.model.gain : op.transientGain;
            p (k, op.plus, kd); p (k, op.minus, -kd);
            n (op.row, k, -1.0);
            ++k;
        }

        // K = P Inv N, and Inv N, both needed every sample.
        invN.assign ((size_t) (maxDim * maxPorts), 0.0);
        K.assign ((size_t) (maxPorts * maxPorts), 0.0);

        for (int r = 0; r < dim; ++r)
            for (int c = 0; c < ports; ++c)
            {
                double sum = 0.0;
                for (int m = 0; m < dim; ++m)
                    sum += Inv (r, m) * N[(size_t) (m * maxPorts + c)];
                invN[(size_t) (r * maxPorts + c)] = sum;
            }

        for (int r = 0; r < ports; ++r)
            for (int c = 0; c < ports; ++c)
            {
                double sum = 0.0;
                for (int m = 0; m < dim; ++m)
                    sum += P[(size_t) (r * maxDim + m)] * invN[(size_t) (m * maxPorts + c)];
                K[(size_t) (r * maxPorts + c)] = sum;
            }

        // A sparse list of P's nonzero entries makes the per-sample port read-out cheap.
        pList.clear();
        for (int r = 0; r < ports; ++r)
            for (int c = 0; c < dim; ++c)
                if (P[(size_t) (r * maxDim + c)] != 0.0)
                    pList.push_back ({ r, c, P[(size_t) (r * maxDim + c)] });

        for (int i = 0; i < maxPorts; ++i) partner[i] = -1;
        for (int i = 0; i < (int) jfets.size(); ++i)
        {
            partner[jfetPort + 2 * i] = jfetPort + 2 * i + 1;
            partner[jfetPort + 2 * i + 1] = jfetPort + 2 * i;
        }

        if (portVoltage.size() != (size_t) maxPorts) portVoltage.assign ((size_t) maxPorts, 0.0);
    }

    void invert()
    {
        // Gauss-Jordan with partial pivoting on [A | I].
        std::vector<double>& m = work;
        const int w = 2 * dim;
        m.assign ((size_t) (dim * w), 0.0);

        for (int r = 0; r < dim; ++r)
        {
            for (int c = 0; c < dim; ++c) m[(size_t) (r * w + c)] = A (r, c);
            m[(size_t) (r * w + dim + r)] = 1.0;
        }

        for (int c = 0; c < dim; ++c)
        {
            int best = c;
            for (int r = c + 1; r < dim; ++r)
                if (std::abs (m[(size_t) (r * w + c)]) > std::abs (m[(size_t) (best * w + c)])) best = r;

            if (best != c)
                for (int k = 0; k < w; ++k) std::swap (m[(size_t) (c * w + k)], m[(size_t) (best * w + k)]);

            const double pivot = m[(size_t) (c * w + c)];
            jassert (std::abs (pivot) > 1.0e-300);
            const double scale = 1.0 / pivot;
            for (int k = 0; k < w; ++k) m[(size_t) (c * w + k)] *= scale;

            for (int r = 0; r < dim; ++r)
            {
                if (r == c) continue;
                const double f = m[(size_t) (r * w + c)];
                if (f == 0.0) continue;
                for (int k = 0; k < w; ++k) m[(size_t) (r * w + k)] -= f * m[(size_t) (c * w + k)];
            }
        }

        inverseT.assign ((size_t) (maxDim * maxDim), 0.0);

        for (int r = 0; r < dim; ++r)
            for (int c = 0; c < dim; ++c)
            {
                Inv (r, c) = m[(size_t) (r * w + dim + c)];
                inverseT[(size_t) (c * maxDim + r)] = Inv (r, c);
            }
    }

    void rest()
    {
        for (int pass = 0; pass < 6; ++pass)
        {
            solve (true);
            if (lastConverged) break;
        }
    }

    // One time step (or the resting state when dc is true).
    void solve (bool dc)
    {
        double b[maxDim] = {}, z[maxDim];
        for (auto& in : inputs) b[in.row] = in.value;
        for (auto& op : opamps) b[op.row] = op.model.center;

        if (! dc)
        {
            for (auto& c : capacitors)
            {
                const double ieq = c.g * c.v + c.i;
                if (c.a >= 0) b[c.a] += ieq;
                if (c.b >= 0) b[c.b] -= ieq;
            }

            for (auto& op : opamps) b[op.row] += op.history * op.u;
        }

        for (int r = 0; r < dim; ++r) z[r] = 0.0;

        for (int c = 0; c < dim; ++c)
        {
            const double bc = b[c];
            if (bc == 0.0) continue;
            const double* column = inverseT.data() + c * maxDim;
            for (int r = 0; r < dim; ++r) z[r] += column[r] * bc;
        }

        double current[maxPorts] = {};

        if (ports > 0)
        {
            const int np = ports;
            const double* k = K.data();

            // Open-loop port voltages, with the op-amp history added to its port.
            double w0[maxPorts] = {};
            for (auto& e : pList) w0[e.row] += e.value * z[e.col];

            for (size_t i = 0; i < opamps.size(); ++i)
                w0[opampPort + (int) i] += dc ? 0.0 : opamps[i].history * opamps[i].u;

            double w[maxPorts];
            for (int i = 0; i < np; ++i) w[i] = portVoltage[(size_t) i];

            double j[maxPorts], diag[maxPorts], off[maxPorts]; // slopes: own, and from the JFET partner port
            double f[maxPorts];

            // Only the ports whose element is really nonlinear right now take part in the
            // iteration: diodes that are switched in, the transistors, and op-amps near their
            // output limit. The others carry no current, so their voltage follows explicitly.
            int act[maxPorts], na = 0;
            bool active[maxPorts] = {}, forced[maxPorts] = {};
            double norm = 0.0, merit = 0.0;

            auto residual = [&] (double* at)
            {
                evaluate (at, j, diag, off);

                for (int r = 0; r < np; ++r)
                    if (! active[r]) { j[r] = 0.0; diag[r] = 0.0; off[r] = 0.0; }

                for (int r = 0; r < np; ++r)
                {
                    if (active[r]) continue;
                    const double* kr = k + r * maxPorts;
                    double kj = 0.0;
                    for (int q = 0; q < na; ++q) kj += kr[act[q]] * j[act[q]];
                    at[r] = w0[r] + kj;
                }

                double worst = 0.0, squares = 0.0;

                for (int q = 0; q < na; ++q)
                {
                    const int r = act[q];
                    const double* kr = k + r * maxPorts;
                    double kj = 0.0;
                    for (int p = 0; p < na; ++p) kj += kr[act[p]] * j[act[p]];
                    f[r] = at[r] - w0[r] - kj;
                    worst = std::max (worst, std::abs (f[r]));
                    squares += f[r] * f[r];
                }

                merit = squares;
                return worst;
            };

            for (int round = 0; round < 4; ++round)
            {
                na = 0;
                for (int r = 0; r < np; ++r) active[r] = false;

                for (int i = 0; i < (int) diodes.size(); ++i)
                    if (diodes[(size_t) i].on) active[i] = true;

                for (int r = jfetPort; r < opampPort; ++r) active[r] = true;

                for (int i = 0; i < (int) opamps.size(); ++i)
                {
                    const int r = opampPort + i;
                    if (forced[r] || std::abs (w[r]) > 0.55 * opamps[(size_t) i].model.swing) active[r] = true;
                }

                for (int r = 0; r < np; ++r)
                    if (active[r]) act[na++] = r;

                norm = residual (w);
                double meritNow = merit;

                for (int iteration = 0; iteration < (dc ? 400 : 100) && norm >= 2.0e-7; ++iteration)
                {
                    double m[maxPorts][maxPorts + 1];

                    for (int a = 0; a < na; ++a)
                    {
                        const double* kr = k + act[a] * maxPorts;

                        for (int b2 = 0; b2 < na; ++b2)
                        {
                            const int c = act[b2];
                            double s = kr[c] * diag[c];
                            if (partner[c] >= 0) s += kr[partner[c]] * off[c];
                            m[a][b2] = (a == b2 ? 1.0 : 0.0) - s;
                        }

                        m[a][na] = -f[act[a]];
                    }

                    for (int c = 0; c < na; ++c)
                    {
                        int best = c;
                        for (int r = c + 1; r < na; ++r)
                            if (std::abs (m[r][c]) > std::abs (m[best][c])) best = r;

                        if (best != c)
                            for (int q = c; q <= na; ++q) std::swap (m[c][q], m[best][q]);

                        const double pivot = std::abs (m[c][c]) > 1.0e-30 ? m[c][c] : 1.0e-30;

                        for (int r = c + 1; r < na; ++r)
                        {
                            const double ratio = m[r][c] / pivot;
                            for (int q = c; q <= na; ++q) m[r][q] -= ratio * m[c][q];
                        }
                    }

                    double step[maxPorts];
                    for (int r = na - 1; r >= 0; --r)
                    {
                        double sum = m[r][na];
                        for (int c = r + 1; c < na; ++c) sum -= m[r][c] * step[c];
                        step[r] = sum / (std::abs (m[r][r]) > 1.0e-30 ? m[r][r] : 1.0e-30);
                    }

                    // Diodes are limited as SPICE does, the others by a largest step; the whole step
                    // is scaled by the tightest limit so that its direction is kept.
                    double scale = 1.0, allowedStep[maxPorts];

                    for (int a = 0; a < na; ++a)
                    {
                        const int r = act[a];
                        double allowed = step[a];

                        if (r < jfetPort)
                        {
                            const auto& d = diodes[(size_t) r];
                            allowed = limitJunction (w[r] + step[a], w[r], d.model.emission, d.vcrit) - w[r];
                            allowed = std::max (allowed, -1.0);
                        }
                        else
                        {
                            const double bound = r < opampPort ? (dc ? 2.0 : 0.6) : 1.0e3;
                            allowed = clampd (step[a], -bound, bound);
                        }

                        allowedStep[a] = allowed;

                        if (std::abs (step[a]) > 1.0e-12 && std::abs (allowed) < std::abs (step[a]))
                            scale = std::min (scale, std::abs (allowed / step[a]));
                    }

                    // Shorten the step until the residual falls.
                    double lambda = 1.0, trial[maxPorts], trialNorm = norm, trialMerit = merit;
                    bool better = false;

                    for (int attempt = 0; attempt < 14; ++attempt)
                    {
                        for (int r = 0; r < np; ++r) trial[r] = w[r];
                        for (int a = 0; a < na; ++a) trial[act[a]] = w[act[a]] + lambda * scale * step[a];
                        trialNorm = residual (trial);
                        trialMerit = merit;

                        // judged by the sum of squares: Newton's direction always lowers that
                        if (trialMerit < meritNow * (1.0 - 1.0e-4 * lambda) || trialNorm < 2.0e-7) { better = true; break; }
                        lambda *= 0.5;
                    }

                    if (! better)
                    {
                        norm = residual (w); // leave j, f and the slopes at the point we stay on
                        break;
                    }

                    for (int r = 0; r < np; ++r) w[r] = trial[r];
                    norm = trialNorm;
                    meritNow = trialMerit;
                }

                // An op-amp left out of the iteration must really be inside its linear range.
                bool again = false;

                for (int i = 0; i < (int) opamps.size(); ++i)
                {
                    const int r = opampPort + i;

                    if (! active[r] && std::abs (w[r]) > 0.6 * opamps[(size_t) i].model.swing)
                    {
                        forced[r] = true;
                        again = true;
                    }
                }

                if (! again) break;
            }

            const bool converged = norm < 2.0e-7;

            lastConverged = converged;

            // Once converged, the currents from the last evaluation are good to 1e-8 V.
            if (converged)
                for (int i = 0; i < np; ++i) current[i] = j[i];
            else
            {
                ++unconverged;
                evaluate (w, current, diag, off);
                for (int i = 0; i < np; ++i) if (! active[i]) current[i] = 0.0;
            }

            for (int i = 0; i < np; ++i) portVoltage[(size_t) i] = w[i];
        }

        for (int r = 0; r < dim; ++r)
        {
            const double* row = invN.data() + r * maxPorts;
            double sum = z[r];
            for (int c = 0; c < ports; ++c) sum += row[c] * current[c];
            x[(size_t) r] = sum;
        }

        lastDc = dc;
    }

    // Port currents j(w) and their slopes: each port's own, and for the JFET pair the
    // slope of the other port's current with respect to this one.
    void evaluate (const double* w, double* j, double* diag, double* off) const
    {
        for (int i = 0; i < (int) diodes.size(); ++i)
        {
            const auto& d = diodes[(size_t) i];
            const auto& m = d.model;

            if (! d.on) { j[i] = 0.0; diag[i] = 0.0; off[i] = 0.0; continue; }

            const double v = std::min (w[i], d.vcrit + 0.6);

            if (v < -12.0 * m.emission)
            {
                j[i] = -m.saturation + 1.0e-12 * v;
                diag[i] = 1.0e-12;
            }
            else
            {
                const double e = std::exp (v / m.emission);
                j[i] = m.saturation * (e - 1.0) + 1.0e-12 * v;
                diag[i] = m.saturation * e / m.emission + 1.0e-12;
            }

            off[i] = 0.0;
        }

        for (int i = 0; i < (int) jfets.size(); ++i)
        {
            const int k = jfetPort + 2 * i;
            const auto& t = jfets[(size_t) i];
            const auto r = t.isBjt ? t.bjt.evaluate (w[k], w[k + 1]) : t.model.evaluate (w[k], w[k + 1]);
            j[k] = r.j1;       j[k + 1] = r.j2;
            diag[k] = r.d11;   off[k] = r.d21;      // column k: from port k, and port k+1's response
            diag[k + 1] = r.d22; off[k + 1] = r.d12;
        }

        for (int i = 0; i < (int) opamps.size(); ++i)
        {
            const int k = opampPort + i;
            double out, slope;
            limiter (w[k], opamps[(size_t) i].model.swing, out, slope);
            j[k] = w[k] - out; // the part of the output the limiter takes away
            diag[k] = 1.0 - slope;
            off[k] = 0.0;
        }
    }

    void commit()
    {
        for (auto& c : capacitors)
        {
            const double v = voltage (c.a) - voltage (c.b);
            c.i = c.g * v - (c.g * c.v + c.i);
            c.v = v;
        }

        for (auto& op : opamps)
        {
            const double d = voltage (op.plus) - voltage (op.minus);
            const double u = op.history * op.u + op.transientGain * d;
            op.u = clampd (u, -2.0 * op.model.swing, 2.0 * op.model.swing);
        }
    }

    struct Entry { int row, col; double value; };

    std::vector<Resistor> resistors;
    std::vector<Capacitor> capacitors;
    std::vector<Input> inputs;
    std::vector<OpAmp> opamps;
    std::vector<Diode> diodes;
    std::vector<Jfet> jfets;
    std::vector<double> matrix, inverse, inverseT, work, P, N, K, invN, x, portVoltage;
    std::vector<Entry> pList;
    int partner[maxPorts] = {};

    int nodeCount = 0, dim = 0, ports = 0, diodePort = 0, jfetPort = 0, opampPort = 0;
    double h = 1.0 / 192000.0;
    bool stale = false, dcMode = false, lastDc = false, lastConverged = true, innerNodesMade = false;
};
} // namespace tc
