#include "types.hpp"

#include <cmath>

namespace game_core {

/**
 * @brief Clamps a floating-point value to the inclusive range [min_value, max_value].
 *
 * @param value Input value to clamp.
 * @param min_value Inclusive lower bound.
 * @param max_value Inclusive upper bound.
 * @return min_value if min_value > max_value; otherwise value constrained to [min_value, max_value].
 */
float clamp_float(const float value, const float min_value, const float max_value) noexcept {
    // Guard against inverted bounds by deterministically returning the lower-bound parameter.
    if (min_value > max_value) {
        return min_value;
    }

    // Clamp values below the allowed range up to min_value.
    if (value < min_value) {
        return min_value;
    }

    // Clamp values above the allowed range down to max_value.
    if (value > max_value) {
        return max_value;
    }

    // Value already lies within [min_value, max_value], so return it unchanged.
    return value;
}

/**
 * @brief Normalizes a 2D vector to unit length safely using single-precision math.
 *
 * @param vec Input 2D vector to normalize.
 * @return Unit-length vector pointing in vec's direction, or Vec2f{0.0F, 0.0F} when
 *         normalization would divide by zero or involve non-finite values.
 */
Vec2f normalize_vec2(const Vec2f& vec) noexcept {
    // 1.0e-12F corresponds to a vector length of 1.0e-6F: safely above 32-bit float
    // machine epsilon (~1.19e-7F) to prevent near-zero division blowups while still
    // normalizing all meaningful game-space directions.
    constexpr float kMinSquaredLength{1.0e-12F};

    // Reject NaN or +/-Infinity inputs before performing arithmetic on them.
    if ((!std::isfinite(vec.x)) || (!std::isfinite(vec.y))) {
        return Vec2f{0.0F, 0.0F};
    }

    // Compute squared magnitude and guard against both overflow to Infinity and near-zero length.
    const float squared_length{(vec.x * vec.x) + (vec.y * vec.y)};
    if ((!std::isfinite(squared_length)) || (squared_length <= kMinSquaredLength)) {
        return Vec2f{0.0F, 0.0F};
    }

    // Compute single-precision Euclidean length and defensively verify it is valid before dividing.
    const float length{std::sqrt(squared_length)};
    if ((!std::isfinite(length)) || (length <= 0.0F)) {
        return Vec2f{0.0F, 0.0F};
    }

    // Scale both components by the reciprocal magnitude to yield a unit-length vector.
    return Vec2f{vec.x / length, vec.y / length};
}

}  // namespace game_core
