#pragma once

#include "Common.h"
#include "FastMath.h"
#include "SmallSolve.h"
#include "SwellNetwork.h"

namespace hammond::dsp {

// Nodal model of the AO-28 signal path: V4A, the swell network (SwellNetwork.h),
// V4B with C22 feedback, the coupling network with the tone control at full
// treble, and V3B (12BH7) driving the single-ended output transformer T3.
//
// Valve stage values (plate loads, grid leaks, the +1.7 V fixed bias taken from
// V2's cathode, V3B's 1.2k / 30 uF cathode, the C23 and R37-R41 network and the
// supply voltages) follow the traced B-3/C-3 schematic at
// theatreorgans.com/hammond/faq/files/schematics/b3pre-a.pdf, with the volume
// tablet at NORMAL. The swell network follows the same
// schematic; the transformer and the valve fits are a reconstruction.
// tools/ao28_spice.py holds the same netlist for ngspice.
//
// B+ is not stiff. The supply is the AO-28's own, from the same schematic: 6X4,
// 40 uF, R91 900, 40 uF (335 V), R94 || R95 2.35k, 30 uF (290 V), R96 4.7k,
// 10 uF (280 V), with the R97 branch (205 V) off the 335 V node. Only the
// change from the idle current moves the rails, so loud playing sags them and
// they recover over about 0.1 s. The 6X4's source resistance is an estimate,
// and the percussion amplifier's own draw is not modelled. The other shifts
// under drive, V3B's cathode (C26) and grid blocking on C23, are in the
// netlist below.
//
// Capacitors and the inductor use the trapezoidal rule (capacitors in charge
// form, so the swell capacitors may move); the three valves are solved
// together by Newton iteration each sample. The transformer core saturates:
// the extra magnetising current comes from the flux predicted one step ahead.
// No allocation.
class Ao28Circuit {
public:
    static constexpr std::size_t kNodes = 12;
    static constexpr std::size_t kPorts = 6; // vgk, vpk for each of three valves
    static constexpr double kSupply = 280.0;       // V4A and V4B plate loads
    static constexpr double kOutputSupply = 290.0; // V3B, through T3
    static constexpr double kFixedBias = 1.7;      // V4A and V4B cathodes

    // sample_rate is the rate step() is called at.
    void prepare(double sample_rate, double expression = 1.0) noexcept {
        rate_ = sample_rate;
        solve_operating_point();
        set_expression(expression);
        dirty_ = true;
        update_matrices();
        reset();
    }

    void set_rate(double sample_rate) noexcept {
        if (sample_rate == rate_) return;
        // Charges and currents are physical, so they carry over.
        rate_ = sample_rate;
        update_matrices();
    }

    void reset() noexcept {
        for (std::size_t c = 0; c < kCaps; ++c) {
            charge_[c] = farads_[c] * (dc_[kCapNodes[c][0]] - node(dc_, kCapNodes[c][1]));
            current_[c] = 0.0;
        }
        inductor_current_ = dc_inductor_current_;
        inductor_volts_ = dc_[kW] - kOutputSupply;
        flux_ = 0.0;
        port_ = dc_port_;
        previous_port_ = dc_port_;
        rail_ = {};
    }

    // Change of the 280 V and 290 V rails from idle, in volts.
    [[nodiscard]] double supply_shift() const noexcept { return rail_[kB280]; }
    [[nodiscard]] double output_supply_shift() const noexcept { return rail_[kB290]; }

    // 0 = pedal back, 1 = pedal fully down.
    void set_expression(double u) noexcept {
        u = std::clamp(u, 0.0, 1.0);
        if (u == expression_) return;
        expression_ = u;
        farads_[kLoud] = swell::loud_farads(u);
        farads_[kSoft] = swell::soft_farads(u);
        dirty_ = true;
    }

    // Input in volts at the V4A grid resistor, output in volts across the
    // transformer primary (sign follows the input).
    [[nodiscard]] double step(double volts) noexcept {
        if (dirty_ && ++stale_ >= kRefresh) update_matrices();

        std::array<double, kNodes> rhs = fixed_rhs_;
        // The rails move far slower than a sample, so last sample's will do.
        const double shift280 = rail_[kB280];
        const double shift290 = rail_[kB290];
        const double supply280 = kSupply + shift280;
        const double supply290 = kOutputSupply + shift290;
        rhs[kP1] += shift280 / kPlateOhms;
        rhs[kP2] += shift280 / kPlateOhms;
        rhs[kW] += shift290 / kLoadOhms;
        rhs[kG1] += volts / kInputOhms;
        const double k = 2.0 * rate_;
        std::array<double, kCaps> history{};
        for (std::size_t c = 0; c < kCaps; ++c) {
            history[c] = (k * charge_[c] + current_[c]) / divisor_[c];
            add_current(rhs, kCapNodes[c][0], kCapNodes[c][1], history[c]);
        }
        const double gl = 1.0 / (k * kPrimaryHenries);
        const double il_history = inductor_current_ + gl * inductor_volts_;
        const double core = saturation(flux_ + inductor_volts_ / rate_);
        rhs[kW] += gl * shift290 - il_history - core;

        std::array<double, kNodes> x{};
        for (std::size_t c = 0; c < kNodes; ++c) {
            const double v = rhs[c];
            for (std::size_t r = 0; r < kNodes; ++r) x[r] += inverse_columns_[c][r] * v;
        }
        std::array<double, kPorts> amps{};
        predict_ports();
        solve_ports(x, port_, coupling_, 40, 5.0e-3, amps);
        for (std::size_t p = 0; p < kPorts; ++p) {
            const double current = amps[p];
            for (std::size_t r = 0; r < kNodes; ++r) x[r] += solution_columns_[p][r] * current;
        }

        for (std::size_t c = 0; c < kCaps; ++c) {
            // Charge uses the capacitance the matrices were built with.
            const double v = x[kCapNodes[c][0]] - node(x, kCapNodes[c][1]);
            const double branch = k * built_farads_[c] / divisor_[c] * v - history[c];
            charge_[c] = built_farads_[c] * (v - kSeriesOhms[c] * branch);
            current_[c] = branch;
        }
        const double volts_before = inductor_volts_;
        inductor_volts_ = x[kW] - supply290;
        flux_ += (inductor_volts_ + volts_before) / k;
        inductor_current_ = il_history + gl * inductor_volts_;
        const double draw290 = -(inductor_current_ + core + inductor_volts_ / kLoadOhms);
        const double draw280 = (2.0 * supply280 - x[kP1] - x[kP2]) / kPlateOhms;
        update_supply(draw280 - dc_draw280_, draw290 - dc_draw290_);
        return x[kP3] - dc_[kP3] - shift290;
    }

private:
    enum Node : std::size_t {
        kG1, kP1, kA, kN1, kN2, kG2, kP2, kG3, kT, kK3, kP3, kW, kGround
    };
    static constexpr std::size_t kCaps = 12;
    static constexpr std::size_t kLoud = 1;
    static constexpr std::size_t kSoft = 6;
    static constexpr std::array<std::array<std::size_t, 2>, kCaps> kCapNodes{{
        {kP1, kA},       // C16 .033 uF into the swell
        {kA, kG2},       // swell, LOUD stator
        {kA, kN1},       // C18
        {kN1, kN2},      // C20
        {kN1, kGround},  // C19, through R31
        {kN2, kGround},  // C21, through R33
        {kN2, kG2},      // swell, SOFT stator
        {kG3, kG2},      // C22 feedback trimmer
        {kP2, kG3},      // C23 .033 uF
        {kT, kGround},   // C25 .001 uF, tone control
        {kK3, kGround},  // C26 30 uF
        {kP3, kGround},  // winding capacitance
    }};
    static constexpr std::array<double, kCaps> kFarads{
        0.033e-6, swell::kStatorFarads, swell::kC18, swell::kC20, swell::kC19,
        swell::kC21, swell::kStrayFarads, 50e-12, 0.033e-6, 1e-9, 30e-6, 500e-12};
    // Resistor in series with each capacitor, so RC legs need no extra node.
    static constexpr std::array<double, kCaps> kSeriesOhms{
        0.0, 0.0, 0.0, 0.0, swell::kR31, swell::kR33, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    static constexpr double kInputOhms = 47e3;
    static constexpr double kPlateOhms = 330e3; // R29, R36
    static constexpr double kLoadOhms = 15e3;   // reflected load
    enum Rail : std::size_t { kRectifier, kB335, kB290, kB280, kB205, kRails };
    static constexpr double kRectifierOhms = 1200.0;
    static constexpr double kPrimaryHenries = 20.0;
    static constexpr unsigned kRefresh = 16;
    // T3 core: the flux at which it saturates, and the offset left by V3B's
    // standing plate current in the single-ended winding.
    static constexpr double kSaturationFlux = 1.0; // Wb-turns
    static constexpr double kCoreBias = 0.35;

    // Magnetising current beyond flux / inductance.
    static double saturation(double flux) noexcept {
        const double x = std::clamp(flux / kSaturationFlux, -1.5, 1.5);
        const auto seventh = [](double v) noexcept {
            const double v2 = v * v;
            return v2 * v2 * v2 * v;
        };
        constexpr double b = kCoreBias;
        constexpr double b6 = b * b * b * b * b * b;
        return (seventh(x + b) - b6 * b - 7.0 * b6 * x) * kSaturationFlux / kPrimaryHenries;
    }

    struct Valve {
        double mu, ex, kg1, kp, kvb;
        std::size_t grid, plate, cathode;
        double bias; // fixed cathode voltage, for a cathode tied to ground here
    };
    static constexpr std::array<Valve, 3> kValves{{
        {100.0, 1.4, 1060.0, 600.0, 300.0, kG1, kP1, kGround, kFixedBias}, // V4A 12AX7
        {100.0, 1.4, 1060.0, 600.0, 300.0, kG2, kP2, kGround, kFixedBias}, // V4B 12AX7
        {16.8, 1.36, 1300.0, 300.0, 300.0, kG3, kP3, kK3, 0.0},            // V3B 12BH7
    }};

    using Ports = std::array<double, kPorts>;
    using PortMatrix = std::array<Ports, kPorts>;
    using Matrix = std::array<std::array<double, kNodes>, kNodes>;

    static double node(const std::array<double, kNodes>& v, std::size_t n) noexcept {
        return n == kGround ? 0.0 : v[n];
    }
    static void add_current(std::array<double, kNodes>& rhs, std::size_t a, std::size_t b,
                            double amps) noexcept {
        if (a != kGround) rhs[a] += amps;
        if (b != kGround) rhs[b] -= amps;
    }
    static void stamp(Matrix& m, std::size_t a, std::size_t b, double g) noexcept {
        if (a != kGround) m[a][a] += g;
        if (b != kGround) m[b][b] += g;
        if (a != kGround && b != kGround) {
            m[a][b] -= g;
            m[b][a] -= g;
        }
    }

    // Norton form of every resistor, including those tied to the supply.
    static void stamp_resistors(Matrix& m, std::array<double, kNodes>& rhs) noexcept {
        m = {};
        rhs = {};
        struct R { std::size_t a, b; double ohms; };
        constexpr std::array<R, 11> ground{{
            {kG1, kGround, kInputOhms}, {kG1, kGround, 1.8e6},          // R27
            {kA, kN1, swell::kR30}, {kN1, kN2, swell::kR32}, {kN2, kGround, swell::kR34},
            {kG2, kGround, 3.3e6},                                      // R35
            {kG3, kGround, 538.5e3},                                    // R37 || R39, R38
            {kG3, kT, 400e3},                                           // R40 + R41
            {kK3, kGround, 1.2e3},                                      // R42
            {kP3, kW, 500.0}, {kW, kGround, 0.0}}};
        for (const auto& r : ground) {
            if (r.ohms > 0.0) stamp(m, r.a, r.b, 1.0 / r.ohms);
        }
        const auto to_supply = [&](std::size_t n, double ohms, double volts) noexcept {
            m[n][n] += 1.0 / ohms;
            rhs[n] += volts / ohms;
        };
        to_supply(kP1, kPlateOhms, kSupply);       // R29
        to_supply(kP2, kPlateOhms, kSupply);       // R36
        to_supply(kW, kLoadOhms, kOutputSupply);
    }

    static void invert(Matrix m, Matrix& out) noexcept {
        out = {};
        for (std::size_t i = 0; i < kNodes; ++i) out[i][i] = 1.0;
        for (std::size_t c = 0; c < kNodes; ++c) {
            std::size_t pivot = c;
            for (std::size_t r = c + 1; r < kNodes; ++r) {
                if (std::fabs(m[r][c]) > std::fabs(m[pivot][c])) pivot = r;
            }
            std::swap(m[c], m[pivot]);
            std::swap(out[c], out[pivot]);
            const double scale = 1.0 / m[c][c];
            for (std::size_t k = 0; k < kNodes; ++k) {
                m[c][k] *= scale;
                out[c][k] *= scale;
            }
            for (std::size_t r = 0; r < kNodes; ++r) {
                const double f = m[r][c];
                if (r == c || f == 0.0) continue;
                for (std::size_t k = 0; k < kNodes; ++k) {
                    m[r][k] -= f * m[c][k];
                    out[r][k] -= f * out[c][k];
                }
            }
        }
    }

    // solution_ maps valve currents to node voltages; coupling_ maps them to
    // the valve port voltages.
    void couple(const Matrix& inv) noexcept {
        for (std::size_t r = 0; r < kNodes; ++r) {
            for (std::size_t v = 0; v < 3; ++v) {
                const Valve& t = kValves[v];
                // Grid and plate currents leave their node into the cathode.
                const double k = t.cathode == kGround ? 0.0 : inv[r][t.cathode];
                solution_[r][2 * v] = k - inv[r][t.grid];
                solution_[r][2 * v + 1] = k - inv[r][t.plate];
            }
        }
        for (std::size_t p = 0; p < kPorts; ++p) {
            for (std::size_t v = 0; v < 3; ++v) {
                const Valve& t = kValves[v];
                const double k = t.cathode == kGround ? 0.0 : solution_[t.cathode][p];
                coupling_[2 * v][p] = solution_[t.grid][p] - k;
                coupling_[2 * v + 1][p] = solution_[t.plate][p] - k;
            }
        }
    }

    // Extra current drawn from the 280 V and 290 V rails, through the supply.
    void update_supply(double amps280, double amps290) noexcept {
        auto& v = rail_;
        const double r91 = (v[kRectifier] - v[kB335]) / 900.0;
        const double r94 = (v[kB335] - v[kB290]) / 2350.0;
        const double r96 = (v[kB290] - v[kB280]) / 4700.0;
        const double r97 = (v[kB335] - v[kB205]) / 4500.0;
        const double step = 1.0 / rate_;
        v[kRectifier] += step / 40e-6 * (-v[kRectifier] / kRectifierOhms - r91);
        v[kB335] += step / 40e-6 * (r91 - r94 - r97);
        v[kB290] += step / 30e-6 * (r94 - r96 - amps290);
        v[kB280] += step / 10e-6 * (r96 - amps280);
        v[kB205] += step / 50e-6 * (r97 - v[kB205] / 9030.0); // R98-R101
    }

    void update_matrices() noexcept {
        Matrix m{};
        stamp_resistors(m, fixed_rhs_);
        const double k = 2.0 * rate_;
        for (std::size_t c = 0; c < kCaps; ++c) {
            divisor_[c] = 1.0 + k * farads_[c] * kSeriesOhms[c];
            stamp(m, kCapNodes[c][0], kCapNodes[c][1], k * farads_[c] / divisor_[c]);
        }
        stamp(m, kW, kGround, 1.0 / (k * kPrimaryHenries));
        // The inductor returns to the supply.
        fixed_rhs_[kW] += kOutputSupply / (k * kPrimaryHenries);
        built_farads_ = farads_;
        Matrix inverse{};
        invert(m, inverse);
        couple(inverse);
        for (std::size_t r = 0; r < kNodes; ++r) {
            for (std::size_t c = 0; c < kNodes; ++c) inverse_columns_[c][r] = inverse[r][c];
            for (std::size_t p = 0; p < kPorts; ++p) solution_columns_[p][r] = solution_[r][p];
        }
        dirty_ = false;
        stale_ = 0;
    }

    // Straight-line guess from the last two solutions, bounded so that a hard
    // corner cannot throw the guess far.
    void predict_ports() noexcept {
        for (std::size_t p = 0; p < kPorts; ++p) {
            const double reach = (p & 1U) ? 10.0 : 0.25;
            const double last = port_[p];
            port_[p] = last + std::clamp(last - previous_port_[p], -reach, reach);
            previous_port_[p] = last;
        }
    }

    static double softplus(double x, double& slope) noexcept {
        if (x > 30.0) {
            slope = 1.0;
            return x;
        }
        // A grid driven far past cut-off; fast_exp stops being valid at -700.
        if (x < -200.0) {
            slope = 0.0;
            return 0.0;
        }
        const double e = fast_exp(x);
        slope = e / (1.0 + e);
        return fast_log1p(e);
    }

    // Koren plate law plus a soft grid-current diode, with derivatives.
    static void valves(const Ports& v, Ports& i, PortMatrix& di) noexcept {
        for (std::size_t n = 0; n < 3; ++n) {
            const Valve& t = kValves[n];
            const std::size_t g = 2 * n;
            const std::size_t p = g + 1;
            const double vgk = v[g];
            const double vpk = std::max(v[p], 1.0e-3);

            double gs = 0.0;
            const double gp = softplus(10.0 * vgk, gs) / 10.0;
            const double root = std::sqrt(gp);
            i[g] = 6.0e-4 * gp * root;
            di[g][g] = 9.0e-4 * root * gs;
            di[g][p] = 0.0;

            const double q = std::sqrt(t.kvb + vpk * vpk);
            double s = 0.0;
            const double l = softplus(t.kp * (1.0 / t.mu + vgk / q), s);
            const double e1 = vpk / t.kp * l;
            if (e1 > 1.0e-12) {
                i[p] = 2.0 * fast_pow(e1, t.ex) / t.kg1;
                const double slope = t.ex * i[p] / e1;
                const double dg = vpk * s / q;
                const double dp = l / t.kp - vpk * vpk * vgk * s / (q * q * q);
                di[p][g] = slope * dg;
                di[p][p] = v[p] > 1.0e-3 ? slope * dp : 0.0;
            } else {
                i[p] = 0.0;
                di[p][g] = 0.0;
                di[p][p] = 0.0;
            }
        }
    }

    // Solves v = M x + K i(v) for the port voltages, starting from v, and
    // returns the valve currents at the solution in amps.
    static void solve_ports(const std::array<double, kNodes>& x, Ports& v,
                            const PortMatrix& coupling, int iterations,
                            double tolerance, Ports& amps) noexcept {
        Ports open{};
        for (std::size_t n = 0; n < 3; ++n) {
            const Valve& t = kValves[n];
            const double cathode = node(x, t.cathode) + t.bias;
            open[2 * n] = x[t.grid] - cathode;
            open[2 * n + 1] = x[t.plate] - cathode;
        }
        for (int it = 0; it < iterations; ++it) {
            Ports i{};
            PortMatrix di{};
            valves(v, i, di);
            PortMatrix jac{};
            Ports f{};
            for (std::size_t r = 0; r < kPorts; ++r) {
                double sum = v[r] - open[r];
                for (std::size_t c = 0; c < kPorts; ++c) sum -= coupling[r][c] * i[c];
                f[r] = sum;
                for (std::size_t c = 0; c < kPorts; ++c) {
                    const std::size_t base = c & ~std::size_t{1};
                    jac[r][c] = (r == c ? 1.0 : 0.0) - coupling[r][base] * di[base][c] -
                                coupling[r][base + 1] * di[base + 1][c];
                }
            }
            // The Jacobian is diagonally well behaved, so no pivoting.
            eliminate<kPorts, false>(jac, f, std::make_index_sequence<kPorts>{});
            const Ports before = v;
            double worst = 0.0;
            for (std::size_t r = kPorts; r-- > 0;) {
                for (std::size_t c = r + 1; c < kPorts; ++c) f[r] -= jac[r][c] * f[c];
                f[r] /= jac[r][r];
            }
            for (std::size_t r = 0; r < kPorts; ++r) {
                const double max_step = (r & 1U) ? 40.0 : 0.5;
                const double d = std::clamp(f[r], -max_step, max_step);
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

    void solve_operating_point() noexcept {
        Matrix m{};
        std::array<double, kNodes> rhs{};
        stamp_resistors(m, rhs);
        // Capacitors open; the inductor is a short to the supply.
        constexpr double kShort = 1.0e6;
        m[kW][kW] += kShort;
        rhs[kW] += kShort * kOutputSupply;
        Matrix inv{};
        invert(m, inv);
        couple(inv);
        std::array<double, kNodes> x{};
        for (std::size_t r = 0; r < kNodes; ++r) {
            for (std::size_t c = 0; c < kNodes; ++c) x[r] += inv[r][c] * rhs[c];
        }
        dc_port_ = {-1.7, 145.0, -1.7, 145.0, -12.0, 270.0};
        Ports i{};
        solve_ports(x, dc_port_, coupling_, 500, 1.0e-11, i);
        for (std::size_t r = 0; r < kNodes; ++r) {
            for (std::size_t p = 0; p < kPorts; ++p) x[r] += solution_[r][p] * i[p];
        }
        dc_ = x;
        // Current from the plate into node w, less what the reflected load takes.
        dc_inductor_current_ = (x[kP3] - x[kW]) / 500.0 + (kOutputSupply - x[kW]) / 15e3;
        dc_[kW] = kOutputSupply;
        dc_draw290_ = -dc_inductor_current_;
        dc_draw280_ = (2.0 * kSupply - x[kP1] - x[kP2]) / kPlateOhms;
    }

    double rate_{96000.0};
    double expression_{-1.0};
    bool dirty_{true};
    unsigned stale_{0};
    std::array<double, kCaps> farads_{kFarads};
    std::array<double, kCaps> built_farads_{kFarads};
    std::array<double, kCaps> divisor_{};
    std::array<double, kCaps> charge_{};
    std::array<double, kCaps> current_{};
    double inductor_current_{0.0};
    double inductor_volts_{0.0};
    double flux_{0.0};
    double dc_inductor_current_{0.0};
    double dc_draw280_{0.0};
    double dc_draw290_{0.0};
    std::array<double, kRails> rail_{};
    std::array<double, kNodes> dc_{};
    Ports dc_port_{};
    Ports port_{};
    Ports previous_port_{};
    std::array<double, kNodes> fixed_rhs_{};
    Matrix inverse_columns_{};
    std::array<std::array<double, kNodes>, kPorts> solution_columns_{};
    std::array<Ports, kNodes> solution_{};
    PortMatrix coupling_{};
};

} // namespace hammond::dsp
