#pragma once

#include "Common.h"
#include "FastMath.h"
#include "SmallSolve.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hammond::dsp {

// Nodal model of the Leslie 122 and 147 power amplifiers with their output
// transformer, the 800 Hz passive crossover and both loudspeakers as its real
// load: 12AU7 driver, push-pull 6550s, shared cathode bias, 0C3 screen dropper and a sagging supply.
//
// Documented values: 150 ohm / 200 uF cathode branch, 415 V plate and 310 V
// screen supply, 105 V regulator drop, the crossover L and C, plate-to-grid
// feedback on the 122 and cathode-winding feedback on the 147. Every other
// value, the transformer, its core saturation, the loudspeaker parameters and
// the valve fits are a reconstruction, not a traced factory schematic. tools/leslie_spice.py holds the same netlist for ngspice.
//
// Each loudspeaker is its voice-coil inductance and resistance in series with
// the cone resonance, so the load the valves see rises at resonance and toward
// the treble. The outputs are the voltage past the inductance, which follows
// the current that pushes the cone.
//
// Trapezoidal capacitors and coupled windings; the four valves are solved
// together by Newton iteration each sample. The iron's magnetising current is
// added from the previous sample's flux. No allocation.
class LeslieCircuit {
public:
    static constexpr std::size_t kMaxNodes = 24;
    static constexpr std::size_t kPorts = 10; // 2 triodes x 2, 2 pentodes x 3
    static constexpr std::size_t kMaxCaps = 16;
    static constexpr std::size_t kMaxWindings = 11;
    static constexpr std::size_t nodes_ = 24; // every node but ground

    struct Output {
        double secondary, treble, bass; // volts
    };

    // sample_rate is the rate step() is called at.
    void prepare(bool model_147, double sample_rate) noexcept {
        build(model_147);
        rate_ = sample_rate;
        solve_operating_point();
        update_matrices();
        reset();
    }

    void set_rate(double sample_rate) noexcept {
        if (sample_rate == rate_) return;
        // Charges and winding currents are physical, so they carry over.
        rate_ = sample_rate;
        update_matrices();
    }

    void reset() noexcept {
        for (std::size_t c = 0; c < cap_count_; ++c) {
            charge_[c] = caps_[c].farads * (at(dc_, caps_[c].a) - at(dc_, caps_[c].b));
            current_[c] = 0.0;
        }
        winding_amps_ = dc_winding_amps_;
        winding_volts_ = {};
        flux_ = 0.0;
        port_ = dc_port_;
        previous_port_ = dc_port_;
    }

    // volts is the signal across the console connector: differential on the 122,
    // single ended on the 147.
    [[nodiscard]] Output step(double volts) noexcept {
        std::array<double, kMaxNodes> rhs = fixed_rhs_;
        if (model_147_) {
            rhs[kIn1] += volts / kSourceOhms;
        } else {
            rhs[kIn1] += 0.5 * volts / kSourceOhms;
            rhs[kIn2] -= 0.5 * volts / kSourceOhms;
        }
        const double k = 2.0 * rate_;
        std::array<double, kMaxCaps> history{};
        for (std::size_t c = 0; c < cap_count_; ++c) {
            history[c] = k * charge_[c] + current_[c];
            inject(rhs.data(), caps_[c].a, caps_[c].b, history[c]);
        }
        std::array<double, kMaxWindings> winding_history{};
        for (std::size_t j = 0; j < winding_count_; ++j) {
            double sum = winding_amps_[j];
            for (std::size_t n = 0; n < winding_count_; ++n) {
                sum += admittance_[j][n] * winding_volts_[n];
            }
            winding_history[j] = sum;
            inject(rhs.data(), windings_[j].b, windings_[j].a, sum);
        }

        // Core saturation: extra magnetising current across one half primary.
        const double b2 = flux_ * flux_ / (kKneeFlux * kKneeFlux);
        const double b4 = b2 * b2;
        inject(rhs.data(), kB, kP1, flux_ / kHalfPrimaryHenries * b4 * b4);

        std::array<double, kMaxNodes> x{};
        for (std::size_t c = 0; c < nodes_; ++c) {
            const double v = rhs[c];
            if (v == 0.0) continue;
            for (std::size_t r = 0; r < nodes_; ++r) x[r] += inverse_columns_[c][r] * v;
        }
        Ports amps{};
        predict_ports();
        solve_ports(x, port_, amps, 40, 5.0e-2);
        for (std::size_t p = 0; p < kPorts; ++p) {
            const double current = amps[p];
            if (current == 0.0) continue;
            for (std::size_t r = 0; r < nodes_; ++r) x[r] += solution_columns_[p][r] * current;
        }

        for (std::size_t c = 0; c < cap_count_; ++c) {
            charge_[c] = caps_[c].farads * (at(x, caps_[c].a) - at(x, caps_[c].b));
            current_[c] = k * charge_[c] - history[c];
        }
        const double primary = at(x, windings_[0].a) - at(x, windings_[0].b);
        flux_ = std::clamp(flux_ + 0.5 * (primary + winding_volts_[0]) / rate_,
                           -kMaxFlux, kMaxFlux);
        for (std::size_t j = 0; j < winding_count_; ++j) {
            winding_volts_[j] = at(x, windings_[j].a) - at(x, windings_[j].b);
        }
        for (std::size_t j = 0; j < winding_count_; ++j) {
            double sum = winding_history[j];
            for (std::size_t n = 0; n < winding_count_; ++n) {
                sum += admittance_[j][n] * winding_volts_[n];
            }
            winding_amps_[j] = sum;
        }
        return {x[kSec], x[kHv] - x[kHorn], x[kWv]};
    }

private:
    enum Node : std::size_t {
        kIn1, kG1, kG2, kKd, kD1, kD2, kO1, kO2, kKo, kP1, kP2, kB, kScreen, kSec, kHorn, kWoof,
        kIn2, kK1, kK2, kFb, kWv, kWm, kHv, kHm, kGround
    };
    static constexpr double kSourceOhms = 10e3;
    static constexpr double kSupply = 455.0;
    static constexpr double kSupplyOhms = 200.0;
    static constexpr double kRegulatorVolts = 105.0;
    static constexpr double kRegulatorOhms = 100.0;
    static constexpr double kHalfPrimaryHenries = 15.0;
    static constexpr double kTurns = 10.155; // half primary to secondary, 6.6k : 16
    static constexpr double kCoupling = 0.998;
    static constexpr double kCathodeRatio = 0.1; // 147 feedback winding / half primary
    // Flux linkage of a half primary (volt seconds) where the iron draws twice
    // its unsaturated current: full power below about 40 Hz reaches it.
    static constexpr double kKneeFlux = 1.4;
    static constexpr double kMaxFlux = 2.5;
    // 15 inch 16 ohm woofer in its cabinet, and the horn compression driver.
    // eddy_ohms is the iron loss across the coil inductance, which stops the
    // impedance rising without limit.
    struct Driver { double coil_henries, eddy_ohms, coil_ohms, ohms, farads, henries; };
    static constexpr Driver kWoofer{1.2e-3, 40.0, 12.5, 60.0, 177e-6, 40e-3};
    static constexpr Driver kHornDriver{0.12e-3, 30.0, 11.0, 10.0, 53e-6, 1.3e-3};

    struct Resistor { std::size_t a, b; double ohms; };
    struct Capacitor { std::size_t a, b; double farads; };
    struct Winding { std::size_t a, b; };
    struct Port { std::size_t electrode, cathode; };

    using Ports = std::array<double, kPorts>;
    using PortMatrix = std::array<Ports, kPorts>;
    using Vector = std::array<double, kMaxNodes>;
    using Matrix = std::array<Vector, kMaxNodes>;

    static double at(const Vector& v, std::size_t n) noexcept { return n == kGround ? 0.0 : v[n]; }
    // Takes a pointer: written like Ao28Circuit's helper, GCC 13 folds the two
    // and then reports the other array's bounds (-Warray-bounds).
    static void inject(double* rhs, std::size_t into, std::size_t out, double amps) noexcept {
        if (into < nodes_) rhs[into] += amps;
        if (out < nodes_) rhs[out] -= amps;
    }
    static void transfer(Matrix& m, std::size_t a, std::size_t b, std::size_t c, std::size_t d,
                         double g) noexcept {
        if (a != kGround && c != kGround) m[a][c] += g;
        if (a != kGround && d != kGround) m[a][d] -= g;
        if (b != kGround && c != kGround) m[b][c] -= g;
        if (b != kGround && d != kGround) m[b][d] += g;
    }

    void build(bool model_147) noexcept {
        model_147_ = model_147;
        resistor_count_ = cap_count_ = winding_count_ = 0;
        const auto r = [&](std::size_t a, std::size_t b, double ohms) noexcept {
            resistors_[resistor_count_++] = {a, b, ohms};
        };
        const auto c = [&](std::size_t a, std::size_t b, double farads) noexcept {
            caps_[cap_count_++] = {a, b, farads};
        };

        // Console input.
        r(kIn1, kGround, kSourceOhms);
        r(kG1, kGround, 1e6);
        r(kG2, kGround, model_147 ? 33e3 : 1e6);
        c(kIn1, kG1, model_147 ? 0.02e-6 : 0.015e-6);
        if (model_147) {
            // Second grid is fed from a divided copy of the first plate.
            c(kD1, kFb, 0.05e-6);
            r(kFb, kG2, 470e3);
        } else {
            r(kIn2, kGround, kSourceOhms);
            r(kIn1, kIn2, 100e3);
            c(kIn2, kG2, 0.015e-6);
            c(kG1, kG2, 0.001e-6);
        }
        // 12AU7 driver.
        r(kKd, kGround, 1.0e3);
        r(kD1, kB, 47e3);
        r(kD2, kB, 47e3);
        c(kD1, kO1, 0.1e-6);
        c(kD2, kO2, 0.1e-6);
        // 6550 pair.
        r(kO1, kGround, 270e3);
        r(kO2, kGround, 270e3);
        r(kKo, kGround, 150.0);
        c(kKo, kGround, 200e-6);
        if (!model_147) {
            r(kP1, kK1, 220e3);
            r(kP2, kK2, 220e3);
            c(kK1, kO1, 0.01e-6);
            c(kK2, kO2, 0.01e-6);
        }
        // Supply.
        c(kB, kGround, 80e-6);
        r(kB, kScreen, kRegulatorOhms);
        c(kScreen, kGround, 10e-6);
        // Winding capacitance of the output transformer, plate to plate.
        c(kP1, kP2, 470.0e-12);
        // Crossover and drivers.
        c(kHorn, kGround, 7.8e-6);
        c(kWoof, kGround, 12.5e-6);
        r(kSec, kHv, kHornDriver.eddy_ohms);
        r(kWoof, kWv, kWoofer.eddy_ohms);
        r(kHv, kHm, kHornDriver.coil_ohms);
        r(kHm, kHorn, kHornDriver.ohms);
        c(kHm, kHorn, kHornDriver.farads);
        r(kWv, kWm, kWoofer.coil_ohms);
        r(kWm, kGround, kWoofer.ohms);
        c(kWm, kGround, kWoofer.farads);

        // Output transformer: two half primaries, secondary and, on the 147,
        // one winding in each output cathode. Node order sets the polarity.
        std::array<double, kMaxWindings> turns{};
        const auto w = [&](std::size_t a, std::size_t b, double ratio) noexcept {
            windings_[winding_count_] = {a, b};
            turns[winding_count_++] = ratio;
        };
        w(kP1, kB, 1.0);
        w(kB, kP2, 1.0);
        w(kSec, kGround, 1.0 / kTurns);
        if (model_147) {
            w(kKo, kK1, kCathodeRatio);
            w(kK2, kKo, kCathodeRatio);
        }
        const std::size_t coupled = winding_count_;
        inductance_ = {};
        for (std::size_t j = 0; j < coupled; ++j) {
            for (std::size_t n = 0; n < coupled; ++n) {
                inductance_[j][n] = kHalfPrimaryHenries * turns[j] * turns[n] *
                                    (j == n ? 1.0 : kCoupling);
            }
        }
        // Uncoupled coils: the crossover, then each driver's own two.
        const auto coil = [&](std::size_t a, std::size_t b, double henries) noexcept {
            inductance_[winding_count_][winding_count_] = henries;
            w(a, b, 0.0);
        };
        coil(kSec, kHorn, 0.0032);
        coil(kSec, kWoof, 0.0052);
        coil(kSec, kHv, kHornDriver.coil_henries);
        coil(kHm, kHorn, kHornDriver.henries);
        coil(kWoof, kWv, kWoofer.coil_henries);
        coil(kWm, kGround, kWoofer.henries);

        const std::size_t k1 = model_147 ? std::size_t{kK1} : std::size_t{kKo};
        const std::size_t k2 = model_147 ? std::size_t{kK2} : std::size_t{kKo};
        ports_ = {{{kG1, kKd}, {kD1, kKd}, {kG2, kKd}, {kD2, kKd},
                   {kO1, k1}, {kP1, k1}, {kScreen, k1},
                   {kO2, k2}, {kP2, k2}, {kScreen, k2}}};
    }

    // Resistors, plus the Norton forms of the supply and the regulator drop.
    // Unused nodes get a leak so that both models share one node list.
    void stamp_static(Matrix& m, Vector& rhs) const noexcept {
        m = {};
        rhs = {};
        for (std::size_t i = 0; i < resistor_count_; ++i) {
            const Resistor& e = resistors_[i];
            transfer(m, e.a, e.b, e.a, e.b, 1.0 / e.ohms);
        }
        for (std::size_t n = 0; n < nodes_; ++n) m[n][n] += 1.0e-9;
        m[kB][kB] += 1.0 / kSupplyOhms;
        rhs[kB] += kSupply / kSupplyOhms;
        inject(rhs.data(), kB, kScreen, kRegulatorVolts / kRegulatorOhms);
    }

    void invert(Matrix m, Matrix& out) const noexcept {
        out = {};
        for (std::size_t i = 0; i < nodes_; ++i) out[i][i] = 1.0;
        for (std::size_t c = 0; c < nodes_; ++c) {
            std::size_t pivot = c;
            for (std::size_t r = c + 1; r < nodes_; ++r) {
                if (std::fabs(m[r][c]) > std::fabs(m[pivot][c])) pivot = r;
            }
            std::swap(m[c], m[pivot]);
            std::swap(out[c], out[pivot]);
            const double scale = 1.0 / m[c][c];
            for (std::size_t k = 0; k < nodes_; ++k) {
                m[c][k] *= scale;
                out[c][k] *= scale;
            }
            for (std::size_t r = 0; r < nodes_; ++r) {
                const double f = m[r][c];
                if (r == c || f == 0.0) continue;
                for (std::size_t k = 0; k < nodes_; ++k) {
                    m[r][k] -= f * m[c][k];
                    out[r][k] -= f * out[c][k];
                }
            }
        }
    }

    // solution_ maps valve currents to node voltages; coupling_ maps them to
    // the valve port voltages.
    void couple(const Matrix& inv) noexcept {
        for (std::size_t r = 0; r < nodes_; ++r) {
            for (std::size_t p = 0; p < kPorts; ++p) {
                solution_[r][p] = inv[r][ports_[p].cathode] - inv[r][ports_[p].electrode];
            }
        }
        for (std::size_t q = 0; q < kPorts; ++q) {
            for (std::size_t p = 0; p < kPorts; ++p) {
                coupling_[q][p] = solution_[ports_[q].electrode][p] - solution_[ports_[q].cathode][p];
            }
        }
    }

    void update_matrices() noexcept {
        Matrix m{};
        stamp_static(m, fixed_rhs_);
        const double k = 2.0 * rate_;
        for (std::size_t c = 0; c < cap_count_; ++c) {
            transfer(m, caps_[c].a, caps_[c].b, caps_[c].a, caps_[c].b, k * caps_[c].farads);
        }
        // admittance_ = inverse(inductance_) / (2 fs)
        auto l = inductance_;
        admittance_ = {};
        for (std::size_t i = 0; i < winding_count_; ++i) admittance_[i][i] = 1.0 / k;
        for (std::size_t c = 0; c < winding_count_; ++c) {
            const double scale = 1.0 / l[c][c];
            for (std::size_t n = 0; n < winding_count_; ++n) {
                l[c][n] *= scale;
                admittance_[c][n] *= scale;
            }
            for (std::size_t r = 0; r < winding_count_; ++r) {
                const double f = l[r][c];
                if (r == c || f == 0.0) continue;
                for (std::size_t n = 0; n < winding_count_; ++n) {
                    l[r][n] -= f * l[c][n];
                    admittance_[r][n] -= f * admittance_[c][n];
                }
            }
        }
        for (std::size_t j = 0; j < winding_count_; ++j) {
            for (std::size_t n = 0; n < winding_count_; ++n) {
                transfer(m, windings_[j].a, windings_[j].b, windings_[n].a, windings_[n].b,
                         admittance_[j][n]);
            }
        }
        Matrix inverse{};
        invert(m, inverse);
        couple(inverse);
        for (std::size_t r = 0; r < kMaxNodes; ++r) {
            for (std::size_t c = 0; c < kMaxNodes; ++c) inverse_columns_[c][r] = inverse[r][c];
            for (std::size_t p = 0; p < kPorts; ++p) solution_columns_[p][r] = solution_[r][p];
        }
    }

    // Straight-line guess from the last two solutions, bounded so that a hard
    // corner cannot throw the guess far.
    void predict_ports() noexcept {
        constexpr Ports kReach{0.5, 20.0, 0.5, 20.0, 2.0, 30.0, 10.0, 2.0, 30.0, 10.0};
        for (std::size_t p = 0; p < kPorts; ++p) {
            const double last = port_[p];
            port_[p] = last + std::clamp(last - previous_port_[p], -kReach[p], kReach[p]);
            previous_port_[p] = last;
        }
    }

    static double softplus(double x, double& slope) noexcept {
        if (x > 30.0) {
            slope = 1.0;
            return x;
        }
        // A cut-off grid is simply off; tiny exponentials would go denormal.
        if (x < -35.0) {
            slope = 0.0;
            return 0.0;
        }
        const double e = fast_exp(x);
        slope = e / (1.0 + e);
        return fast_log1p(e);
    }

    static double grid_current(double vgk, double scale, double& slope) noexcept {
        double s = 0.0;
        const double g = softplus(10.0 * vgk, s) / 10.0;
        const double root = std::sqrt(g);
        slope = 1.5 * scale * root * s;
        return scale * g * root;
    }

    // Koren triode and beam-tetrode laws plus soft grid-current diodes.
    static void valves(const Ports& v, Ports& i, PortMatrix& di) noexcept {
        di = {};
        for (std::size_t g = 0; g < 4; g += 2) { // 12AU7
            constexpr double mu = 21.5, ex = 1.3, kg1 = 1180.0, kp = 84.0, kvb = 300.0;
            const std::size_t p = g + 1;
            const double vpk = std::max(v[p], 1.0e-3);
            i[g] = grid_current(v[g], 6.0e-4, di[g][g]);
            const double q = std::sqrt(kvb + vpk * vpk);
            double s = 0.0;
            const double l = softplus(kp * (1.0 / mu + v[g] / q), s);
            const double e1 = vpk / kp * l;
            i[p] = 0.0;
            if (e1 > 1.0e-12) {
                i[p] = 2.0 * fast_pow(e1, ex) / kg1;
                const double slope = ex * i[p] / e1;
                di[p][g] = slope * vpk * s / q;
                if (v[p] > 1.0e-3) di[p][p] = slope * (l / kp - vpk * vpk * v[g] * s / (q * q * q));
            }
        }
        for (std::size_t g = 4; g < kPorts; g += 3) { // 6550
            constexpr double mu = 7.9, ex = 1.35, kg1 = 890.0, kg2 = 4800.0, kp = 60.0,
                             kvb = 24.0;
            const std::size_t p = g + 1;
            const std::size_t s2 = g + 2;
            // Odd about zero, so the law stays smooth if the plate dips below.
            const double vpk = v[p];
            const double vsk = std::max(v[s2], 1.0);
            i[g] = grid_current(v[g], 2.0e-3, di[g][g]);
            double s = 0.0;
            const double arg = kp * (1.0 / mu + v[g] / vsk);
            const double l = softplus(arg, s);
            const double e1 = vsk / kp * l;
            i[p] = 0.0;
            if (e1 > 1.0e-12) {
                const double base = 2.0 * fast_pow(e1, ex) / kg1;
                const double knee = std::atan(vpk / kvb);
                const double slope = ex * base * knee / e1;
                i[p] = base * knee;
                di[p][g] = slope * s;
                di[p][p] = base / (kvb * (1.0 + vpk * vpk / (kvb * kvb)));
                di[p][s2] = v[s2] > 1.0 ? slope * (l / kp - v[g] * s / vsk) : 0.0;
            }
            const double sum = v[g] + vsk / mu;
            i[s2] = 0.0;
            if (sum > 0.0) {
                i[s2] = fast_pow(sum, ex) / kg2;
                const double slope = ex * i[s2] / sum;
                di[s2][g] = slope;
                di[s2][s2] = v[s2] > 1.0 ? slope / mu : 0.0;
            }
        }
    }

    // jac[r][first..first+N) -= coupling_[r][first..] * di block at first.
    template <std::size_t N>
    void subtract_block(std::size_t r, std::size_t first, const PortMatrix& di,
                        Ports& row) const noexcept {
        for (std::size_t c = 0; c < N; ++c) {
            double sum = 0.0;
            for (std::size_t n = 0; n < N; ++n) {
                sum += coupling_[r][first + n] * di[first + n][first + c];
            }
            row[first + c] -= sum;
        }
    }

    // Solves v = open + K i(v) for the port voltages, starting from v, and
    // returns the valve currents at the solution in amps.
    void solve_ports(const Vector& x, Ports& v, Ports& amps, int iterations,
                     double tolerance) const noexcept {
        Ports open{};
        for (std::size_t p = 0; p < kPorts; ++p) {
            open[p] = x[ports_[p].electrode] - x[ports_[p].cathode];
        }
        // Largest Newton step per port: grids, plates, screens.
        constexpr Ports kStep{1.0, 60.0, 1.0, 60.0, 5.0, 100.0, 50.0, 5.0, 100.0, 50.0};
        for (int it = 0; it < iterations; ++it) {
            Ports i{};
            PortMatrix di{};
            valves(v, i, di);
            PortMatrix jac{};
            Ports f{};
            // di is block diagonal: two triodes, then two tetrodes.
            for (std::size_t r = 0; r < kPorts; ++r) {
                double sum = v[r] - open[r];
                for (std::size_t c = 0; c < kPorts; ++c) sum -= coupling_[r][c] * i[c];
                f[r] = sum;
                jac[r][r] = 1.0;
                subtract_block<2>(r, 0, di, jac[r]);
                subtract_block<2>(r, 2, di, jac[r]);
                subtract_block<3>(r, 4, di, jac[r]);
                subtract_block<3>(r, 7, di, jac[r]);
            }
            // The push-pull transformer couples the pair strongly, so pivot.
            eliminate<kPorts, true>(jac, f, std::make_index_sequence<kPorts>{});
            double worst = 0.0;
            for (std::size_t r = kPorts; r-- > 0;) {
                for (std::size_t c = r + 1; c < kPorts; ++c) f[r] -= jac[r][c] * f[c];
                f[r] /= jac[r][r];
            }
            const Ports before = v;
            for (std::size_t r = 0; r < kPorts; ++r) {
                // Near the tetrode knee the plate steps shrink, as Newton on an
                // arctangent overshoots from the flat side.
                const bool plate = r == 5 || r == 8;
                const double limit = plate ? 12.0 + 0.5 * std::fabs(v[r]) : kStep[r];
                const double d = std::clamp(f[r], -limit, limit);
                v[r] -= d;
                worst = std::max(worst, std::fabs(d));
            }
            if (worst < tolerance || it + 1 == iterations) {
                // The last step is tiny, so follow the slopes instead of
                // evaluating the valves once more.
                for (std::size_t r = 0; r < kPorts; ++r) {
                    double sum = i[r];
                    for (std::size_t c = 0; c < kPorts; ++c) sum += di[r][c] * (v[c] - before[c]);
                    amps[r] = sum;
                }
                return;
            }
        }
    }

    // Capacitors open, windings shorted.
    void solve_operating_point() noexcept {
        Matrix m{};
        Vector rhs{};
        stamp_static(m, rhs);
        constexpr double kShort = 1.0e3;
        for (std::size_t j = 0; j < winding_count_; ++j) {
            transfer(m, windings_[j].a, windings_[j].b, windings_[j].a, windings_[j].b, kShort);
        }
        Matrix inv{};
        invert(m, inv);
        couple(inv);
        Vector x{};
        for (std::size_t r = 0; r < nodes_; ++r) {
            for (std::size_t c = 0; c < nodes_; ++c) x[r] += inv[r][c] * rhs[c];
        }
        dc_port_ = {-4.0, 200.0, -4.0, 200.0, -28.0, 390.0, 285.0, -28.0, 390.0, 285.0};
        Ports i{};
        solve_ports(x, dc_port_, i, 500, 1.0e-10);
        for (std::size_t r = 0; r < nodes_; ++r) {
            for (std::size_t p = 0; p < kPorts; ++p) x[r] += solution_[r][p] * i[p];
        }
        dc_ = x;
        dc_winding_amps_ = {};
        for (std::size_t j = 0; j < winding_count_; ++j) {
            dc_winding_amps_[j] = kShort * (at(x, windings_[j].a) - at(x, windings_[j].b));
        }
    }

    bool model_147_{false};
    double rate_{96000.0};
    std::size_t resistor_count_{0}, cap_count_{0}, winding_count_{0};
    std::array<Resistor, 32> resistors_{};
    std::array<Capacitor, kMaxCaps> caps_{};
    std::array<Winding, kMaxWindings> windings_{};
    std::array<Port, kPorts> ports_{};
    std::array<std::array<double, kMaxWindings>, kMaxWindings> inductance_{};
    std::array<std::array<double, kMaxWindings>, kMaxWindings> admittance_{};
    std::array<double, kMaxCaps> charge_{};
    std::array<double, kMaxCaps> current_{};
    std::array<double, kMaxWindings> winding_amps_{};
    std::array<double, kMaxWindings> winding_volts_{};
    std::array<double, kMaxWindings> dc_winding_amps_{};
    double flux_{0.0};
    Vector dc_{};
    Ports dc_port_{};
    Ports port_{};
    Ports previous_port_{};
    Vector fixed_rhs_{};
    Matrix inverse_columns_{};
    std::array<Vector, kPorts> solution_columns_{};
    std::array<Ports, kMaxNodes> solution_{};
    PortMatrix coupling_{};
};

} // namespace hammond::dsp
