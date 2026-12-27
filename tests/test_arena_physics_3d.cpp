#include "arena_physics_3d.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <iterator>
#include <limits>
#include <type_traits>

// Compile-time check: MovementModifier must stay trivially copyable for pure value-passing.
static_assert(
    std::is_trivially_copyable_v<game_core::MovementModifier>,
    "MovementModifier must be trivially copyable");

namespace {

// 1.0e-4F tolerance handles cumulative single-precision float integration across multi-tick loops.
constexpr float kTolerance{1.0e-4F};

// 60 ticks equals 1.0 second at the canonical 60 Hz fixed simulation rate.
constexpr std::size_t kOneSecondTicks{60U};

/**
 * @brief Checks whether two single-precision floats agree within an absolute tolerance.
 *
 * @param lhs First float value.
 * @param rhs Second float value.
 * @param tolerance Maximum allowed absolute difference.
 * @return true if |lhs - rhs| <= tolerance; false otherwise.
 */
[[nodiscard]] bool nearly_equal(const float lhs, const float rhs, const float tolerance) noexcept {
    return std::fabs(lhs - rhs) <= tolerance;
}

/**
 * @brief Evaluates a test assertion and prints a failure diagnostic to stderr when false.
 *
 * @param condition Assertion result to check.
 * @param message Human-readable label describing the check.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Log failures immediately so CTest output pinpoints the broken physics invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies default graybox arena validity, clear origin spawn, and bounding limits.
 *
 * @return true if all arena geometry invariants pass; false otherwise.
 */
[[nodiscard]] bool test_default_graybox_arena() noexcept {
    bool ok{true};
    const game_core::MovementConfig config{};
    const game_core::ArenaGeometry3D arena{game_core::build_default_graybox_arena()};
    const game_core::Aabb3D spawn_box{
        game_core::compute_player_aabb(game_core::Vec3f{0.0F, arena.ground_y, 0.0F}, config)};

    ok = check(
             arena.block_count > 0U && arena.block_count <= game_core::ArenaGeometry3D::kMaxBlocks,
             "Default graybox arena populates a valid non-empty set of blocks") &&
         ok;

    // Confirm every block is valid, fits inside [-half_extent, +half_extent], and leaves spawn clear.
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const game_core::Aabb3D& b{block_it->bounds};
        const bool in_bounds{
            (b.min.x >= -arena.half_extent_x) && (b.max.x <= arena.half_extent_x) &&
            (b.min.z >= -arena.half_extent_z) && (b.max.z <= arena.half_extent_z) &&
            (b.min.y >= arena.ground_y)};
        ok = check(
                 game_core::aabb_is_valid(b) && in_bounds &&
                     (!game_core::aabb_intersects(spawn_box, b)),
                 "Default arena block is valid, in bounds, and clear of origin spawn") &&
             ok;
    }

    return ok;
}

/**
 * @brief Verifies camera-relative WASD, S full-speed turn, LMB+RMB run, RMB facing lock, and Shift.
 *
 * @return true if all directional movement, facing, and sprint checks pass; false otherwise.
 */
[[nodiscard]] bool test_camera_relative_movement_facing_and_sprint() noexcept {
    bool ok{true};
    const game_core::MovementConfig config{};
    game_core::ArenaGeometry3D empty_arena{};

    // Test 1: W at camera yaw=0 moves along -Z; W at camera yaw=+pi/2 moves along -X.
    game_core::Player3DState player{};
    game_core::InputFrame forward_input{};
    forward_input.move_up = true;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        ok = check(
                 game_core::step_player_movement_3d(
                     player,
                     forward_input,
                     0.0F,
                     empty_arena,
                     config) == game_core::ErrorCode::Ok,
                 "Step W at yaw=0 succeeds") &&
             ok;
    }
    ok = check(
             player.position.z < -5.0F && nearly_equal(player.position.x, 0.0F, kTolerance) &&
                 nearly_equal(player.velocity.z, -config.run_speed_mps, kTolerance),
             "W at yaw=0 reaches run_speed along -Z") &&
         ok;

    game_core::Player3DState rotated_player{};
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            rotated_player,
            forward_input,
            game_core::kHalfPi,
            empty_arena,
            config);
    }
    ok = check(
             rotated_player.position.x < -5.0F &&
                 nearly_equal(rotated_player.position.z, 0.0F, kTolerance) &&
                 nearly_equal(rotated_player.facing_yaw_radians, game_core::kHalfPi, kTolerance),
             "W at camera yaw=+pi/2 moves along -X and turns facing to +pi/2") &&
         ok;

    // Test 2: S runs at full run_speed toward +Z and rotates character facing to +/-pi.
    game_core::Player3DState back_player{};
    game_core::InputFrame back_input{};
    back_input.move_down = true;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            back_player,
            back_input,
            0.0F,
            empty_arena,
            config);
    }
    ok = check(
             nearly_equal(back_player.velocity.z, config.run_speed_mps, kTolerance) &&
                 nearly_equal(std::fabs(back_player.facing_yaw_radians), game_core::kPi, kTolerance),
             "S runs at full speed toward +Z and faces +/-pi (FFXIV Legacy)") &&
         ok;

    // Test 3: Holding LMB + RMB moves forward along camera forward; Shift activates sprint speed.
    game_core::Player3DState mouse_sprint_player{};
    game_core::InputFrame mouse_sprint_input{};
    mouse_sprint_input.mouse_left_held = true;
    mouse_sprint_input.mouse_right_held = true;
    mouse_sprint_input.sprint_held = true;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            mouse_sprint_player,
            mouse_sprint_input,
            0.0F,
            empty_arena,
            config);
    }
    const float expected_sprint{config.run_speed_mps * config.sprint_multiplier};
    ok = check(
             mouse_sprint_player.sprinting &&
                 nearly_equal(mouse_sprint_player.velocity.z, -expected_sprint, kTolerance),
             "LMB+RMB moves forward and Shift reaches run_speed * sprint_multiplier") &&
         ok;

    // Test 4: Holding RMB while strafing right (D) moves +X while locking facing to camera yaw=0.
    game_core::Player3DState strafe_player{};
    strafe_player.facing_yaw_radians = game_core::kHalfPi;
    game_core::InputFrame rmb_strafe_input{};
    rmb_strafe_input.mouse_right_held = true;
    rmb_strafe_input.move_right = true;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            strafe_player,
            rmb_strafe_input,
            0.0F,
            empty_arena,
            config);
    }
    ok = check(
             strafe_player.position.x > 5.0F &&
                 nearly_equal(strafe_player.facing_yaw_radians, 0.0F, kTolerance),
             "Holding RMB locks facing_yaw_radians to camera_yaw while strafing right") &&
         ok;

    return ok;
}

/**
 * @brief Verifies jump apex, air steering, platform landing, coyote time, and jump buffer.
 *
 * @return true if all vertical physics and jump-feel assertions pass; false otherwise.
 */
[[nodiscard]] bool test_jump_physics_platform_coyote_and_buffer() noexcept {
    bool ok{true};
    const game_core::MovementConfig config{};

    // Arena with one raised platform at Y [0, 1.0] spanning X [-2, 2], Z [-2, 2].
    game_core::ArenaGeometry3D platform_arena{};
    platform_arena.blocks[0U] = game_core::StaticBlock3D{
        game_core::Aabb3D{game_core::Vec3f{-2.0F, 0.0F, -2.0F}, game_core::Vec3f{2.0F, 1.0F, 2.0F}},
        game_core::ColorRgba{150U, 150U, 150U, 255U}};
    platform_arena.block_count = 1U;

    // Test 1: Jump from flat ground (at x=10, clear of platform), steer mid-air toward -X, track apex.
    game_core::Player3DState jumper{};
    jumper.position = game_core::Vec3f{10.0F, 0.0F, 0.0F};
    game_core::InputFrame jump_input{};
    jump_input.jump_pressed = true;
    jump_input.jump_held = true;
    (void)game_core::step_player_movement_3d(jumper, jump_input, 0.0F, platform_arena, config);
    ok = check(!jumper.grounded && jumper.velocity.y > 0.0F, "Jump launches player upward") && ok;

    float max_y{jumper.position.y};
    game_core::InputFrame air_steer_input{};
    air_steer_input.move_left = true;
    // 70 ticks (> 1.1 s) comfortably exceeds the ~0.77 s full jump duration.
    constexpr std::size_t kJumpFlightTicks{70U};
    for (std::size_t i{0U}; i < kJumpFlightTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            jumper,
            air_steer_input,
            0.0F,
            platform_arena,
            config);
        if (jumper.position.y > max_y) {
            max_y = jumper.position.y;
        }
        if (jumper.grounded) {
            break;
        }
    }
    // Expected apex is ~1.76 m (v^2 / (2g) = 9.2^2 / 48); verify apex > 1.5 m and air steering worked.
    ok = check(
             max_y > 1.5F && jumper.grounded && nearly_equal(jumper.position.y, 0.0F, kTolerance) &&
                 jumper.position.x < 9.0F,
             "Jump reaches expected apex, supports mid-air steering, and lands on ground_y") &&
         ok;

    // Test 2: Falling onto platform top lands cleanly at y == 1.0F with grounded == true.
    game_core::Player3DState lander{};
    lander.position = game_core::Vec3f{0.0F, 1.5F, 0.0F};
    lander.grounded = false;
    const game_core::InputFrame idle_input{};
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(lander, idle_input, 0.0F, platform_arena, config);
    }
    ok = check(
             lander.grounded && nearly_equal(lander.position.y, 1.0F, kTolerance),
             "Player lands cleanly on top of elevated StaticBlock3D at y=1.0") &&
         ok;

    // Test 3: Coyote time lets player jump 3 ticks (50 ms < 100 ms) after walking off platform edge.
    game_core::Player3DState coyote_player{};
    coyote_player.position = game_core::Vec3f{2.5F, 1.0F, 0.0F};
    coyote_player.grounded = false;
    coyote_player.coyote_timer_seconds = config.coyote_time_seconds;
    // 3 ticks (~50 ms) lies strictly inside the 100 ms coyote window.
    constexpr std::size_t kInsideCoyoteTicks{3U};
    for (std::size_t i{0U}; i < kInsideCoyoteTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            coyote_player,
            idle_input,
            0.0F,
            platform_arena,
            config);
    }
    (void)game_core::step_player_movement_3d(
        coyote_player,
        jump_input,
        0.0F,
        platform_arena,
        config);
    ok = check(
             coyote_player.velocity.y > 5.0F,
             "Coyote time allows jumping within 100 ms of leaving a ledge") &&
         ok;

    // Test 4: Pre-landing jump buffer triggers an immediate jump on the tick after touchdown.
    game_core::Player3DState buffer_player{};
    buffer_player.position = game_core::Vec3f{5.0F, 0.05F, 0.0F};
    buffer_player.velocity.y = -4.0F;
    buffer_player.grounded = false;
    (void)game_core::step_player_movement_3d(
        buffer_player,
        jump_input,
        0.0F,
        platform_arena,
        config);
    const bool landed_first{buffer_player.grounded};
    (void)game_core::step_player_movement_3d(
        buffer_player,
        idle_input,
        0.0F,
        platform_arena,
        config);
    ok = check(
             landed_first && (!buffer_player.grounded) && buffer_player.velocity.y > 5.0F,
             "Pre-landing jump buffer launches automatically upon landing") &&
         ok;

    return ok;
}

/**
 * @brief Verifies diagonal wall-sliding, outer boundary clamping, and invalid argument guards.
 *
 * @return true if all collision and validation checks pass; false otherwise.
 */
[[nodiscard]] bool test_wall_sliding_bounds_and_validation() noexcept {
    bool ok{true};
    const game_core::MovementConfig config{};

    // Build a tall wall spanning X [2, 4], Y [0, 5], Z [-5, 5].
    game_core::ArenaGeometry3D wall_arena{};
    wall_arena.blocks[0U] = game_core::StaticBlock3D{
        game_core::Aabb3D{game_core::Vec3f{2.0F, 0.0F, -5.0F}, game_core::Vec3f{4.0F, 5.0F, 5.0F}},
        game_core::ColorRgba{120U, 120U, 120U, 255U}};
    wall_arena.block_count = 1U;

    // Run diagonally (+X and -Z) into the wall: X must stop flush at 2.0 - half_width while Z slides.
    game_core::Player3DState slider{};
    slider.position = game_core::Vec3f{1.2F, 0.0F, 0.0F};
    game_core::InputFrame diag_input{};
    diag_input.move_right = true;
    diag_input.move_up = true;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(slider, diag_input, 0.0F, wall_arena, config);
    }
    const float expected_flush_x{2.0F - config.player_half_width};
    ok = check(
             nearly_equal(slider.position.x, expected_flush_x, kTolerance) &&
                 slider.position.z < -2.5F,
             "Diagonal movement against wall clamps X flush while sliding cleanly along -Z") &&
         ok;

    // Sustained movement toward +X clamps strictly inside outer arena boundary.
    game_core::ArenaGeometry3D small_arena{};
    small_arena.half_extent_x = 3.0F;
    small_arena.half_extent_z = 3.0F;
    game_core::Player3DState bounded_player{};
    game_core::InputFrame right_input{};
    right_input.move_right = true;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            bounded_player,
            right_input,
            0.0F,
            small_arena,
            config);
    }
    ok = check(
             nearly_equal(
                 bounded_player.position.x,
                 small_arena.half_extent_x - config.player_half_width,
                 kTolerance),
             "Player position clamps cleanly against outer arena perimeter") &&
         ok;

    // Invalid configs and non-finite camera yaw must return ErrorCode::InvalidArgument.
    game_core::MovementConfig bad_config{};
    bad_config.gravity_mps2 = 0.0F;
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};
    ok = check(
             game_core::validate_movement_config(bad_config) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::step_player_movement_3d(
                     bounded_player,
                     right_input,
                     nan_val,
                     small_arena,
                     config) == game_core::ErrorCode::InvalidArgument,
             "Invalid MovementConfig and NaN camera_yaw return InvalidArgument") &&
         ok;

    return ok;
}

/**
 * @brief Verifies MovementModifier validation, cast speed scaling, sprint gating, and root slow.
 *
 * @return true if all modifier validation and speed-scaling checks pass; false otherwise.
 */
[[nodiscard]] bool test_movement_modifier_validation_and_speed() noexcept {
    bool ok{true};
    const game_core::MovementConfig config{};
    const game_core::ArenaGeometry3D empty_arena{};
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};
    const float inf_val{std::numeric_limits<float>::infinity()};

    // Verify validate_movement_modifier accepts [0.0, 2.0] and rejects NaN/Inf/out-of-range fields.
    game_core::MovementModifier neg_mult{};
    neg_mult.speed_multiplier = -0.1F;
    game_core::MovementModifier high_mult{};
    high_mult.speed_multiplier = 2.1F;
    game_core::MovementModifier nan_mult{};
    nan_mult.speed_multiplier = nan_val;
    game_core::MovementModifier inf_dash{};
    inf_dash.dash_velocity_xz.x = inf_val;
    ok = check(
             game_core::validate_movement_modifier(game_core::MovementModifier{}) ==
                     game_core::ErrorCode::Ok &&
                 game_core::validate_movement_modifier(neg_mult) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_movement_modifier(high_mult) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_movement_modifier(nan_mult) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_movement_modifier(inf_dash) ==
                     game_core::ErrorCode::InvalidArgument,
             "validate_movement_modifier accepts defaults and rejects invalid speeds/dash") &&
         ok;

    // Heavy charge slow (0.45x) with allow_sprint = false caps speed and suppresses Shift sprint.
    // 0.45F matches ChargedThrust's moving-charge speed scale.
    constexpr float kHeavyChargeSlow{0.45F};
    game_core::Player3DState charger{};
    game_core::InputFrame sprint_forward{};
    sprint_forward.move_up = true;
    sprint_forward.sprint_held = true;
    game_core::MovementModifier charge_mod{};
    charge_mod.speed_multiplier = kHeavyChargeSlow;
    charge_mod.allow_sprint = false;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        ok = check(
                 game_core::step_player_movement_3d(
                     charger,
                     sprint_forward,
                     0.0F,
                     empty_arena,
                     config,
                     charge_mod) == game_core::ErrorCode::Ok,
                 "Step with heavy charge modifier succeeds") &&
             ok;
    }
    ok = check(
             (!charger.sprinting) &&
                 nearly_equal(charger.velocity.z, -(config.run_speed_mps * kHeavyChargeSlow), kTolerance),
             "0.45x speed_multiplier with allow_sprint=false caps velocity and suppresses sprint") &&
         ok;

    // Rooted cast (speed_multiplier = 0.0F) smoothly decelerates running velocity to zero XZ.
    game_core::MovementModifier root_mod{};
    root_mod.speed_multiplier = 0.0F;
    root_mod.allow_sprint = false;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            charger,
            sprint_forward,
            0.0F,
            empty_arena,
            config,
            root_mod);
    }
    ok = check(
             nearly_equal(charger.velocity.x, 0.0F, kTolerance) &&
                 nearly_equal(charger.velocity.z, 0.0F, kTolerance) &&
                 game_core::step_player_movement_3d(
                     charger,
                     sprint_forward,
                     0.0F,
                     empty_arena,
                     config,
                     neg_mult) == game_core::ErrorCode::InvalidArgument,
             "speed_multiplier=0.0 decelerates cleanly to zero and invalid modifier is rejected") &&
         ok;

    return ok;
}

/**
 * @brief Verifies crosshair/combat facing locks, instant facing snap, and collision-safe dash.
 *
 * @return true if all facing-override and dash-collision assertions pass; false otherwise.
 */
[[nodiscard]] bool test_movement_modifier_facing_and_dash() noexcept {
    bool ok{true};
    const game_core::MovementConfig config{};
    const game_core::ArenaGeometry3D empty_arena{};

    // Crosshair mouse-look mode smoothly rotates facing to camera yaw even without RMB held.
    game_core::Player3DState ch_player{};
    ch_player.facing_yaw_radians = 0.0F;
    game_core::InputFrame ch_input{};
    ch_input.crosshair_cam_active = true;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            ch_player,
            ch_input,
            game_core::kHalfPi,
            empty_arena,
            config);
    }
    ok = check(
             nearly_equal(ch_player.facing_yaw_radians, game_core::kHalfPi, kTolerance),
             "crosshair_cam_active smoothly aligns facing_yaw_radians to camera yaw without RMB") &&
         ok;

    // lock_facing_to_camera aligns facing during strafe; snap_facing_to_camera aligns in 1 tick.
    game_core::Player3DState cast_player{};
    cast_player.facing_yaw_radians = 0.0F;
    game_core::InputFrame strafe_input{};
    strafe_input.move_right = true;
    game_core::MovementModifier lock_mod{};
    lock_mod.lock_facing_to_camera = true;
    for (std::size_t i{0U}; i < kOneSecondTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            cast_player,
            strafe_input,
            -game_core::kHalfPi,
            empty_arena,
            config,
            lock_mod);
    }
    game_core::Player3DState snap_player{};
    snap_player.facing_yaw_radians = 0.0F;
    game_core::MovementModifier snap_mod{};
    snap_mod.snap_facing_to_camera = true;
    (void)game_core::step_player_movement_3d(
        snap_player,
        game_core::InputFrame{},
        game_core::kHalfPi,
        empty_arena,
        config,
        snap_mod);
    ok = check(
             nearly_equal(cast_player.facing_yaw_radians, -game_core::kHalfPi, kTolerance) &&
                 nearly_equal(snap_player.facing_yaw_radians, game_core::kHalfPi, kTolerance),
             "lock_facing_to_camera turns smoothly and snap_facing_to_camera aligns in 1 tick") &&
         ok;

    // Dash override drives 17.5 m/s along +X, suppresses sprint, and stops flush against wall X=2.
    game_core::ArenaGeometry3D wall_arena{};
    wall_arena.blocks[0U] = game_core::StaticBlock3D{
        game_core::Aabb3D{game_core::Vec3f{2.0F, 0.0F, -5.0F}, game_core::Vec3f{4.0F, 5.0F, 5.0F}},
        game_core::ColorRgba{120U, 120U, 120U, 255U}};
    wall_arena.block_count = 1U;

    game_core::Player3DState dasher{};
    dasher.position = game_core::Vec3f{0.0F, 0.0F, 0.0F};
    game_core::InputFrame dash_input{};
    dash_input.sprint_held = true;
    game_core::MovementModifier dash_mod{};
    dash_mod.dash_override_active = true;
    // 17.5 m/s matches starter DodgeDash burst speed.
    dash_mod.dash_velocity_xz = game_core::Vec3f{17.5F, 0.0F, 0.0F};

    // 15 ticks (~0.25 s at 17.5 m/s = 4.375 m unobstructed) guarantees hitting the wall at x = 2.0.
    constexpr std::size_t kDashTestTicks{15U};
    for (std::size_t i{0U}; i < kDashTestTicks; ++i) {
        (void)game_core::step_player_movement_3d(
            dasher,
            dash_input,
            0.0F,
            wall_arena,
            config,
            dash_mod);
    }
    const float expected_flush_x{2.0F - config.player_half_width};
    ok = check(
             (!dasher.sprinting) && nearly_equal(dasher.position.x, expected_flush_x, kTolerance) &&
                 nearly_equal(dasher.velocity.x, 0.0F, kTolerance),
             "dash_override_active drives burst speed and stops flush at wall without tunneling") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_arena_physics_3d CTest suite.
 *
 * @return 0 if all test groups pass; 1 if any assertion fails.
 */
int main() {
    // Run every test group unconditionally so all failing invariants log in one pass.
    bool all_ok{true};
    all_ok = test_default_graybox_arena() && all_ok;
    all_ok = test_camera_relative_movement_facing_and_sprint() && all_ok;
    all_ok = test_jump_physics_platform_coyote_and_buffer() && all_ok;
    all_ok = test_wall_sliding_bounds_and_validation() && all_ok;
    all_ok = test_movement_modifier_validation_and_speed() && all_ok;
    all_ok = test_movement_modifier_facing_and_dash() && all_ok;
    return all_ok ? 0 : 1;
}
