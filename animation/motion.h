#pragma once
#include <cmath>
struct Motion {
    float value{}, velocity{};
    bool step(float goal, double delta, bool animate, float decay = 25, float frequency = 0) {
        if (value == goal && velocity == 0)
            return false;
        if (!animate) {
            value = goal;
            velocity = 0;
            return false;
        }
        // Exact damped oscillator. Keep signed displacement and velocity on reversal.
        float t = float(delta), d = value - goal, e = std::exp(-decay * t);
        float c = frequency ? std::cos(frequency * t) : 1.f;
        float s = frequency ? std::sin(frequency * t) / frequency : t;
        value = goal + e * (d * c + (velocity + decay * d) * s);
        velocity = e * (velocity * c - (decay * velocity + (decay * decay + frequency * frequency) * d) * s);
        if (std::abs(value - goal) < .002f && std::abs(velocity) < .04f) {
            value = goal;
            velocity = 0;
            return false;
        }
        return true;
    }
};
