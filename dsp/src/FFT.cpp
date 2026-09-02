// Radix-2 iterative complex FFT. Tables are built once in the constructor; the transforms
// themselves never allocate, so they are safe to call from any thread after construction.
#include "alignpro/FFT.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace alignpro {

namespace {
constexpr double kTwoPi = 6.283185307179586476925286766559;
}

FFT::FFT(int size) : size_(size)
{
    if (size < 2 || (size & (size - 1)) != 0)
        throw std::invalid_argument("FFT size must be a power of two >= 2");

    log2Size_ = 0;
    while ((1 << log2Size_) < size) ++log2Size_;

    bitReverse_.resize((size_t)size);
    for (int i = 0; i < size; ++i) {
        int r = 0;
        for (int b = 0; b < log2Size_; ++b)
            if (i & (1 << b)) r |= 1 << (log2Size_ - 1 - b);
        bitReverse_[(size_t)i] = r;
    }

    // twiddles_[k] = exp(-2*pi*i*k/N) for k in [0, N/2). Computed in double, stored as float.
    twiddles_.resize((size_t)size / 2);
    for (int k = 0; k < size / 2; ++k) {
        const double a = -kTwoPi * (double)k / (double)size;
        twiddles_[(size_t)k] = std::complex<float>((float)std::cos(a), (float)std::sin(a));
    }
}

void FFT::transform(std::complex<float>* data, bool inverse) const
{
    // In-place bit-reversal permutation.
    for (int i = 0; i < size_; ++i) {
        const int j = bitReverse_[(size_t)i];
        if (j > i) std::swap(data[i], data[j]);
    }

    // Iterative Cooley-Tukey butterflies.
    for (int len = 2; len <= size_; len <<= 1) {
        const int half = len >> 1;
        const int step = size_ / len;
        for (int start = 0; start < size_; start += len) {
            for (int j = 0; j < half; ++j) {
                std::complex<float> w = twiddles_[(size_t)(j * step)];
                if (inverse) w = std::conj(w);
                const std::complex<float> a = data[start + j];
                const std::complex<float> b = data[start + j + half] * w;
                data[start + j]        = a + b;
                data[start + j + half] = a - b;
            }
        }
    }

    if (inverse) {
        const float scale = 1.0f / (float)size_;
        for (int i = 0; i < size_; ++i) data[i] *= scale;
    }
}

void FFT::forward(const std::complex<float>* in, std::complex<float>* out) const
{
    if (in != out) std::copy(in, in + size_, out);
    transform(out, false);
}

void FFT::inverse(const std::complex<float>* in, std::complex<float>* out) const
{
    if (in != out) std::copy(in, in + size_, out);
    transform(out, true);
}

void FFT::forwardReal(const float* in, std::complex<float>* out, std::complex<float>* scratch) const
{
    for (int i = 0; i < size_; ++i) scratch[i] = std::complex<float>(in[i], 0.0f);
    transform(scratch, false);
    std::copy(scratch, scratch + size_ / 2 + 1, out);
}

} // namespace alignpro
