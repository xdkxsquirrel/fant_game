#include "simulation.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>

namespace {

// 1.0e-4F accommodates accumulated single-precision float rounding across multi-tick integration
// while still catching any drift in speed, normalization, or boundary clamping.
constexpr float kTolerance{1.0e-4F};

// Standard 800x600 arena test dimensions matching WorldState defaults.
constexpr float kTestArenaWidth{800.0F};
constexpr float kTestArenaHeight{600.0F};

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
 * @brief Evaluates a test assertion and prints a failure diagnostic to stderr when false.
 *
 * @param condition Assertion result to verify.
 * @param message Human-readable diagnostic logged if condition is false.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* message) noexcept {
    // Log any failing check immediately so CTest output identifies the exact assertion.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Compares two ColorRgba values for exact byte-for-byte channel equality.
 *
 * @param lhs First color to compare.
 * @param rhs Second color to compare.
 * @return true if r, g, b, and a are identical; false otherwise.
 */
[[nodiscard]] bool color_equals(
    const game_core::ColorRgba& lhs,
    const game_core::ColorRgba& rhs) noexcept {
    return (lhs.r == rhs.r) && (lhs.g == rhs.g) && (lhs.b == rhs.b) && (lhs.a == rhs.a);
}

/**
 * @brief Compares two RectF values component-by-component within kTolerance.
 *
 * @param lhs First rectangle to compare.
 * @param rhs Second rectangle to compare.
 * @return true if x, y, width, and height match within kTolerance; false otherwise.
 */
[[nodiscard]] bool rect_equals(const game_core::RectF& lhs, const game_core::RectF& rhs) noexcept {
    return nearly_equal(lhs.x, rhs.x, kTolerance) && nearly_equal(lhs.y, rhs.y, kTolerance) &&
           nearly_equal(lhs.width, rhs.width, kTolerance) &&
           nearly_equal(lhs.height, rhs.height, kTolerance);
}

/**
 * @brief Verifies uninitialized tick rejection and init_world dimension validation.
 *
 * @return true if all initialization and guard checks pass; false otherwise.
 */
[[nodiscard]] bool test_init_and_guards() noexcept {
    bool ok{true};

    // Calling tick() on an uninitialized WorldState must return InvalidArgument and clear commands.
    game_core::WorldState world{};
    const game_core::InputFrame idle{};
    game_core::RenderCommandBuffer commands{};
    const game_core::ErrorCode stale_push{
        commands.push(game_core::make_clear_command(game_core::ColorRgba{1U, 2U, 3U, 255U}))};
    ok = check(stale_push == game_core::ErrorCode::Ok, "Pre-populating buffer before tick succeeds") &&
         ok;
    ok = check(
             game_core::tick(world, idle, commands) == game_core::ErrorCode::InvalidArgument,
             "tick() on uninitialized WorldState returns InvalidArgument") &&
         ok;
    ok = check(commands.size() == 0U, "Failed tick() still clears out_commands") && ok;

    // 31.0F is 1 pixel smaller than the default 32.0F player size, exercising the minimum check.
    constexpr float kTooSmallDimension{31.0F};
    // -100.0F tests explicit rejection of negative arena dimensions.
    constexpr float kNegativeDimension{-100.0F};
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};
    const float inf_val{std::numeric_limits<float>::infinity()};

    // Verify zero, negative, smaller-than-player, and non-finite dimensions are rejected.
    ok = check(
             game_core::init_world(world, 0.0F, kTestArenaHeight) ==
                 game_core::ErrorCode::InvalidArgument,
             "init_world rejects zero width") &&
         ok;
    ok = check(
             game_core::init_world(world, kTestArenaWidth, kNegativeDimension) ==
                 game_core::ErrorCode::InvalidArgument,
             "init_world rejects negative height") &&
         ok;
    ok = check(
             game_core::init_world(world, kTooSmallDimension, kTestArenaHeight) ==
                 game_core::ErrorCode::InvalidArgument,
             "init_world rejects width smaller than player") &&
         ok;
    ok = check(
             game_core::init_world(world, kTestArenaWidth, kTooSmallDimension) ==
                 game_core::ErrorCode::InvalidArgument,
             "init_world rejects height smaller than player") &&
         ok;
    ok = check(
             game_core::init_world(world, nan_val, kTestArenaHeight) ==
                 game_core::ErrorCode::InvalidArgument,
             "init_world rejects NaN width") &&
         ok;
    ok = check(
             game_core::init_world(world, kTestArenaWidth, inf_val) ==
                 game_core::ErrorCode::InvalidArgument,
             "init_world rejects Inf height") &&
         ok;
    ok = check(!world.initialized, "World remains uninitialized after failed init_world calls") &&
         ok;

    // Verify valid initialization succeeds, centers the player, and resets counters/flags.
    ok = check(
             game_core::init_world(world, kTestArenaWidth, kTestArenaHeight) ==
                 game_core::ErrorCode::Ok,
             "init_world succeeds with 800x600 dimensions") &&
         ok;
    // (800 - 32) / 2 = 384.0F and (600 - 32) / 2 = 284.0F are the exact centered top-left coords.
    constexpr float kExpectedCenterX{384.0F};
    constexpr float kExpectedCenterY{284.0F};
    ok = check(
             world.initialized && (world.tick_count == 0ULL) && (!world.action_active) &&
                 nearly_equal(world.player.position.x, kExpectedCenterX, kTolerance) &&
                 nearly_equal(world.player.position.y, kExpectedCenterY, kTolerance),
             "init_world centers player at (384, 284) and resets world state") &&
         ok;

    // Verify tick() rejects invalid InputFrame timing without mutating tick_count.
    game_core::InputFrame bad_input{};
    bad_input.dt_seconds = 0.0F;
    ok = check(
             game_core::tick(world, bad_input, commands) == game_core::ErrorCode::InvalidArgument,
             "tick() rejects invalid InputFrame dt_seconds") &&
         ok;
    ok = check(world.tick_count == 0ULL, "Invalid InputFrame does not increment tick_count") && ok;

    return ok;
}

/**
 * @brief Verifies deterministic cardinal and unit-speed diagonal movement integration.
 *
 * @return true if cardinal and diagonal displacement assertions pass; false otherwise.
 */
[[nodiscard]] bool test_cardinal_and_diagonal_movement() noexcept {
    bool ok{true};

    // 0.1F (100 ms) is within kMaxDeltaSeconds (0.25 s) and yields exact 22.0 px at 220 px/s.
    constexpr float kStepDt{0.1F};

    // Verify cardinal rightward movement shifts X by speed * dt and keeps Y constant.
    game_core::WorldState world{};
    ok = check(
             game_core::init_world(world, kTestArenaWidth, kTestArenaHeight) ==
                 game_core::ErrorCode::Ok,
             "init_world succeeds for cardinal movement test") &&
         ok;
    const game_core::Vec2f start_pos{world.player.position};

    game_core::InputFrame move_right{};
    move_right.move_right = true;
    move_right.dt_seconds = kStepDt;
    game_core::RenderCommandBuffer commands{};
    ok = check(
             game_core::tick(world, move_right, commands) == game_core::ErrorCode::Ok,
             "Cardinal right tick succeeds") &&
         ok;

    const float expected_step{world.player.speed_px_per_sec * kStepDt};
    ok = check(
             nearly_equal(world.player.position.x, start_pos.x + expected_step, kTolerance) &&
                 nearly_equal(world.player.position.y, start_pos.y, kTolerance) &&
                 (world.tick_count == 1ULL),
             "Cardinal movement advances X by speed * dt and increments tick_count") &&
         ok;

    // Verify diagonal movement travels at exact unit speed (no sqrt(2) speed boost).
    ok = check(
             game_core::init_world(world, kTestArenaWidth, kTestArenaHeight) ==
                 game_core::ErrorCode::Ok,
             "init_world resets state for diagonal movement test") &&
         ok;
    const game_core::Vec2f diag_start{world.player.position};

    game_core::InputFrame move_diag{};
    move_diag.move_right = true;
    move_diag.move_down = true;
    move_diag.dt_seconds = kStepDt;
    ok = check(
             game_core::tick(world, move_diag, commands) == game_core::ErrorCode::Ok,
             "Diagonal tick succeeds") &&
         ok;

    const float dx{world.player.position.x - diag_start.x};
    const float dy{world.player.position.y - diag_start.y};
    const float distance{std::sqrt((dx * dx) + (dy * dy))};
    ok = check(
             nearly_equal(dx, dy, kTolerance) && nearly_equal(distance, expected_step, kTolerance),
             "Diagonal movement respects unit speed and equal axis deltas") &&
         ok;

    return ok;
}

/**
 * @brief Verifies sustained movement clamps cleanly against all four arena boundaries.
 *
 * @return true if left, right, top, and bottom boundary clamps all pass; false otherwise.
 */
[[nodiscard]] bool test_arena_boundary_clamping() noexcept {
    bool ok{true};

    // 300 ticks at 1/60 s = 5.0 s -> 1100 px travel (> 800 px arena), guaranteeing wall contact.
    constexpr std::size_t kSustainedTicks{300U};

    game_core::WorldState world{};
    game_core::RenderCommandBuffer commands{};
    ok = check(
             game_core::init_world(world, kTestArenaWidth, kTestArenaHeight) ==
                 game_core::ErrorCode::Ok,
             "init_world succeeds for boundary clamping test") &&
         ok;

    const float max_x{kTestArenaWidth - world.player.size.x};
    const float max_y{kTestArenaHeight - world.player.size.y};

    // Drive left until clamped at X == 0.0F.
    game_core::InputFrame left{};
    left.move_left = true;
    for (std::size_t i{0U}; i < kSustainedTicks; ++i) {
        if (game_core::tick(world, left, commands) != game_core::ErrorCode::Ok) {
            ok = check(false, "Left boundary tick failed") && ok;
            break;
        }
    }
    ok = check(nearly_equal(world.player.position.x, 0.0F, kTolerance), "Clamps cleanly at left edge") &&
         ok;

    // Drive right until clamped at X == arena_width - player.size.x.
    game_core::InputFrame right{};
    right.move_right = true;
    for (std::size_t i{0U}; i < kSustainedTicks; ++i) {
        if (game_core::tick(world, right, commands) != game_core::ErrorCode::Ok) {
            ok = check(false, "Right boundary tick failed") && ok;
            break;
        }
    }
    ok = check(
             nearly_equal(world.player.position.x, max_x, kTolerance),
             "Clamps cleanly at right edge") &&
         ok;

    // Drive up until clamped at Y == 0.0F.
    game_core::InputFrame up{};
    up.move_up = true;
    for (std::size_t i{0U}; i < kSustainedTicks; ++i) {
        if (game_core::tick(world, up, commands) != game_core::ErrorCode::Ok) {
            ok = check(false, "Top boundary tick failed") && ok;
            break;
        }
    }
    ok = check(nearly_equal(world.player.position.y, 0.0F, kTolerance), "Clamps cleanly at top edge") &&
         ok;

    // Drive down until clamped at Y == arena_height - player.size.y.
    game_core::InputFrame down{};
    down.move_down = true;
    for (std::size_t i{0U}; i < kSustainedTicks; ++i) {
        if (game_core::tick(world, down, commands) != game_core::ErrorCode::Ok) {
            ok = check(false, "Bottom boundary tick failed") && ok;
            break;
        }
    }
    ok = check(
             nearly_equal(world.player.position.y, max_y, kTolerance),
             "Clamps cleanly at bottom edge") &&
         ok;

    return ok;
}

/**
 * @brief Verifies render command count, ordering, geometry, and action color toggling.
 *
 * @return true if emitted Clear, OutlineRect, and FillRect commands match spec; false otherwise.
 */
[[nodiscard]] bool test_render_emission_and_action_color() noexcept {
    bool ok{true};

    // 3U is the exact number of render commands emitted per tick: Clear, OutlineRect, FillRect.
    constexpr std::size_t kExpectedCommandCount{3U};
    // Dark slate background color specified by Issue #5.
    constexpr game_core::ColorRgba kExpectedClearColor{24U, 28U, 38U, 255U};

    game_core::WorldState world{};
    game_core::RenderCommandBuffer commands{};
    ok = check(
             game_core::init_world(world, kTestArenaWidth, kTestArenaHeight) ==
                 game_core::ErrorCode::Ok,
             "init_world succeeds for render emission test") &&
         ok;

    // Tick with action_primary == false and verify default player color is emitted.
    game_core::InputFrame idle{};
    idle.action_primary = false;
    ok = check(
             game_core::tick(world, idle, commands) == game_core::ErrorCode::Ok,
             "Idle tick succeeds for render verification") &&
         ok;
    ok = check(
             commands.size() == kExpectedCommandCount,
             "tick() emits exactly 3 render commands") &&
         ok;

    const auto cmd0{commands.get(0U)};
    const auto cmd1{commands.get(1U)};
    const auto cmd2{commands.get(2U)};
    const game_core::RectF expected_arena{0.0F, 0.0F, kTestArenaWidth, kTestArenaHeight};
    const game_core::RectF expected_player{
        world.player.position.x,
        world.player.position.y,
        world.player.size.x,
        world.player.size.y};

    ok = check(
             cmd0.has_value() && (cmd0->type == game_core::RenderCommandType::Clear) &&
                 color_equals(cmd0->color, kExpectedClearColor),
             "Command 0 is Clear with dark slate color (24, 28, 38, 255)") &&
         ok;
    ok = check(
             cmd1.has_value() && (cmd1->type == game_core::RenderCommandType::OutlineRect) &&
                 rect_equals(cmd1->rect, expected_arena),
             "Command 1 is OutlineRect matching arena dimensions") &&
         ok;
    ok = check(
             cmd2.has_value() && (cmd2->type == game_core::RenderCommandType::FillRect) &&
                 rect_equals(cmd2->rect, expected_player) &&
                 color_equals(cmd2->color, world.player.color),
             "Command 2 is FillRect matching player rect and default color") &&
         ok;

    // Tick with action_primary == true and movement to verify action_color and updated rect.
    game_core::InputFrame action_move{};
    action_move.move_left = true;
    action_move.action_primary = true;
    ok = check(
             game_core::tick(world, action_move, commands) == game_core::ErrorCode::Ok,
             "Action tick succeeds") &&
         ok;
    ok = check(
             commands.size() == kExpectedCommandCount,
             "Subsequent tick clears previous commands and emits exactly 3") &&
         ok;

    const auto action_cmd2{commands.get(2U)};
    const game_core::RectF moved_player{
        world.player.position.x,
        world.player.position.y,
        world.player.size.x,
        world.player.size.y};
    ok = check(
             world.action_active && action_cmd2.has_value() &&
                 (action_cmd2->type == game_core::RenderCommandType::FillRect) &&
                 rect_equals(action_cmd2->rect, moved_player) &&
                 color_equals(action_cmd2->color, world.player.action_color),
             "Command 2 switches to action_color and tracks updated player coordinates") &&
         ok;

    return ok;
}

/**
 * @brief Verifies replaying an identical InputFrame sequence produces bit-identical WorldStates.
 *
 * @return true if both worlds end with identical state and render output; false otherwise.
 */
[[nodiscard]] bool test_deterministic_replay() noexcept {
    bool ok{true};

    // 5U distinct frames exercise cardinal, diagonal, opposing-cancel, action, and idle steps.
    constexpr std::size_t kSequenceLength{5U};
    std::array<game_core::InputFrame, kSequenceLength> sequence{};

    // Frame 0: move right with primary action pressed.
    sequence[0].move_right = true;
    sequence[0].action_primary = true;
    sequence[0].tick_index = 0ULL;

    // Frame 1: move diagonally up-left without action.
    sequence[1].move_left = true;
    sequence[1].move_up = true;
    sequence[1].tick_index = 1ULL;

    // Frame 2: opposing horizontal inputs cancel while moving down.
    sequence[2].move_left = true;
    sequence[2].move_right = true;
    sequence[2].move_down = true;
    sequence[2].tick_index = 2ULL;

    // Frame 3: diagonal down-right with primary action pressed.
    sequence[3].move_right = true;
    sequence[3].move_down = true;
    sequence[3].action_primary = true;
    sequence[3].tick_index = 3ULL;

    // Frame 4: idle tick.
    sequence[4].tick_index = 4ULL;

    // Initialize two completely independent WorldState instances with identical dimensions.
    game_core::WorldState world_a{};
    game_core::WorldState world_b{};
    game_core::RenderCommandBuffer cmds_a{};
    game_core::RenderCommandBuffer cmds_b{};
    ok = check(
             (game_core::init_world(world_a, kTestArenaWidth, kTestArenaHeight) ==
              game_core::ErrorCode::Ok) &&
                 (game_core::init_world(world_b, kTestArenaWidth, kTestArenaHeight) ==
                  game_core::ErrorCode::Ok),
             "init_world succeeds for both determinism worlds") &&
         ok;

    // Replay the exact same input sequence across both worlds.
    for (const game_core::InputFrame& frame : sequence) {
        const game_core::ErrorCode status_a{game_core::tick(world_a, frame, cmds_a)};
        const game_core::ErrorCode status_b{game_core::tick(world_b, frame, cmds_b)};
        if ((status_a != game_core::ErrorCode::Ok) || (status_b != game_core::ErrorCode::Ok)) {
            ok = check(false, "Deterministic replay tick returned unexpected error") && ok;
            break;
        }
    }

    // Compare final simulation states for exact equality.
    ok = check(
             (world_a.player.position.x == world_b.player.position.x) &&
                 (world_a.player.position.y == world_b.player.position.y) &&
                 (world_a.tick_count == world_b.tick_count) &&
                 (world_a.action_active == world_b.action_active) &&
                 (cmds_a.size() == cmds_b.size()),
             "Identical input replay produces identical WorldState and command count") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_simulation CTest suite.
 *
 * @return 0 if all simulation test groups succeed; 1 if any assertion fails.
 */
int main() {
    // Execute every test group so all failures print together in a single CTest run.
    bool all_ok{true};
    all_ok = test_init_and_guards() && all_ok;
    all_ok = test_cardinal_and_diagonal_movement() && all_ok;
    all_ok = test_arena_boundary_clamping() && all_ok;
    all_ok = test_render_emission_and_action_color() && all_ok;
    all_ok = test_deterministic_replay() && all_ok;
    return all_ok ? 0 : 1;
}
