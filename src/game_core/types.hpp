#ifndef FANT_GAME_GAME_CORE_TYPES_HPP
#define FANT_GAME_GAME_CORE_TYPES_HPP

#include <cstdint>

namespace game_core {

enum class ErrorCode : std::uint8_t {
    Ok = 0U,
    InvalidArgument = 1U,
    BufferFull = 2U
};

struct Vec2f {
    float x{0.0F};
    float y{0.0F};
};

struct RectF {
    float x{0.0F};
    float y{0.0F};
    float width{0.0F};
    float height{0.0F};
};

struct ColorRgba {
    std::uint8_t r{0U};
    std::uint8_t g{0U};
    std::uint8_t b{0U};
    std::uint8_t a{255U};
};

inline constexpr float kFixedTimestepSeconds{1.0F / 60.0F};

[[nodiscard]] float clamp_float(float value, float min_value, float max_value) noexcept;
[[nodiscard]] Vec2f normalize_vec2(const Vec2f& vec) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_TYPES_HPP
