#pragma once
// The AX DSP's rate conversions, as filters instead of straight lines (hle/ax.cpp).
//
// Voice SRC: the DSP converts a voice to the 32 kHz mix with a 4-tap polyphase filter (64 phases, the
// position's top 6 fraction bits; AXPBSRC keeps 4 history samples for it), in three strengths the game
// picks per voice (AXSetVoiceSrcType). The port drew a straight line between two samples instead: highs
// lost (-2 to -6 dB at 4-10 kHz for a pitched-down voice) and the line's images folded back as grit
// above the voice's own band. The tables here are windowed sinc (Hann over the 4 taps), each phase
// normalized to unity gain; cutoffs at 1, 3/4 and 1/2 of the source's Nyquist.
//
// 32 -> 48 kHz: the device mix goes out at 48 kHz. A straight line between 32 kHz samples (Cemu's
// AXUpsampleLinear32To48) costs 3-4 dB at 10-16 kHz on every sound and leaves images above 16 kHz;
// this is a 72-tap polyphase low-pass (3 phases x 24 taps, Kaiser beta 8, cutoff 15 kHz at 96 kHz):
// flat to 12 kHz, images under -70 dB.
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ax_resample {

constexpr int kPhases = 64;
struct TapTable {
    float c[kPhases][4];
};
// taps on h0..h3 (oldest first); the output point lies between h1 and h2 at `phase / kPhases`
inline TapTable make_taps(double cutoff) {
    TapTable t{};
    const double pi = 3.14159265358979323846;
    for (int p = 0; p < kPhases; ++p) {
        const double f = double(p) / kPhases;
        double h[4], sum = 0;
        for (int k = 0; k < 4; ++k) {
            const double x = double(k - 1) - f;  // -1-f, -f, 1-f, 2-f
            const double w = 0.5 * (1 + std::cos(pi * x / 2));
            const double a = pi * cutoff * x;
            h[k] = (std::fabs(a) < 1e-12 ? 1.0 : std::sin(a) / a) * w;
            sum += h[k];
        }
        for (int k = 0; k < 4; ++k) t.c[p][k] = float(h[k] / sum);
    }
    return t;
}
// strength: 0 the full band (the default), 1 three quarters, 2 half the source's band
inline const TapTable& taps(int strength) {
    static const TapTable t[3] = {make_taps(1.0), make_taps(0.75), make_taps(0.5)};
    return t[strength < 0 || strength > 2 ? 0 : strength];
}

constexpr int kUpTaps = 24;  // per phase
struct UpTable {
    float c[3][kUpTaps];
};
inline double bessel_i0(double x) {
    double sum = 1, term = 1;
    for (int k = 1; k < 40; ++k) {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
    }
    return sum;
}
inline UpTable make_up() {
    constexpr int N = 3 * kUpTaps;
    const double pi = 3.14159265358979323846, beta = 8.0, fc = 15000.0 / 96000.0;
    double h[N];
    for (int j = 0; j < N; ++j) {
        const double m = j - (N - 1) / 2.0, r = 2.0 * j / (N - 1) - 1;
        const double s = std::fabs(m) < 1e-12 ? 2 * fc : std::sin(2 * pi * fc * m) / (pi * m);
        h[j] = s * bessel_i0(beta * std::sqrt(std::fmax(0.0, 1 - r * r))) / bessel_i0(beta);
    }
    UpTable t{};
    for (int p = 0; p < 3; ++p) {
        double sum = 0;
        for (int k = 0; k < kUpTaps; ++k) sum += h[p + 3 * k];
        for (int k = 0; k < kUpTaps; ++k) t.c[p][k] = float(h[p + 3 * k] / sum);
    }
    return t;
}
inline const UpTable& up_table() {
    static const UpTable t = make_up();
    return t;
}
// the last kUpTaps - 1 input samples of a channel (host scratch: cleared on a state load)
struct UpHist {
    float x[kUpTaps - 1];
};
// n input samples at 32 kHz (n even) -> n * 3 / 2 at 48 kHz; each output (int32_t)acc >> shift
inline void upsample(const int32_t* in, int n, int32_t* out, UpHist& hist, int shift) {
    constexpr int H = kUpTaps - 1;
    float buf[H + 256];
    if (n > 256) n = 256;
    std::memcpy(buf, hist.x, sizeof hist.x);
    for (int i = 0; i < n; ++i) buf[H + i] = float(in[i]);
    const UpTable& t = up_table();
    for (int m = 0; m < n * 3 / 2; ++m) {
        const int p = (2 * m) % 3, base = H + (2 * m) / 3;
        float acc = 0;
        for (int k = 0; k < kUpTaps; ++k) acc += t.c[p][k] * buf[base - k];
        acc = std::fmin(std::fmax(acc, -2147483648.0f), 2147483520.0f);
        out[m] = int32_t(std::lrint(acc)) >> shift;  // (rounded: a steady level comes out exactly)
    }
    std::memcpy(hist.x, buf + n, sizeof hist.x);
}

}  // namespace ax_resample
