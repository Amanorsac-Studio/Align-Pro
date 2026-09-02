// Agent A - FFT unit tests.
#include "TestFramework.h"
#include "SyntheticSignals.h"
#include "alignpro/FFT.h"

#include <complex>
#include <vector>

using namespace alignpro;
using cf = std::complex<float>;

TEST_CASE("fft: forward/inverse round trip") {
    const int N = 1024;
    FFT fft(N);
    auto noise = synth::whiteNoise((size_t)N, 3);
    std::vector<cf> x((size_t)N), X((size_t)N), y((size_t)N);
    for (int i = 0; i < N; ++i) x[(size_t)i] = cf(noise[(size_t)i], noise[(size_t)(N - 1 - i)]);
    fft.forward(x.data(), X.data());
    fft.inverse(X.data(), y.data());
    double maxErr = 0.0;
    for (int i = 0; i < N; ++i) maxErr = std::max(maxErr, (double)std::abs(x[(size_t)i] - y[(size_t)i]));
    CHECK(maxErr < 1e-5);

    // In-place (aliased) transforms must give the same answer.
    std::vector<cf> z = x;
    fft.forward(z.data(), z.data());
    for (int i = 0; i < N; ++i) CHECK(std::abs(z[(size_t)i] - X[(size_t)i]) < 1e-4);
}

TEST_CASE("fft: impulse -> flat spectrum") {
    const int N = 256;
    FFT fft(N);
    std::vector<cf> x((size_t)N, cf(0.0f, 0.0f)), X((size_t)N);
    x[0] = cf(1.0f, 0.0f);
    fft.forward(x.data(), X.data());
    for (int k = 0; k < N; ++k) {
        CHECK_NEAR(X[(size_t)k].real(), 1.0, 1e-6);
        CHECK_NEAR(X[(size_t)k].imag(), 0.0, 1e-6);
    }
    // Delayed impulse: unit magnitude, linear phase.
    std::fill(x.begin(), x.end(), cf(0.0f, 0.0f));
    x[3] = cf(1.0f, 0.0f);
    fft.forward(x.data(), X.data());
    for (int k = 0; k < N; ++k) {
        CHECK_NEAR(std::abs(X[(size_t)k]), 1.0, 1e-5);
        const double expected = -2.0 * synth::kPi * 3.0 * k / N;
        const std::complex<double> e = std::polar(1.0, expected);
        CHECK(std::abs(std::complex<double>(X[(size_t)k]) - e) < 1e-4);
    }
}

TEST_CASE("fft: single sinusoid lands in the right bin") {
    const int N = 512, bin = 37;
    FFT fft(N);
    std::vector<float> x((size_t)N);
    for (int i = 0; i < N; ++i) x[(size_t)i] = (float)std::cos(2.0 * synth::kPi * bin * i / N);
    std::vector<cf> X((size_t)N / 2 + 1), scratch((size_t)N);
    fft.forwardReal(x.data(), X.data(), scratch.data());
    for (int k = 0; k <= N / 2; ++k) {
        const double expected = (k == bin) ? N / 2.0 : 0.0;
        CHECK_NEAR(std::abs(X[(size_t)k]), expected, 1e-3);
    }
}

TEST_CASE("fft: matches naive DFT for N=64") {
    const int N = 64;
    FFT fft(N);
    auto a = synth::whiteNoise((size_t)N, 11), b = synth::whiteNoise((size_t)N, 12);
    std::vector<cf> x((size_t)N), X((size_t)N);
    for (int i = 0; i < N; ++i) x[(size_t)i] = cf(a[(size_t)i], b[(size_t)i]);
    fft.forward(x.data(), X.data());
    for (int k = 0; k < N; ++k) {
        std::complex<double> acc(0.0, 0.0);
        for (int n = 0; n < N; ++n)
            acc += std::complex<double>(x[(size_t)n]) * std::polar(1.0, -2.0 * synth::kPi * k * n / N);
        CHECK(std::abs(std::complex<double>(X[(size_t)k]) - acc) < 1e-4);
    }
    // Inverse of the naive spectrum reproduces the input (checks the 1/N scaling).
    std::vector<cf> y((size_t)N);
    fft.inverse(X.data(), y.data());
    for (int n = 0; n < N; ++n) CHECK(std::abs(y[(size_t)n] - x[(size_t)n]) < 1e-5);
}

int main() { return alignpro::test::runAll(); }
