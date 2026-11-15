// SPDX-License-Identifier: MIT
//
// Pink noise from white noise, for any sample rate.
//
// A pink spectrum falls by 3 dB per octave. A chain of first-order sections approximates it: each section
// has a real pole and, half a step above it, a real zero, and the steps are equally spaced on a log
// frequency axis. Between a pole and the next zero the slope is -6 dB per octave, and between a zero and
// the next pole it is 0 dB, so the average slope is -3 dB per octave.
//
// The pole and zero frequencies are fixed in hertz, and the coefficients are computed from the sample
// rate with the matched z-transform, so the spectrum stays the same at 44.1 kHz, 48 kHz, 96 kHz and other
// rates. Fixed coefficients, such as those of Paul Kellet's well-known filter, are designed for one sample
// rate, and at other rates the corner frequencies move with the rate.
#pragma once

#include <cmath>
#include <cstdint>

namespace spn {

// xorshift32: uniform values in [-1, 1). The state must not be zero.
inline float nextWhite(uint32_t &s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return static_cast<float>(static_cast<int32_t>(s)) * (1.0f / 2147483648.0f);
}

class PinkFilter {
  public:
    // The spectrum is pink from about kLowestPoleHz upward. Below that it turns flat, so the output
    // has no unbounded energy near 0 Hz.
    static constexpr double kLowestPoleHz = 5.0;
    // Each step is half a decade: a pole, then a zero a quarter decade above it.
    static constexpr double kStepDecades = 0.5;
    // Poles above this fraction of the sample rate would sit too close to the Nyquist frequency.
    static constexpr double kHighestPoleRatio = 0.45;
    static constexpr int kMaxSections = 16;
    // The output RMS for a white input that is uniform in [-1, 1). A peak-to-RMS ratio of about 5 is
    // usual for pink noise, so peaks seldom pass 1.0 at the full volume.
    static constexpr double kOutputRms = 0.2;

    // Called outside the audio thread. Computes the coefficients and the output gain for the sample rate.
    void design(double sampleRate) {
        constexpr double kPi = 3.14159265358979323846;
        sections_ = 0;
        for (int k = 0; k < kMaxSections; ++k) {
            const double poleHz = kLowestPoleHz * std::pow(10.0, k * kStepDecades);
            if (poleHz > kHighestPoleRatio * sampleRate) break;
            const double zeroHz = poleHz * std::pow(10.0, kStepDecades / 2.0);
            pole_[k] = std::exp(-2.0 * kPi * poleHz / sampleRate);
            zero_[k] = std::exp(-2.0 * kPi * zeroHz / sampleRate);
            ++sections_;
        }

        // The power gain of the chain is the energy of its impulse response. The slowest section decays
        // with a time constant of sampleRate / (2 pi kLowestPoleHz) samples; 40 time constants leave a
        // remainder far below the precision of float.
        reset();
        gain_ = 1.0;
        const double tau = sampleRate / (2.0 * kPi * kLowestPoleHz);
        const long length = static_cast<long>(40.0 * tau) + 1;
        double energy = 0.0;
        for (long n = 0; n < length; ++n) {
            const double y = step(n == 0 ? 1.0 : 0.0);
            energy += y * y;
        }
        // A uniform input in [-1, 1) has a variance of 1/3.
        gain_ = kOutputRms / std::sqrt(energy / 3.0);
        reset();
    }

    void reset() {
        for (int k = 0; k < kMaxSections; ++k) {
            x1_[k] = 0.0;
            y1_[k] = 0.0;
        }
    }

    float process(float white) { return static_cast<float>(step(white)); }

    int sections() const { return sections_; }

  private:
    // Double precision keeps the sections with poles close to 1 accurate at high sample rates.
    double step(double x) {
        for (int k = 0; k < sections_; ++k) {
            const double y = x - zero_[k] * x1_[k] + pole_[k] * y1_[k];
            x1_[k] = x;
            y1_[k] = y;
            x = y;
        }
        return x * gain_;
    }

    int sections_ = 0;
    double gain_ = 1.0;
    double pole_[kMaxSections] = {};
    double zero_[kMaxSections] = {};
    double x1_[kMaxSections] = {};
    double y1_[kMaxSections] = {};
};

} // namespace spn
