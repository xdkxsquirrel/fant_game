#include "input_frame.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <type_traits>

// Compile-time contract verification: InputFrame must stay trivially copyable and non-empty
// so it can be passed across the platform/core boundary by value without heap state.
static_assert(
    std::is_trivially_copyable<game_core::InputFrame>::value,
    "InputFrame must be trivially copyable");
static_assert(sizeof(game_core::InputFrame) > 0U, "InputFrame must have fixed non-zero size");
static_assert(game_core::kSkillSlotCount == 4U, "Starter skill hotbar must expose 4 slots");

namespace {

// 1.0e-5F accommodates single-precision (float, ~7 decimal digits) rounding across
// std::sqrt and division when comparing normalized diagonal components.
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
 * @brief Evaluates a test assertion and prints a diagnostic to stderr on failure.
 *
 * @param condition Assertion result to verify.
 * @param message Human-readable description logged if condition is false.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* message) noexcept {
    // Emit a clear failure line immediately so CTest output identifies the failing check.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies default-constructed InputFrame values, validation result, and idle direction.
 *
 * @return true if all default-state assertions pass; false otherwise.
 */
[[nodiscard]] bool test_default_input_frame() noexcept {
    bool ok{true};

    // Verify all boolean flags default to false and timing/3D/viewport fields match defaults.
    const game_core::InputFrame input{};
    bool all_skills_false{true};
    // Inspect every starter skill slot (0..3) to ensure held and pressed flags default to false.
    for (const bool held : input.skill_held) {
        if (held) {
            all_skills_false = false;
        }
    }
    for (const bool pressed : input.skill_pressed) {
        if (pressed) {
            all_skills_false = false;
        }
    }
    ok = check(
             !input.move_up && !input.move_down && !input.move_left && !input.move_right &&
                 !input.action_primary && !input.quit_requested && !input.mouse_left_held &&
                 !input.mouse_right_held && !input.jump_held && !input.jump_pressed &&
                 !input.sprint_held && !input.crosshair_cam_active && all_skills_false,
             "Default InputFrame flags, skills 1-4, and crosshair_cam_active are all false") &&
         ok;
    ok = check(input.tick_index == 0ULL, "Default InputFrame tick_index is 0") && ok;
    ok = check(
             nearly_equal(input.dt_seconds, game_core::kFixedTimestepSeconds, kTolerance) &&
                 input.look_delta_x == 0.0F && input.look_delta_y == 0.0F &&
                 input.zoom_delta == 0.0F,
             "Default InputFrame dt_seconds and analog look/zoom deltas match defaults") &&
         ok;
    ok = check(
             input.viewport_width == game_core::kDefaultViewportWidth &&
                 input.viewport_height == game_core::kDefaultViewportHeight,
             "Default InputFrame viewport dimensions default to 1280x720") &&
         ok;

    // Verify default InputFrame passes validation and yields zero movement direction.
    ok = check(
             game_core::validate_input_frame(input) == game_core::ErrorCode::Ok,
             "Default InputFrame validates as ErrorCode::Ok") &&
         ok;

    const game_core::Vec2f dir{game_core::compute_move_direction(input)};
    ok = check(dir.x == 0.0F && dir.y == 0.0F, "Default InputFrame produces (0, 0) direction") &&
         ok;

    return ok;
}

/**
 * @brief Verifies validate_input_frame across valid boundaries and invalid dt_seconds cases.
 *
 * @return true if all timestep validation assertions pass; false otherwise.
 */
[[nodiscard]] bool test_validate_input_frame_timing() noexcept {
    bool ok{true};

    // Verify exact upper boundary (dt_seconds == kMaxDeltaSeconds) is accepted.
    game_core::InputFrame max_dt{};
    max_dt.dt_seconds = game_core::kMaxDeltaSeconds;
    ok = check(
             game_core::validate_input_frame(max_dt) == game_core::ErrorCode::Ok,
             "dt_seconds == kMaxDeltaSeconds is valid") &&
         ok;

    // 1.0e-4F (0.1 ms) exercises a small strictly positive timestep well below 60 Hz.
    constexpr float kSmallPositiveDt{1.0e-4F};
    game_core::InputFrame small_dt{};
    small_dt.dt_seconds = kSmallPositiveDt;
    ok = check(
             game_core::validate_input_frame(small_dt) == game_core::ErrorCode::Ok,
             "Small positive dt_seconds is valid") &&
         ok;

    // Verify zero dt_seconds is rejected.
    game_core::InputFrame zero_dt{};
    zero_dt.dt_seconds = 0.0F;
    ok = check(
             game_core::validate_input_frame(zero_dt) == game_core::ErrorCode::InvalidArgument,
             "Zero dt_seconds returns InvalidArgument") &&
         ok;

    // -0.016F (~-1/60 s) tests rejection of negative elapsed frame time.
    constexpr float kNegativeDt{-0.016F};
    game_core::InputFrame neg_dt{};
    neg_dt.dt_seconds = kNegativeDt;
    ok = check(
             game_core::validate_input_frame(neg_dt) == game_core::ErrorCode::InvalidArgument,
             "Negative dt_seconds returns InvalidArgument") &&
         ok;

    // Verify NaN and +/-Infinity timesteps are rejected.
    game_core::InputFrame nan_dt{};
    nan_dt.dt_seconds = std::numeric_limits<float>::quiet_NaN();
    ok = check(
             game_core::validate_input_frame(nan_dt) == game_core::ErrorCode::InvalidArgument,
             "NaN dt_seconds returns InvalidArgument") &&
         ok;

    game_core::InputFrame pos_inf_dt{};
    pos_inf_dt.dt_seconds = std::numeric_limits<float>::infinity();
    ok = check(
             game_core::validate_input_frame(pos_inf_dt) == game_core::ErrorCode::InvalidArgument,
             "+Inf dt_seconds returns InvalidArgument") &&
         ok;

    game_core::InputFrame neg_inf_dt{};
    neg_inf_dt.dt_seconds = -std::numeric_limits<float>::infinity();
    ok = check(
             game_core::validate_input_frame(neg_inf_dt) == game_core::ErrorCode::InvalidArgument,
             "-Inf dt_seconds returns InvalidArgument") &&
         ok;

    // 0.001F (1 ms) above kMaxDeltaSeconds tests strict enforcement of the upper clamp.
    constexpr float kOverMaxMargin{0.001F};
    game_core::InputFrame over_max_dt{};
    over_max_dt.dt_seconds = game_core::kMaxDeltaSeconds + kOverMaxMargin;
    ok = check(
             game_core::validate_input_frame(over_max_dt) == game_core::ErrorCode::InvalidArgument,
             "dt_seconds > kMaxDeltaSeconds returns InvalidArgument") &&
         ok;

    return ok;
}

/**
 * @brief Verifies validate_input_frame guards on look deltas, zoom delta, and viewport bounds.
 *
 * @return true if all 3D input validation checks pass; false otherwise.
 */
[[nodiscard]] bool test_validate_input_frame_3d_fields() noexcept {
    bool ok{true};
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};
    const float inf_val{std::numeric_limits<float>::infinity()};

    // Reject non-finite look_delta_x, look_delta_y, and zoom_delta.
    game_core::InputFrame bad_look_x{};
    bad_look_x.look_delta_x = nan_val;
    ok = check(
             game_core::validate_input_frame(bad_look_x) == game_core::ErrorCode::InvalidArgument,
             "NaN look_delta_x returns InvalidArgument") &&
         ok;

    game_core::InputFrame bad_look_y{};
    bad_look_y.look_delta_y = inf_val;
    ok = check(
             game_core::validate_input_frame(bad_look_y) == game_core::ErrorCode::InvalidArgument,
             "Inf look_delta_y returns InvalidArgument") &&
         ok;

    game_core::InputFrame bad_zoom{};
    bad_zoom.zoom_delta = -inf_val;
    ok = check(
             game_core::validate_input_frame(bad_zoom) == game_core::ErrorCode::InvalidArgument,
             "-Inf zoom_delta returns InvalidArgument") &&
         ok;

    // Reject zero viewport_width or viewport_height.
    game_core::InputFrame zero_width{};
    zero_width.viewport_width = 0U;
    ok = check(
             game_core::validate_input_frame(zero_width) == game_core::ErrorCode::InvalidArgument,
             "viewport_width == 0 returns InvalidArgument") &&
         ok;

    game_core::InputFrame zero_height{};
    zero_height.viewport_height = 0U;
    ok = check(
             game_core::validate_input_frame(zero_height) == game_core::ErrorCode::InvalidArgument,
             "viewport_height == 0 returns InvalidArgument") &&
         ok;

    // Accept finite positive/negative analog deltas and custom positive viewport sizes.
    game_core::InputFrame valid_3d{};
    valid_3d.look_delta_x = -14.5F;
    valid_3d.look_delta_y = 6.25F;
    valid_3d.zoom_delta = -2.0F;
    valid_3d.viewport_width = 1920U;
    valid_3d.viewport_height = 1080U;
    ok = check(
             game_core::validate_input_frame(valid_3d) == game_core::ErrorCode::Ok,
             "Valid 3D analog deltas and 1920x1080 viewport validate as Ok") &&
         ok;

    return ok;
}

/**
 * @brief Verifies cardinal axes (screen-space Y-down) and cancellation of opposing keys.
 *
 * @return true if all cardinal and cancellation assertions pass; false otherwise.
 */
[[nodiscard]] bool test_cardinal_and_opposing_inputs() noexcept {
    bool ok{true};

    // Verify each individual cardinal flag maps to the expected screen-space unit vector.
    game_core::InputFrame right{};
    right.move_right = true;
    const game_core::Vec2f right_dir{game_core::compute_move_direction(right)};
    ok = check(
             nearly_equal(right_dir.x, 1.0F, kTolerance) &&
                 nearly_equal(right_dir.y, 0.0F, kTolerance),
             "move_right produces (+1, 0)") &&
         ok;

    game_core::InputFrame left{};
    left.move_left = true;
    const game_core::Vec2f left_dir{game_core::compute_move_direction(left)};
    ok = check(
             nearly_equal(left_dir.x, -1.0F, kTolerance) &&
                 nearly_equal(left_dir.y, 0.0F, kTolerance),
             "move_left produces (-1, 0)") &&
         ok;

    game_core::InputFrame down{};
    down.move_down = true;
    const game_core::Vec2f down_dir{game_core::compute_move_direction(down)};
    ok = check(
             nearly_equal(down_dir.x, 0.0F, kTolerance) &&
                 nearly_equal(down_dir.y, 1.0F, kTolerance),
             "move_down produces (0, +1) in Y-down space") &&
         ok;

    game_core::InputFrame up{};
    up.move_up = true;
    const game_core::Vec2f up_dir{game_core::compute_move_direction(up)};
    ok = check(
             nearly_equal(up_dir.x, 0.0F, kTolerance) &&
                 nearly_equal(up_dir.y, -1.0F, kTolerance),
             "move_up produces (0, -1) in Y-down space") &&
         ok;

    // Verify opposing horizontal keys cancel cleanly to (0, 0).
    game_core::InputFrame cancel_x{};
    cancel_x.move_left = true;
    cancel_x.move_right = true;
    const game_core::Vec2f cancel_x_dir{game_core::compute_move_direction(cancel_x)};
    ok = check(
             cancel_x_dir.x == 0.0F && cancel_x_dir.y == 0.0F,
             "move_left && move_right cancels to (0, 0)") &&
         ok;

    // Verify opposing vertical keys cancel cleanly to (0, 0).
    game_core::InputFrame cancel_y{};
    cancel_y.move_up = true;
    cancel_y.move_down = true;
    const game_core::Vec2f cancel_y_dir{game_core::compute_move_direction(cancel_y)};
    ok = check(
             cancel_y_dir.x == 0.0F && cancel_y_dir.y == 0.0F,
             "move_up && move_down cancels to (0, 0)") &&
         ok;

    // Verify opposing keys on one axis do not suppress movement along the perpendicular axis.
    game_core::InputFrame cancel_x_move_down{};
    cancel_x_move_down.move_left = true;
    cancel_x_move_down.move_right = true;
    cancel_x_move_down.move_down = true;
    const game_core::Vec2f mixed_dir{game_core::compute_move_direction(cancel_x_move_down)};
    ok = check(
             nearly_equal(mixed_dir.x, 0.0F, kTolerance) &&
                 nearly_equal(mixed_dir.y, 1.0F, kTolerance),
             "Opposing X with move_down produces (0, +1)") &&
         ok;

    return ok;
}

/**
 * @brief Verifies diagonal movement combinations normalize to unit length (~0.7071 per axis).
 *
 * @return true if all diagonal normalization assertions pass; false otherwise.
 */
[[nodiscard]] bool test_diagonal_normalization() noexcept {
    bool ok{true};

    // 1 / sqrt(2) (~0.70710678F) is the exact unit component magnitude for a 45-degree diagonal.
    const float expected_diag{1.0F / std::sqrt(2.0F)};

    // Verify bottom-right diagonal (move_right && move_down) normalizes to (+0.7071, +0.7071).
    game_core::InputFrame down_right{};
    down_right.move_right = true;
    down_right.move_down = true;
    const game_core::Vec2f dr_dir{game_core::compute_move_direction(down_right)};
    const float dr_len{std::sqrt((dr_dir.x * dr_dir.x) + (dr_dir.y * dr_dir.y))};
    ok = check(
             nearly_equal(dr_dir.x, expected_diag, kTolerance) &&
                 nearly_equal(dr_dir.y, expected_diag, kTolerance) &&
                 nearly_equal(dr_len, 1.0F, kTolerance),
             "move_right && move_down produces normalized (+0.7071, +0.7071)") &&
         ok;

    // Verify top-left diagonal (move_left && move_up) normalizes to (-0.7071, -0.7071).
    game_core::InputFrame up_left{};
    up_left.move_left = true;
    up_left.move_up = true;
    const game_core::Vec2f ul_dir{game_core::compute_move_direction(up_left)};
    ok = check(
             nearly_equal(ul_dir.x, -expected_diag, kTolerance) &&
                 nearly_equal(ul_dir.y, -expected_diag, kTolerance),
             "move_left && move_up produces normalized (-0.7071, -0.7071)") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_input_frame CTest suite.
 *
 * @return 0 if all test groups pass; 1 if any assertion fails.
 */
int main() {
    // Run every test group unconditionally so all failures are reported in a single pass.
    bool all_ok{true};
    all_ok = test_default_input_frame() && all_ok;
    all_ok = test_validate_input_frame_timing() && all_ok;
    all_ok = test_validate_input_frame_3d_fields() && all_ok;
    all_ok = test_cardinal_and_opposing_inputs() && all_ok;
    all_ok = test_diagonal_normalization() && all_ok;
    return all_ok ? 0 : 1;
}
