// Small self-contained complex FFT (radix-2, power-of-two sizes). No JUCE dependency.
// Allocation happens in the constructor only; forward()/inverse() are RT-safe.
#pragma once
#include <complex>
#include <vector>

namespace alignpro {

class FFT {
public:
    explicit FFT(int size);                 ///< size must be a power of two >= 2
    int size() const { return size_; }

    /// Out-of-place complex transforms. `in` and `out` must both hold size() elements and may alias.
    void forward(const std::complex<float>* in, std::complex<float>* out) const;
    /// Inverse transform, scaled by 1/N so inverse(forward(x)) == x.
    void inverse(const std::complex<float>* in, std::complex<float>* out) const;

    /// Convenience: real input of size() samples -> size()/2+1 bins written to `out`.
    /// `scratch` must hold size() complex values.
    void forwardReal(const float* in, std::complex<float>* out, std::complex<float>* scratch) const;

private:
    int size_ = 0;
    int log2Size_ = 0;
    std::vector<int> bitReverse_;
    std::vector<std::complex<float>> twiddles_;
    void transform(std::complex<float>* data, bool inverse) const;
};

} // namespace alignpro
