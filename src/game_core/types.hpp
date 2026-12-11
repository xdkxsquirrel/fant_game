#ifndef FANT_GAME_GAME_CORE_TYPES_HPP
#define FANT_GAME_GAME_CORE_TYPES_HPP

#include <cstdint>

namespace game_core {

/**
 * @brief Explicit error codes returned by game_core APIs in place of C++ exceptions.
 *
 * Backed by std::uint8_t for compact, fixed-width storage. Zero represents
 * success to follow standard status-code conventions.
 */
enum class ErrorCode : std::uint8_t {
    Ok = 0U,               ///< Operation completed without error (0 = standard success code).
    InvalidArgument = 1U,  ///< Caller supplied out-of-range, uninitialized, or invalid input.
    BufferFull = 2U        ///< Fixed-capacity buffer has reached its maximum element count.
};

/**
 * @brief Two-dimensional floating-point vector in screen/world space.
 */
struct Vec2f {
    float x{0.0F};  ///< Horizontal component; defaults to origin (0.0).
    float y{0.0F};  ///< Vertical component; defaults to origin (0.0).
};

/**
 * @brief Axis-aligned 2D rectangle defined by top-left origin and dimensions.
 */
struct RectF {
    float x{0.0F};       ///< Left edge X coordinate; defaults to 0.0.
    float y{0.0F};       ///< Top edge Y coordinate; defaults to 0.0.
    float width{0.0F};   ///< Horizontal extent; defaults to empty (0.0).
    float height{0.0F};  ///< Vertical extent; defaults to empty (0.0).
};

/**
 * @brief 8-bit-per-channel RGBA color value.
 */
struct ColorRgba {
    std::uint8_t r{0U};    ///< Red channel [0, 255]; defaults to 0 (black).
    std::uint8_t g{0U};    ///< Green channel [0, 255]; defaults to 0 (black).
    std::uint8_t b{0U};    ///< Blue channel [0, 255]; defaults to 0 (black).
    // 255U is the maximum 8-bit unsigned value (100% alpha), so default-constructed
    // colors are fully opaque rather than silently invisible when rendered.
    std::uint8_t a{255U};  ///< Alpha channel [0, 255]; defaults to fully opaque (255).
};

// 1/60 s (~16.67 ms) establishes a deterministic 60 Hz simulation step that aligns
// with standard 60 Hz displays and the platform layer's fixed-timestep accumulator.
inline constexpr float kFixedTimestepSeconds{1.0F / 60.0F};

/**
 * @brief Clamps a floating-point value to the inclusive range [min_value, max_value].
 *
 * @param value Input value to clamp.
 * @param min_value Inclusive lower bound.
 * @param max_value Inclusive upper bound.
 * @return min_value if min_value > max_value (inverted bounds); otherwise value clamped
 *         within [min_value, max_value].
 */
[[nodiscard]] float clamp_float(float value, float min_value, float max_value) noexcept;

/**
 * @brief Normalizes a 2D vector to unit length without double promotion or division by zero.
 *
 * @param vec Input 2D vector to normalize.
 * @return Unit-length vector in the same direction as vec, or Vec2f{0.0F, 0.0F} if either
 *         component is non-finite, squared length overflows, or squared length <= 1e-12F.
 */
[[nodiscard]] Vec2f normalize_vec2(const Vec2f& vec) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_TYPES_HPP
