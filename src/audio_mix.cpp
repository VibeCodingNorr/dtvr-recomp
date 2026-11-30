// SPDX-License-Identifier: GPL-3.0-only
#include "audio_mix.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace dtvr {

int16_t softLimit(int sum) {
    constexpr double kRange = 32767.0 - kMixKnee;
    const int magnitude = std::abs(sum);
    if (magnitude <= kMixKnee) return int16_t(sum);
    const double bent = kMixKnee + kRange * std::tanh((magnitude - kMixKnee) / kRange);
    return int16_t(sum < 0 ? -bent : bent);
}

int16_t mixSample(int music, int effects, int voice) {
    return softLimit(music + std::clamp(effects, -32768, 32767) + voice);
}

int scaleLevel(int sample, int percent) {
    return sample * std::clamp(percent, 0, 100) / 100;
}

double gainFactor(double db) {
    return std::isfinite(db) ? std::pow(10.0, std::clamp(db, -60.0, 24.0) / 20.0) : 1.0;
}

int16_t applyGain(double sample, double factor) {
    const double v = std::round(sample * factor);
    return int16_t(std::clamp(v, -32768.0, 32767.0));
}

} // namespace dtvr
