#include "types.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace {

constexpr float kTolerance{1.0e-5F};

[[nodiscard]] bool nearly_equal(const float lhs, const float rhs, const float tolerance) noexcept {
    return std::fabs(lhs - rhs) <= tolerance;
}

[[nodiscard]] bool check(const bool condition, const char* message) noexcept {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

[[nodiscard]] bool test_default_initialization() noexcept {
    bool ok{true};

    const game_core::Vec2f vec{};
    ok = check(vec.x == 0.0F && vec.y == 0.0F, "Vec2f defaults to (0, 0)") && ok;

    const game_core::RectF rect{};
    ok = check(
             rect.x == 0.0F && rect.y == 0.0F && rect.width == 0.0F && rect.height == 0.0F,
             "RectF defaults to zeroed fields") &&
         ok;

    const game_core::ColorRgba color{};
    ok = check(
             color.r == 0U && color.g == 0U && color.b == 0U && color.a == 255U,
             "ColorRgba defaults to (0, 0, 0, 255)") &&
         ok;

    ok = check(
             nearly_equal(game_core::kFixedTimestepSeconds, 1.0F / 60.0F, kTolerance),
             "kFixedTimestepSeconds equals 1/60") &&
         ok;

    ok = check(
             static_cast<std::uint8_t>(game_core::ErrorCode::Ok) == 0U &&
                 static_cast<std::uint8_t>(game_core::ErrorCode::InvalidArgument) == 1U &&
                 static_cast<std::uint8_t>(game_core::ErrorCode::BufferFull) == 2U,
             "ErrorCode underlying values match contract") &&
         ok;

    return ok;
}

[[nodiscard]] bool test_clamp_float() noexcept {
    bool ok{true};

    ok = check(
             nearly_equal(game_core::clamp_float(-5.0F, 0.0F, 10.0F), 0.0F, kTolerance),
             "clamp_float clamps below min") &&
         ok;
    ok = check(
             nearly_equal(game_core::clamp_float(4.25F, 0.0F, 10.0F), 4.25F, kTolerance),
             "clamp_float preserves in-range value") &&
         ok;
    ok = check(
             nearly_equal(game_core::clamp_float(15.0F, 0.0F, 10.0F), 10.0F, kTolerance),
             "clamp_float clamps above max") &&
         ok;
    ok = check(
             nearly_equal(game_core::clamp_float(0.0F, 0.0F, 10.0F), 0.0F, kTolerance),
             "clamp_float handles exact min boundary") &&
         ok;
    ok = check(
             nearly_equal(game_core::clamp_float(10.0F, 0.0F, 10.0F), 10.0F, kTolerance),
             "clamp_float handles exact max boundary") &&
         ok;
    ok = check(
             nearly_equal(game_core::clamp_float(5.0F, 10.0F, 2.0F), 10.0F, kTolerance),
             "clamp_float returns min_value on inverted bounds") &&
         ok;

    return ok;
}

[[nodiscard]] bool test_normalize_vec2() noexcept {
    bool ok{true};

    const game_core::Vec2f zero_norm{game_core::normalize_vec2(game_core::Vec2f{0.0F, 0.0F})};
    ok = check(zero_norm.x == 0.0F && zero_norm.y == 0.0F, "normalize_vec2 zero vector") && ok;

    const game_core::Vec2f tiny_norm{game_core::normalize_vec2(game_core::Vec2f{1.0e-7F, 0.0F})};
    ok = check(tiny_norm.x == 0.0F && tiny_norm.y == 0.0F, "normalize_vec2 below epsilon") && ok;

    const float nan_val{std::numeric_limits<float>::quiet_NaN()};
    const float inf_val{std::numeric_limits<float>::infinity()};
    const game_core::Vec2f nan_norm{game_core::normalize_vec2(game_core::Vec2f{nan_val, 1.0F})};
    ok = check(nan_norm.x == 0.0F && nan_norm.y == 0.0F, "normalize_vec2 NaN input") && ok;

    const game_core::Vec2f inf_norm{game_core::normalize_vec2(game_core::Vec2f{1.0F, inf_val})};
    ok = check(inf_norm.x == 0.0F && inf_norm.y == 0.0F, "normalize_vec2 Inf input") && ok;

    const game_core::Vec2f overflow_norm{
        game_core::normalize_vec2(game_core::Vec2f{1.0e30F, 1.0e30F})};
    ok = check(
             overflow_norm.x == 0.0F && overflow_norm.y == 0.0F,
             "normalize_vec2 squared-length overflow") &&
         ok;

    const game_core::Vec2f east{game_core::normalize_vec2(game_core::Vec2f{5.0F, 0.0F})};
    ok = check(
             nearly_equal(east.x, 1.0F, kTolerance) && nearly_equal(east.y, 0.0F, kTolerance),
             "normalize_vec2 positive X cardinal") &&
         ok;

    const game_core::Vec2f north{game_core::normalize_vec2(game_core::Vec2f{0.0F, -3.5F})};
    ok = check(
             nearly_equal(north.x, 0.0F, kTolerance) && nearly_equal(north.y, -1.0F, kTolerance),
             "normalize_vec2 negative Y cardinal") &&
         ok;

    const game_core::Vec2f diag{game_core::normalize_vec2(game_core::Vec2f{1.0F, 1.0F})};
    const float diag_len{std::sqrt((diag.x * diag.x) + (diag.y * diag.y))};
    const float inv_sqrt2{1.0F / std::sqrt(2.0F)};
    ok = check(
             nearly_equal(diag_len, 1.0F, kTolerance) &&
                 nearly_equal(diag.x, inv_sqrt2, kTolerance) &&
                 nearly_equal(diag.y, inv_sqrt2, kTolerance),
             "normalize_vec2 diagonal (1, 1) has unit length") &&
         ok;

    const game_core::Vec2f pythag{game_core::normalize_vec2(game_core::Vec2f{-3.0F, 4.0F})};
    ok = check(
             nearly_equal(pythag.x, -0.6F, kTolerance) && nearly_equal(pythag.y, 0.8F, kTolerance),
             "normalize_vec2 (-3, 4) equals (-0.6, 0.8)") &&
         ok;

    return ok;
}

}  // namespace

int main() {
    bool all_ok{true};
    all_ok = test_default_initialization() && all_ok;
    all_ok = test_clamp_float() && all_ok;
    all_ok = test_normalize_vec2() && all_ok;
    return all_ok ? 0 : 1;
}
