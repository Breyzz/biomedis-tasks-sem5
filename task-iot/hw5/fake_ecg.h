#pragma once

#include <Arduino.h>
#include <math.h>

// -----------------------------------------------------------------------------
// Deterministic synthetic ECG used in HW2.
// Input  : t in seconds
// Output : ECG-like amplitude
// -----------------------------------------------------------------------------
static inline float fake_ecg(float t)
{
    const float PI_F = 3.14159265358979323846f;
    const float period = 60.0f / 72.0f;  // 72 BPM

    float phase = fmodf(t, period);
    if (phase < 0.0f) phase += period;

    auto gaussian = [phase, period](float fraction, float width, float amp) {
        const float center = fraction * period;
        const float z = (phase - center) / width;
        return amp * expf(-0.5f * z * z);
    };

    const float baseline =
        0.025f * sinf(2.0f * PI_F * 0.33f * t) +
        0.010f * sinf(2.0f * PI_F * 0.10f * t);

    const float p = gaussian(0.18f, 0.030f, +0.12f);
    const float q = gaussian(0.34f, 0.012f, -0.16f);
    const float r = gaussian(0.37f, 0.010f, +1.00f);
    const float s = gaussian(0.40f, 0.014f, -0.28f);
    const float tw = gaussian(0.66f, 0.070f, +0.32f);

    return baseline + p + q + r + s + tw;
}
