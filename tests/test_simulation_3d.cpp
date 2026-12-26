#include "simulation_3d.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <type_traits>

// Compile-time check confirming WorldState3D remains trivially copyable for snapshot/replay use.
static_assert(
    std::is_trivially_copyable_v<game_core::WorldState3D>,
    "WorldState3D must be trivially copyable");

namespace {

// 1.0e-4F tolerance handles single-precision trig and multi-tick float integration checks.
constexpr float kTolerance{1.0e-4F};

// 5U debug lines = 4 arena perimeter edges + 1 player forward-facing ray.
constexpr std::size_t kExpectedDebugLineCount{5U};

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
    // Print failure immediately so CTest pinpoints the broken simulation invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies lifecycle guards on init_world_3d and tick_3d (uninitialized/invalid inputs).
 *
 * @return true if all guard assertions pass; false otherwise.
 */
[[nodiscard]] bool test_lifecycle_and_validation_guards() noexcept {
    bool ok{true};

    // Calling tick_3d before init_world_3d must return InvalidArgument and clear out_scene.
    game_core::WorldState3D uninit_world{};
    game_core::RenderScene3D scene{};
    (void)scene.push_mesh(game_core::DrawMeshCommand{});
    const game_core::InputFrame idle{};
    ok = check(
             game_core::tick_3d(uninit_world, idle, scene) ==
                     game_core::ErrorCode::InvalidArgument &&
                 scene.mesh_count() == 0U && scene.line_count() == 0U,
             "tick_3d on uninitialized WorldState3D returns InvalidArgument and clears out_scene") &&
         ok;

    // Invalid movement or camera configs must be rejected by init_world_3d.
    game_core::WorldState3D bad_move_world{};
    bad_move_world.movement_config.run_speed_mps = -1.0F;
    game_core::WorldState3D bad_cam_world{};
    bad_cam_world.camera_config.min_distance_meters = 20.0F;
    ok = check(
             game_core::init_world_3d(bad_move_world) == game_core::ErrorCode::InvalidArgument &&
                 (!bad_move_world.initialized) &&
                 game_core::init_world_3d(bad_cam_world) == game_core::ErrorCode::InvalidArgument &&
                 (!bad_cam_world.initialized),
             "init_world_3d rejects invalid MovementConfig and CameraConfig") &&
         ok;

    // Invalid InputFrame (dt_seconds == 0) must return InvalidArgument on initialized world.
    game_core::WorldState3D valid_world{};
    ok = check(
             game_core::init_world_3d(valid_world) == game_core::ErrorCode::Ok &&
                 valid_world.initialized,
             "init_world_3d succeeds with default configs") &&
         ok;
    game_core::InputFrame bad_input{};
    bad_input.dt_seconds = 0.0F;
    ok = check(
             game_core::tick_3d(valid_world, bad_input, scene) ==
                     game_core::ErrorCode::InvalidArgument &&
                 valid_world.tick_count == 0ULL,
             "tick_3d rejects invalid InputFrame without incrementing tick_count") &&
         ok;

    return ok;
}

/**
 * @brief Verifies LMB free-orbit vs RMB steer-orbit, movement/sprint/jump tints, and scene output.
 *
 * @return true if all Hybrid MMO control and RenderScene3D emission checks pass; false otherwise.
 */
[[nodiscard]] bool test_hybrid_camera_controls_and_scene_emission() noexcept {
    bool ok{true};
    game_core::WorldState3D world{};
    game_core::RenderScene3D scene{};
    (void)game_core::init_world_3d(world);

    // LMB drag orbits camera without rotating player.facing_yaw_radians.
    game_core::InputFrame lmb_drag{};
    lmb_drag.mouse_left_held = true;
    lmb_drag.look_delta_x = 120.0F;
    // 10 ticks of LMB drag confirms sustained camera yaw rotation while character stays facing -Z.
    constexpr std::size_t kOrbitTicks{10U};
    for (std::size_t i{0U}; i < kOrbitTicks; ++i) {
        ok = check(
                 game_core::tick_3d(world, lmb_drag, scene) == game_core::ErrorCode::Ok,
                 "LMB free-orbit tick succeeds") &&
             ok;
    }
    ok = check(
             std::fabs(world.camera.yaw_radians) > 0.1F &&
                 nearly_equal(world.player.facing_yaw_radians, 0.0F, kTolerance),
             "LMB drag orbits camera without turning player.facing_yaw_radians") &&
         ok;

    // RMB drag orbits camera AND steers player.facing_yaw_radians toward camera.yaw_radians.
    game_core::InputFrame rmb_drag{};
    rmb_drag.mouse_right_held = true;
    rmb_drag.look_delta_x = -20.0F;
    // 25 ticks gives turn_speed plenty of time to align character facing with camera yaw.
    constexpr std::size_t kSteerTicks{25U};
    for (std::size_t i{0U}; i < kSteerTicks; ++i) {
        (void)game_core::tick_3d(world, rmb_drag, scene);
    }
    ok = check(
             std::fabs(world.player.facing_yaw_radians) > 0.1F &&
                 nearly_equal(
                     world.player.facing_yaw_radians,
                     world.camera.yaw_radians,
                     0.15F),
             "RMB drag orbits camera and steers player facing toward camera yaw") &&
         ok;

    // Verify scene emission counts: 1 GroundGrid + block_count Boxes + 1 CharacterProxy, 5 lines.
    const std::size_t expected_meshes{world.arena.block_count + 2U};
    const auto ground_cmd{scene.get_mesh(0U)};
    const auto player_cmd{scene.get_mesh(expected_meshes - 1U)};
    ok = check(
             scene.mesh_count() == expected_meshes && scene.line_count() == kExpectedDebugLineCount &&
                 ground_cmd.has_value() && ground_cmd->mesh_id == game_core::MeshId::GroundGrid &&
                 player_cmd.has_value() &&
                 player_cmd->mesh_id == game_core::MeshId::CharacterProxy &&
                 game_core::validate_camera_state_3d(scene.camera()) == game_core::ErrorCode::Ok,
             "tick_3d emits GroundGrid, all arena Boxes, CharacterProxy, 5 debug lines, valid camera") &&
         ok;

    // Verify sprint and airborne jump states alter CharacterProxy color cleanly.
    const game_core::ColorRgba idle_color{player_cmd.has_value() ? player_cmd->color : game_core::ColorRgba{}};

    game_core::InputFrame sprint_input{};
    sprint_input.move_up = true;
    sprint_input.sprint_held = true;
    (void)game_core::tick_3d(world, sprint_input, scene);
    const auto sprint_player_cmd{scene.get_mesh(expected_meshes - 1U)};

    game_core::InputFrame jump_input{};
    jump_input.jump_pressed = true;
    jump_input.jump_held = true;
    (void)game_core::tick_3d(world, jump_input, scene);
    const auto jump_player_cmd{scene.get_mesh(expected_meshes - 1U)};

    ok = check(
             sprint_player_cmd.has_value() && jump_player_cmd.has_value() &&
                 sprint_player_cmd->color.r != idle_color.r &&
                 jump_player_cmd->color.b != sprint_player_cmd->color.b && (!world.player.grounded),
             "CharacterProxy tint distinguishes grounded/idle, sprinting, and airborne states") &&
         ok;

    return ok;
}

/**
 * @brief Verifies bit-identical deterministic replay across two independent WorldState3D instances.
 *
 * @return true if both replays yield identical player, camera, tick, and RenderScene3D output.
 */
[[nodiscard]] bool test_deterministic_replay() noexcept {
    bool ok{true};
    game_core::WorldState3D world_a{};
    game_core::WorldState3D world_b{};
    game_core::RenderScene3D scene_a{};
    game_core::RenderScene3D scene_b{};
    (void)game_core::init_world_3d(world_a);
    (void)game_core::init_world_3d(world_b);

    // 45 ticks exercises forward run, RMB orbit, sprint, scroll zoom, and a jump arc.
    constexpr std::size_t kReplayTicks{45U};
    for (std::size_t t{0U}; t < kReplayTicks; ++t) {
        game_core::InputFrame input{};
        input.tick_index = static_cast<std::uint64_t>(t);
        input.move_up = (t < 35U);
        input.move_right = (t >= 10U) && (t < 30U);
        input.sprint_held = (t >= 5U) && (t < 25U);
        input.mouse_right_held = (t >= 8U) && (t < 20U);
        input.look_delta_x = input.mouse_right_held ? 14.0F : 0.0F;
        input.look_delta_y = input.mouse_right_held ? 4.0F : 0.0F;
        input.zoom_delta = (t == 12U) ? 2.0F : 0.0F;
        input.jump_pressed = (t == 15U);
        input.jump_held = (t >= 15U) && (t < 20U);

        ok = check(
                 game_core::tick_3d(world_a, input, scene_a) == game_core::ErrorCode::Ok &&
                     game_core::tick_3d(world_b, input, scene_b) == game_core::ErrorCode::Ok,
                 "Replay tick succeeds on both worlds") &&
             ok;
    }

    // Verify exact equality of tick count, player kinematics, camera state, and emitted scene.
    const auto player_a{scene_a.get_mesh(scene_a.mesh_count() - 1U)};
    const auto player_b{scene_b.get_mesh(scene_b.mesh_count() - 1U)};
    ok = check(
             world_a.tick_count == kReplayTicks && world_a.tick_count == world_b.tick_count &&
                 world_a.player.position.x == world_b.player.position.x &&
                 world_a.player.position.y == world_b.player.position.y &&
                 world_a.player.position.z == world_b.player.position.z &&
                 world_a.player.velocity.x == world_b.player.velocity.x &&
                 world_a.player.velocity.y == world_b.player.velocity.y &&
                 world_a.player.velocity.z == world_b.player.velocity.z &&
                 world_a.player.facing_yaw_radians == world_b.player.facing_yaw_radians &&
                 world_a.camera.yaw_radians == world_b.camera.yaw_radians &&
                 world_a.camera.pitch_radians == world_b.camera.pitch_radians &&
                 world_a.camera.current_distance_meters == world_b.camera.current_distance_meters &&
                 scene_a.mesh_count() == scene_b.mesh_count() &&
                 scene_a.line_count() == scene_b.line_count() &&
                 scene_a.camera().eye.x == scene_b.camera().eye.x &&
                 scene_a.camera().eye.y == scene_b.camera().eye.y &&
                 scene_a.camera().eye.z == scene_b.camera().eye.z &&
                 player_a.has_value() && player_b.has_value() &&
                 player_a->transform.position.x == player_b->transform.position.x &&
                 player_a->transform.position.y == player_b->transform.position.y &&
                 player_a->transform.position.z == player_b->transform.position.z,
             "Identical input sequence yields bit-identical WorldState3D and RenderScene3D") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_simulation_3d CTest suite.
 *
 * @return 0 if all test groups succeed; 1 if any assertion fails.
 */
int main() {
    // Run every test group unconditionally so all failures are printed in one execution.
    bool all_ok{true};
    all_ok = test_lifecycle_and_validation_guards() && all_ok;
    all_ok = test_hybrid_camera_controls_and_scene_emission() && all_ok;
    all_ok = test_deterministic_replay() && all_ok;
    return all_ok ? 0 : 1;
}
