// SPDX-License-Identifier: MIT
//
// Measures the spectrum of the generated pink noise at 44.1 kHz, 48 kHz, and 96 kHz.
//
// For each rate the test generates 60 seconds of noise from a fixed seed and estimates the power
// spectral density with Welch's method (Hann window, 50% overlap). It averages the density in octave
// bands from 20 Hz to 10,240 Hz, fits a line to the band levels on a log frequency axis, and checks:
//   - the slope is -3.01 dB per octave within 0.25 dB,
//   - every band is within 1 dB of the fitted line,
//   - the output RMS is PinkFilter::kOutputRms within 0.5 dB,
//   - two generators with different seeds, as for the left and right channels, are uncorrelated.

#include "pink-filter.h"

#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;

// In-place iterative radix-2 FFT. The size must be a power of two.
void fft(std::vector<std::complex<double>> &a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> w = std::polar(1.0, -2.0 * kPi / static_cast<double>(len));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> wn(1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k) {
                const std::complex<double> u = a[i + k];
                const std::complex<double> v = a[i + k + len / 2] * wn;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                wn *= w;
            }
        }
    }
}

std::vector<float> generate(double sampleRate, uint32_t seed, size_t count) {
    spn::PinkFilter filter;
    filter.design(sampleRate);
    std::vector<float> out(count);
    uint32_t state = seed;
    // Skip the start, where the slowest section has not settled.
    const size_t settle = static_cast<size_t>(sampleRate);
    for (size_t i = 0; i < settle; ++i) filter.process(spn::nextWhite(state));
    for (size_t i = 0; i < count; ++i) out[i] = filter.process(spn::nextWhite(state));
    return out;
}

// Welch's method. Returns the one-sided density for bins 0..size/2; the scale is irrelevant here.
std::vector<double> welch(const std::vector<float> &x, size_t size) {
    std::vector<double> window(size);
    for (size_t i = 0; i < size; ++i) window[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / size);
    std::vector<double> psd(size / 2 + 1, 0.0);
    std::vector<std::complex<double>> buf(size);
    size_t segments = 0;
    for (size_t start = 0; start + size <= x.size(); start += size / 2) {
        for (size_t i = 0; i < size; ++i) buf[i] = x[start + i] * window[i];
        fft(buf);
        for (size_t k = 0; k <= size / 2; ++k) psd[k] += std::norm(buf[k]);
        ++segments;
    }
    for (double &p : psd) p /= static_cast<double>(segments);
    return psd;
}

bool checkRate(double sampleRate) {
    bool ok = true;
    const size_t count = static_cast<size_t>(60.0 * sampleRate);
    const std::vector<float> left = generate(sampleRate, 0x9E3779B9u, count);
    const std::vector<float> right = generate(sampleRate, 0x7F4A7C15u, count);

    // Bins of about 1.5 Hz to 2.9 Hz, so the lowest band from 20 Hz to 40 Hz holds several bins.
    size_t size = 1;
    while (size < static_cast<size_t>(sampleRate / 2.0)) size <<= 1;
    const std::vector<double> psd = welch(left, size);
    const double binHz = sampleRate / static_cast<double>(size);

    std::vector<double> octaves;
    std::vector<double> levels;
    for (double low = 20.0; low * 2.0 <= 10240.0 + 1e-9; low *= 2.0) {
        double sum = 0.0;
        int bins = 0;
        for (size_t k = 1; k < psd.size(); ++k) {
            const double f = static_cast<double>(k) * binHz;
            if (f >= low && f < low * 2.0) {
                sum += psd[k];
                ++bins;
            }
        }
        octaves.push_back(std::log2(low / 20.0));
        levels.push_back(10.0 * std::log10(sum / bins));
    }

    // Least-squares line through the band levels.
    const double n = static_cast<double>(octaves.size());
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (size_t i = 0; i < octaves.size(); ++i) {
        sx += octaves[i];
        sy += levels[i];
        sxx += octaves[i] * octaves[i];
        sxy += octaves[i] * levels[i];
    }
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    const double intercept = (sy - slope * sx) / n;
    const double expected = -10.0 * std::log10(2.0);
    std::printf("%.0f Hz: slope %.3f dB/octave (expected %.3f)\n", sampleRate, slope, expected);
    if (std::fabs(slope - expected) > 0.25) {
        std::printf("  FAIL: slope off by more than 0.25 dB/octave\n");
        ok = false;
    }
    for (size_t i = 0; i < octaves.size(); ++i) {
        const double residual = levels[i] - (intercept + slope * octaves[i]);
        std::printf("  band %6.0f Hz: residual %+.2f dB\n", 20.0 * std::pow(2.0, octaves[i]), residual);
        if (std::fabs(residual) > 1.0) {
            std::printf("  FAIL: band off the line by more than 1 dB\n");
            ok = false;
        }
    }

    double energy = 0.0, cross = 0.0, energyRight = 0.0;
    for (size_t i = 0; i < count; ++i) {
        energy += static_cast<double>(left[i]) * left[i];
        energyRight += static_cast<double>(right[i]) * right[i];
        cross += static_cast<double>(left[i]) * right[i];
    }
    const double rmsDb = 20.0 * std::log10(std::sqrt(energy / count) / spn::PinkFilter::kOutputRms);
    const double correlation = cross / std::sqrt(energy * energyRight);
    std::printf("  RMS %+.2f dB from the target, left-right correlation %.4f\n", rmsDb, correlation);
    if (std::fabs(rmsDb) > 0.5) {
        std::printf("  FAIL: RMS off by more than 0.5 dB\n");
        ok = false;
    }
    if (std::fabs(correlation) > 0.05) {
        std::printf("  FAIL: left and right are correlated\n");
        ok = false;
    }
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    for (double rate : {44100.0, 48000.0, 96000.0}) ok = checkRate(rate) && ok;
    std::printf(ok ? "PASS\n" : "FAIL\n");
    return ok ? 0 : 1;
}
