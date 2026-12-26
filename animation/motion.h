#pragma once
#include <cmath>
struct Motion {
    float value{}, velocity{};
    bool step(float goal, double delta, bool animate) {
        if (!animate) {
            value = goal;
            velocity = 0;
            return false;
        }
        float t = float(delta), speed = 25, d = value - goal, k = velocity + speed * d,
              e = std::exp(-speed * t);
        value = goal + (d + k * t) * e;
        velocity = (velocity - speed * k * t) * e;
        if (std::abs(value - goal) < .002f && std::abs(velocity) < .04f) {
            value = goal;
            velocity = 0;
            return false;
        }
        return true;
    }
};
