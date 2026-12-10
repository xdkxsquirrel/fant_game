#include "types.hpp"

#include <cmath>

namespace game_core {

float clamp_float(const float value, const float min_value, const float max_value) noexcept {
    if (min_value > max_value) {
        return min_value;
    }
    if (value < min_value) {
        return min_value;
    }
    if (value > max_value) {
        return max_value;
    }
    return value;
}

Vec2f normalize_vec2(const Vec2f& vec) noexcept {
    constexpr float kMinSquaredLength{1.0e-12F};

    if ((!std::isfinite(vec.x)) || (!std::isfinite(vec.y))) {
        return Vec2f{0.0F, 0.0F};
    }

    const float squared_length{(vec.x * vec.x) + (vec.y * vec.y)};
    if ((!std::isfinite(squared_length)) || (squared_length <= kMinSquaredLength)) {
        return Vec2f{0.0F, 0.0F};
    }

    const float length{std::sqrt(squared_length)};
    if ((!std::isfinite(length)) || (length <= 0.0F)) {
        return Vec2f{0.0F, 0.0F};
    }

    return Vec2f{vec.x / length, vec.y / length};
}

}  // namespace game_core
