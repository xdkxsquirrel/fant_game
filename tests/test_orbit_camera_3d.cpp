#include "orbit_camera_3d.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace {

// 1.0e-4F tolerance handles single-precision trig and raycast arithmetic.
constexpr float kTolerance{1.0e-4F};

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
 * @brief Evaluates a test assertion and prints a diagnostic message to stderr when false.
 *
 * @param condition Assertion result to check.
 * @param message Human-readable label describing the check.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Print failure immediately so CTest output identifies the exact broken camera invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies free-cursor gating, LMB/RMB orbit rotation, yaw wrap, and pitch clamping.
 *
 * @return true if all orbit control assertions pass; false otherwise.
 */
[[nodiscard]] bool test_orbit_controls_and_clamps() noexcept {
    bool ok{true};
    const game_core::CameraConfig config{};
    const game_core::ArenaGeometry3D empty_arena{};
    const game_core::Vec3f origin{0.0F, 0.0F, 0.0F};

    // Free cursor (neither LMB nor RMB held) must ignore look_delta_x and look_delta_y.
    game_core::OrbitCameraState cam{};
    const float initial_yaw{cam.yaw_radians};
    const float initial_pitch{cam.pitch_radians};
    game_core::InputFrame free_cursor_input{};
    free_cursor_input.look_delta_x = 120.0F;
    free_cursor_input.look_delta_y = 80.0F;
    game_core::CameraState3D out_cam{};

    ok = check(
             game_core::update_orbit_camera_3d(
                 cam,
                 free_cursor_input,
                 origin,
                 empty_arena,
                 config,
                 out_cam) == game_core::ErrorCode::Ok &&
                 nearly_equal(cam.yaw_radians, initial_yaw, kTolerance) &&
                 nearly_equal(cam.pitch_radians, initial_pitch, kTolerance),
             "Mouse look deltas are ignored when neither LMB nor RMB is held") &&
         ok;

    // Holding LMB orbits yaw and pitch deterministically (positive dx decreases yaw).
    game_core::InputFrame lmb_drag{};
    lmb_drag.mouse_left_held = true;
    // 100 px drag produces 0.45 rad yaw delta at 0.0045 rad/px sensitivity.
    lmb_drag.look_delta_x = 100.0F;
    lmb_drag.look_delta_y = 20.0F;
    ok = check(
             game_core::update_orbit_camera_3d(
                 cam,
                 lmb_drag,
                 origin,
                 empty_arena,
                 config,
                 out_cam) == game_core::ErrorCode::Ok &&
                 nearly_equal(
                     cam.yaw_radians,
                     initial_yaw - (100.0F * config.mouse_sensitivity_rad_per_px),
                     kTolerance) &&
                 nearly_equal(
                     cam.pitch_radians,
                     initial_pitch + (20.0F * config.mouse_sensitivity_rad_per_px),
                     kTolerance),
             "Holding LMB orbits yaw and pitch deterministically") &&
         ok;

    // Extreme RMB drags wrap yaw into [-kPi, kPi] and clamp pitch at both max and min bounds.
    game_core::InputFrame rmb_up_clamp{};
    rmb_up_clamp.mouse_right_held = true;
    rmb_up_clamp.look_delta_x = 2000.0F;
    rmb_up_clamp.look_delta_y = 2000.0F;
    (void)game_core::update_orbit_camera_3d(
        cam,
        rmb_up_clamp,
        origin,
        empty_arena,
        config,
        out_cam);
    ok = check(
             cam.yaw_radians >= -game_core::kPi && cam.yaw_radians <= game_core::kPi &&
                 nearly_equal(cam.pitch_radians, config.max_pitch_radians, kTolerance),
             "Extreme RMB drag wraps yaw and clamps pitch at max_pitch_radians") &&
         ok;

    game_core::InputFrame rmb_down_clamp{};
    rmb_down_clamp.mouse_right_held = true;
    rmb_down_clamp.look_delta_y = -4000.0F;
    (void)game_core::update_orbit_camera_3d(
        cam,
        rmb_down_clamp,
        origin,
        empty_arena,
        config,
        out_cam);
    ok = check(
             nearly_equal(cam.pitch_radians, config.min_pitch_radians, kTolerance),
             "Extreme negative dy clamps pitch at min_pitch_radians") &&
         ok;

    // Crosshair mouse-look mode must orbit yaw and pitch even with both LMB and RMB released.
    game_core::OrbitCameraState crosshair_cam{};
    const float ch_init_yaw{crosshair_cam.yaw_radians};
    const float ch_init_pitch{crosshair_cam.pitch_radians};
    game_core::InputFrame crosshair_input{};
    crosshair_input.crosshair_cam_active = true;
    // -50 px dx increases yaw by 0.225 rad; -30 px dy lowers pitch by 0.135 rad.
    crosshair_input.look_delta_x = -50.0F;
    crosshair_input.look_delta_y = -30.0F;
    ok = check(
             game_core::update_orbit_camera_3d(
                 crosshair_cam,
                 crosshair_input,
                 origin,
                 empty_arena,
                 config,
                 out_cam) == game_core::ErrorCode::Ok &&
                 nearly_equal(
                     crosshair_cam.yaw_radians,
                     ch_init_yaw - (-50.0F * config.mouse_sensitivity_rad_per_px),
                     kTolerance) &&
                 nearly_equal(
                     crosshair_cam.pitch_radians,
                     ch_init_pitch + (-30.0F * config.mouse_sensitivity_rad_per_px),
                     kTolerance),
             "Crosshair mouse-look mode orbits yaw and pitch without LMB or RMB held") &&
         ok;

    return ok;
}

/**
 * @brief Verifies scroll-wheel zoom clamping, pillar raycast pull-in, floor clearance, and aspect.
 *
 * @return true if all zoom, spring-arm occlusion, floor clamp, and viewport checks pass.
 */
[[nodiscard]] bool test_zoom_occlusion_floor_and_aspect() noexcept {
    bool ok{true};
    const game_core::CameraConfig config{};
    const game_core::Vec3f origin{0.0F, 0.0F, 0.0F};
    game_core::ArenaGeometry3D empty_arena{};
    game_core::OrbitCameraState cam{};
    game_core::CameraState3D out_cam{};

    // Extreme positive zoom_delta clamps target_distance to min_distance_meters (3 m).
    game_core::InputFrame zoom_in{};
    zoom_in.zoom_delta = 50.0F;
    (void)game_core::update_orbit_camera_3d(cam, zoom_in, origin, empty_arena, config, out_cam);
    ok = check(
             nearly_equal(cam.target_distance_meters, config.min_distance_meters, kTolerance),
             "Scroll zoom-in clamps cleanly to min_distance_meters (3 m)") &&
         ok;

    // Extreme negative zoom_delta clamps target_distance to max_distance_meters (16 m).
    game_core::InputFrame zoom_out{};
    zoom_out.zoom_delta = -50.0F;
    (void)game_core::update_orbit_camera_3d(cam, zoom_out, origin, empty_arena, config, out_cam);
    ok = check(
             nearly_equal(cam.target_distance_meters, config.max_distance_meters, kTolerance),
             "Scroll zoom-out clamps cleanly to max_distance_meters (16 m)") &&
         ok;

    // Place a tall pillar directly behind the player along +Z from z = 4.0 to z = 6.0.
    // With yaw=0, pitch=0, target_distance=10 m, arm ray hits z=4.0 -> pulled to 4.0 - 0.25 = 3.75 m.
    game_core::ArenaGeometry3D pillar_arena{};
    pillar_arena.blocks[0U] = game_core::StaticBlock3D{
        game_core::Aabb3D{game_core::Vec3f{-2.0F, 0.0F, 4.0F}, game_core::Vec3f{2.0F, 6.0F, 6.0F}},
        game_core::ColorRgba{120U, 130U, 145U, 255U}};
    pillar_arena.block_count = 1U;

    game_core::OrbitCameraState occluded_cam{};
    occluded_cam.yaw_radians = 0.0F;
    occluded_cam.pitch_radians = 0.0F;
    occluded_cam.target_distance_meters = 10.0F;
    game_core::InputFrame resize_input{};
    resize_input.viewport_width = 1600U;
    resize_input.viewport_height = 800U;

    ok = check(
             game_core::update_orbit_camera_3d(
                 occluded_cam,
                 resize_input,
                 origin,
                 pillar_arena,
                 config,
                 out_cam) == game_core::ErrorCode::Ok,
             "Spring-arm occlusion update succeeds") &&
         ok;
    const float expected_pulled_distance{4.0F - config.collision_margin_meters};
    ok = check(
             nearly_equal(occluded_cam.current_distance_meters, expected_pulled_distance, kTolerance) &&
                 nearly_equal(out_cam.eye.z, expected_pulled_distance, kTolerance) &&
                 nearly_equal(out_cam.aspect_ratio, 2.0F, kTolerance),
             "Pillar pulls camera forward by collision_margin and aspect matches 1600x800 (2.0)") &&
         ok;

    // Pitching sharply downward (negative pitch lowers eye toward ground) must maintain floor clearance.
    game_core::OrbitCameraState low_cam{};
    low_cam.yaw_radians = 0.0F;
    low_cam.pitch_radians = config.min_pitch_radians;
    low_cam.target_distance_meters = 10.0F;
    const game_core::InputFrame idle_input{};
    ok = check(
             game_core::update_orbit_camera_3d(
                 low_cam,
                 idle_input,
                 origin,
                 empty_arena,
                 config,
                 out_cam) == game_core::ErrorCode::Ok &&
                 out_cam.eye.y >= (empty_arena.ground_y + config.min_eye_height_above_ground - kTolerance) &&
                 game_core::validate_camera_state_3d(out_cam) == game_core::ErrorCode::Ok,
             "Low pitch preserves min_eye_height_above_ground and yields valid CameraState3D") &&
         ok;

    // Reject invalid CameraConfig and non-finite player position cleanly.
    game_core::CameraConfig bad_config{};
    bad_config.min_distance_meters = 12.0F;
    bad_config.max_distance_meters = 8.0F;
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};
    ok = check(
             game_core::validate_camera_config(bad_config) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::update_orbit_camera_3d(
                     low_cam,
                     idle_input,
                     game_core::Vec3f{nan_val, 0.0F, 0.0F},
                     empty_arena,
                     config,
                     out_cam) == game_core::ErrorCode::InvalidArgument,
             "Invalid CameraConfig and NaN player position return InvalidArgument") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_orbit_camera_3d CTest suite.
 *
 * @return 0 if all test groups succeed; 1 if any assertion fails.
 */
int main() {
    // Execute every test group unconditionally so all failing invariants log in one run.
    bool all_ok{true};
    all_ok = test_orbit_controls_and_clamps() && all_ok;
    all_ok = test_zoom_occlusion_floor_and_aspect() && all_ok;
    return all_ok ? 0 : 1;
}
