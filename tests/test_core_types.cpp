#include "types.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace {

// 1.0e-5F matches the unit-length tolerance specified for Issue #2 and leaves headroom
// for single-precision (float, ~7 decimal digits) rounding across std::sqrt and division.
constexpr float kTolerance{1.0e-5F};

/**
 * @brief Checks whether two single-precision floats agree within an absolute tolerance.
 *
 * @param lhs First value to compare.
 * @param rhs Second value to compare.
 * @param tolerance Maximum allowed absolute difference.
 * @return true if |lhs - rhs| <= tolerance; false otherwise.
 */
[[nodiscard]] bool nearly_equal(const float lhs, const float rhs, const float tolerance) noexcept {
    return std::fabs(lhs - rhs) <= tolerance;
}

/**
 * @brief Evaluates a test assertion and logs a failure message to stderr when false.
 *
 * @param condition Assertion result to validate.
 * @param message Human-readable description printed if condition is false.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* message) noexcept {
    // Report the failing assertion immediately so CTest output pinpoints the broken check.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies default member initialization and contract constants for game_core value types.
 *
 * @return true if all initialization and enum contract checks pass; false otherwise.
 */
[[nodiscard]] bool test_default_initialization() noexcept {
    bool ok{true};

    // Verify Vec2f default-initializes to the origin (0, 0).
    const game_core::Vec2f vec{};
    ok = check(vec.x == 0.0F && vec.y == 0.0F, "Vec2f defaults to (0, 0)") && ok;

    // Verify RectF default-initializes all coordinates and dimensions to zero.
    const game_core::RectF rect{};
    ok = check(
             rect.x == 0.0F && rect.y == 0.0F && rect.width == 0.0F && rect.height == 0.0F,
             "RectF defaults to zeroed fields") &&
         ok;

    // Verify ColorRgba defaults to opaque black (0, 0, 0, 255).
    const game_core::ColorRgba color{};
    ok = check(
             color.r == 0U && color.g == 0U && color.b == 0U && color.a == 255U,
             "ColorRgba defaults to (0, 0, 0, 255)") &&
         ok;

    // Verify the fixed simulation timestep matches 60 Hz (1/60 seconds).
    ok = check(
             nearly_equal(game_core::kFixedTimestepSeconds, 1.0F / 60.0F, kTolerance),
             "kFixedTimestepSeconds equals 1/60") &&
         ok;

    // Verify ErrorCode enumerators keep their documented underlying uint8_t values.
    ok = check(
             static_cast<std::uint8_t>(game_core::ErrorCode::Ok) == 0U &&
                 static_cast<std::uint8_t>(game_core::ErrorCode::InvalidArgument) == 1U &&
                 static_cast<std::uint8_t>(game_core::ErrorCode::BufferFull) == 2U,
             "ErrorCode underlying values match contract") &&
         ok;

    return ok;
}

/**
 * @brief Verifies clamp_float across below-min, in-range, above-max, boundary, and inverted inputs.
 *
 * @return true if all clamp_float assertions pass; false otherwise.
 */
[[nodiscard]] bool test_clamp_float() noexcept {
    bool ok{true};

    // Verify values below min, inside [min, max], and above max clamp appropriately.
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

    // Verify values sitting exactly on the inclusive endpoints are preserved.
    ok = check(
             nearly_equal(game_core::clamp_float(0.0F, 0.0F, 10.0F), 0.0F, kTolerance),
             "clamp_float handles exact min boundary") &&
         ok;
    ok = check(
             nearly_equal(game_core::clamp_float(10.0F, 0.0F, 10.0F), 10.0F, kTolerance),
             "clamp_float handles exact max boundary") &&
         ok;

    // Verify inverted bounds (min_value > max_value) return min_value per specification.
    ok = check(
             nearly_equal(game_core::clamp_float(5.0F, 10.0F, 2.0F), 10.0F, kTolerance),
             "clamp_float returns min_value on inverted bounds") &&
         ok;

    return ok;
}

/**
 * @brief Verifies normalize_vec2 for degenerate, non-finite, overflowing, cardinal, and diagonal vectors.
 *
 * @return true if all normalize_vec2 assertions pass; false otherwise.
 */
[[nodiscard]] bool test_normalize_vec2() noexcept {
    bool ok{true};

    // Verify the exact zero vector safely returns (0, 0) instead of dividing by zero.
    const game_core::Vec2f zero_norm{game_core::normalize_vec2(game_core::Vec2f{0.0F, 0.0F})};
    ok = check(zero_norm.x == 0.0F && zero_norm.y == 0.0F, "normalize_vec2 zero vector") && ok;

    // 1.0e-7F has squared length 1.0e-14F, strictly below kMinSquaredLength (1.0e-12F),
    // exercising the near-zero cutoff guard.
    constexpr float kSubEpsilonComponent{1.0e-7F};
    const game_core::Vec2f tiny_norm{
        game_core::normalize_vec2(game_core::Vec2f{kSubEpsilonComponent, 0.0F})};
    ok = check(tiny_norm.x == 0.0F && tiny_norm.y == 0.0F, "normalize_vec2 below epsilon") && ok;

    // Verify NaN and Infinity components are rejected cleanly with (0, 0).
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};
    const float inf_val{std::numeric_limits<float>::infinity()};
    const game_core::Vec2f nan_norm{game_core::normalize_vec2(game_core::Vec2f{nan_val, 1.0F})};
    ok = check(nan_norm.x == 0.0F && nan_norm.y == 0.0F, "normalize_vec2 NaN input") && ok;

    const game_core::Vec2f inf_norm{game_core::normalize_vec2(game_core::Vec2f{1.0F, inf_val})};
    ok = check(inf_norm.x == 0.0F && inf_norm.y == 0.0F, "normalize_vec2 Inf input") && ok;

    // 1.0e30F is finite on its own, but squaring it produces 1.0e60F (> FLT_MAX ~3.4e38F),
    // which overflows to Infinity and tests the squared-length finiteness guard.
    constexpr float kOverflowComponent{1.0e30F};
    const game_core::Vec2f overflow_norm{
        game_core::normalize_vec2(game_core::Vec2f{kOverflowComponent, kOverflowComponent})};
    ok = check(
             overflow_norm.x == 0.0F && overflow_norm.y == 0.0F,
             "normalize_vec2 squared-length overflow") &&
         ok;

    // Verify axis-aligned cardinal vectors normalize to exact unit basis vectors.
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

    // Verify the 45-degree diagonal (1, 1) normalizes to unit length with components 1/sqrt(2).
    const game_core::Vec2f diag{game_core::normalize_vec2(game_core::Vec2f{1.0F, 1.0F})};
    const float diag_len{std::sqrt((diag.x * diag.x) + (diag.y * diag.y))};
    // Exact expected component magnitude for a normalized (1, 1) diagonal vector.
    const float inv_sqrt2{1.0F / std::sqrt(2.0F)};
    ok = check(
             nearly_equal(diag_len, 1.0F, kTolerance) &&
                 nearly_equal(diag.x, inv_sqrt2, kTolerance) &&
                 nearly_equal(diag.y, inv_sqrt2, kTolerance),
             "normalize_vec2 diagonal (1, 1) has unit length") &&
         ok;

    // (-3, 4) is a 3-4-5 Pythagorean triple whose exact Euclidean length is 5.0F,
    // yielding clean expected unit components (-0.6, 0.8).
    const game_core::Vec2f pythag{game_core::normalize_vec2(game_core::Vec2f{-3.0F, 4.0F})};
    ok = check(
             nearly_equal(pythag.x, -0.6F, kTolerance) && nearly_equal(pythag.y, 0.8F, kTolerance),
             "normalize_vec2 (-3, 4) equals (-0.6, 0.8)") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_core_types CTest suite.
 *
 * @return 0 if all test groups succeed; 1 if any assertion fails.
 */
int main() {
    // Execute every test group (evaluating each before combining so all failures print).
    bool all_ok{true};
    all_ok = test_default_initialization() && all_ok;
    all_ok = test_clamp_float() && all_ok;
    all_ok = test_normalize_vec2() && all_ok;
    return all_ok ? 0 : 1;
}
