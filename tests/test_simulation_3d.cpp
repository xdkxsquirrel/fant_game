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

    // Invalid movement, camera, or enemy AI configs must be rejected by init_world_3d.
    game_core::WorldState3D bad_move_world{};
    bad_move_world.movement_config.run_speed_mps = -1.0F;
    game_core::WorldState3D bad_cam_world{};
    bad_cam_world.camera_config.min_distance_meters = 20.0F;
    game_core::WorldState3D bad_ai_world{};
    bad_ai_world.enemy_ai_config.striker_damage = 0.0F;
    ok = check(
             game_core::init_world_3d(bad_move_world) == game_core::ErrorCode::InvalidArgument &&
                 (!bad_move_world.initialized) &&
                 game_core::init_world_3d(bad_cam_world) == game_core::ErrorCode::InvalidArgument &&
                 (!bad_cam_world.initialized) &&
                 game_core::init_world_3d(bad_ai_world) == game_core::ErrorCode::InvalidArgument &&
                 (!bad_ai_world.initialized),
             "init_world_3d rejects invalid MovementConfig, CameraConfig, and EnemyAiConfig") &&
         ok;

    // Invalid InputFrame (dt_seconds == 0) must return InvalidArgument on initialized world.
    game_core::WorldState3D valid_world{};
    ok = check(
             game_core::init_world_3d(valid_world) == game_core::ErrorCode::Ok &&
                 valid_world.initialized && valid_world.enemies.enemy_count == 2U,
             "init_world_3d succeeds with default configs and spawns 2 default enemies") &&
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

    // Verify scene counts: 1 GroundGrid + block_count Boxes + 1 Player + 2*(1 enemy + 2 HP bar) = +8.
    const std::size_t player_mesh_index{world.arena.block_count + 1U};
    const std::size_t expected_idle_meshes{world.arena.block_count + 8U};
    const auto ground_cmd{scene.get_mesh(0U)};
    const auto player_cmd{scene.get_mesh(player_mesh_index)};
    ok = check(
             scene.mesh_count() == expected_idle_meshes && scene.line_count() == kExpectedDebugLineCount &&
                 ground_cmd.has_value() && ground_cmd->mesh_id == game_core::MeshId::GroundGrid &&
                 player_cmd.has_value() &&
                 player_cmd->mesh_id == game_core::MeshId::CharacterProxy &&
                 game_core::validate_camera_state_3d(scene.camera()) == game_core::ErrorCode::Ok,
             "tick_3d emits GroundGrid, arena Boxes, Player, 2 enemies + HP bars, 5 lines, valid camera") &&
         ok;

    // Verify sprint and airborne jump states alter CharacterProxy color cleanly.
    const game_core::ColorRgba idle_color{player_cmd.has_value() ? player_cmd->color : game_core::ColorRgba{}};

    game_core::InputFrame sprint_input{};
    sprint_input.move_up = true;
    sprint_input.sprint_held = true;
    (void)game_core::tick_3d(world, sprint_input, scene);
    const auto sprint_player_cmd{scene.get_mesh(player_mesh_index)};

    game_core::InputFrame jump_input{};
    jump_input.jump_pressed = true;
    jump_input.jump_held = true;
    (void)game_core::tick_3d(world, jump_input, scene);
    const auto jump_player_cmd{scene.get_mesh(player_mesh_index)};

    ok = check(
             sprint_player_cmd.has_value() && jump_player_cmd.has_value() &&
                 sprint_player_cmd->color.r != idle_color.r &&
                 jump_player_cmd->color.b != sprint_player_cmd->color.b && (!world.player.grounded),
             "CharacterProxy tint distinguishes grounded/idle, sprinting, and airborne states") &&
         ok;

    // Crosshair toggle orbits camera without LMB/RMB and adds the 4-line '+' reticle (5 + 4 = 9 lines).
    const float yaw_before_crosshair{world.camera.yaw_radians};
    game_core::InputFrame crosshair_input{};
    crosshair_input.crosshair_cam_active = true;
    crosshair_input.look_delta_x = 80.0F;
    (void)game_core::tick_3d(world, crosshair_input, scene);
    ok = check(
             (!nearly_equal(world.camera.yaw_radians, yaw_before_crosshair, kTolerance)) &&
                 scene.line_count() == (kExpectedDebugLineCount + 4U),
             "crosshair_cam_active orbits without LMB/RMB and emits 4-line crosshair reticle") &&
         ok;

    return ok;
}

/**
 * @brief Verifies integrated QuickSlash, ChargedThrust slow/damage, RangedBolt, and Striker dodge.
 *
 * @return true if all end-to-end 3D skill-shot combat scenarios pass; false otherwise.
 */
[[nodiscard]] bool test_integrated_skillshot_combat() noexcept {
    bool ok{true};
    game_core::WorldState3D world{};
    game_core::RenderScene3D scene{};
    (void)game_core::init_world_3d(world);

    // Scenario 1: Move close to TrainingDummy (z = -6.5), trigger QuickSlash (key 1) at full speed.
    world.player.position = game_core::Vec3f{0.0F, 0.0F, -4.5F};
    const float dummy_hp0{world.enemies.enemies[0U].health.current_hp};
    game_core::InputFrame slash_run{};
    slash_run.move_left = true;
    slash_run.skill_held[0U] = true;
    slash_run.skill_pressed[0U] = true;
    (void)game_core::tick_3d(world, slash_run, scene);

    bool saw_slash_lines{false};
    game_core::InputFrame run_left{};
    run_left.move_left = true;
    // 16 ticks (~0.27 s) completes QuickSlash windup + active sweep while running laterally.
    constexpr std::size_t kSlashRunTicks{16U};
    for (std::size_t t{0U}; t < kSlashRunTicks; ++t) {
        (void)game_core::tick_3d(world, run_left, scene);
        if (scene.line_count() >= (kExpectedDebugLineCount + 12U)) {
            saw_slash_lines = true;
        }
    }
    ok = check(
             saw_slash_lines &&
                 nearly_equal(world.enemies.enemies[0U].health.current_hp, dummy_hp0 - 20.0F, kTolerance) &&
                 nearly_equal(world.player.velocity.x, -world.movement_config.run_speed_mps, kTolerance),
             "Integrated QuickSlash damages TrainingDummy at full run speed and emits slash arc") &&
         ok;

    // Scenario 2: Hold ChargedThrust (key 2) while moving forward -> 0.45x slow, cast bar, heavy hit.
    (void)game_core::init_world_3d(world);
    world.player.position = game_core::Vec3f{0.0F, 0.0F, -2.5F};
    game_core::InputFrame thrust_start{};
    thrust_start.move_up = true;
    thrust_start.skill_held[1U] = true;
    thrust_start.skill_pressed[1U] = true;
    (void)game_core::tick_3d(world, thrust_start, scene);

    game_core::InputFrame thrust_hold{};
    thrust_hold.move_up = true;
    thrust_hold.skill_held[1U] = true;
    bool saw_cast_bar_and_slow{false};
    // 65 ticks (~1.08 s) charges to 100% and executes full-power thrust into TrainingDummy.
    constexpr std::size_t kChargeThrustTicks{65U};
    for (std::size_t t{0U}; t < kChargeThrustTicks; ++t) {
        (void)game_core::tick_3d(world, thrust_hold, scene);
        if ((t == 25U) &&
            nearly_equal(world.player.velocity.z, -(world.movement_config.run_speed_mps * 0.45F), 0.1F) &&
            (scene.mesh_count() >= (world.arena.block_count + 10U))) {
            saw_cast_bar_and_slow = true;
        }
    }
    ok = check(
             saw_cast_bar_and_slow &&
                 (world.enemies.enemies[0U].health.current_hp < (dummy_hp0 - 60.0F)),
             "Integrated ChargedThrust slows movement to 0.45x, emits cast bar, and deals heavy damage") &&
         ok;

    // Scenario 3: Moving-cast RangedBolt (key 3) applies 0.75x slow, spawns Sphere bolt, hits Dummy.
    (void)game_core::init_world_3d(world);
    world.player.position = game_core::Vec3f{0.0F, 0.0F, 4.0F};
    const float bolt_dummy_hp0{world.enemies.enemies[0U].health.current_hp};
    game_core::InputFrame bolt_press{};
    bolt_press.move_up = true;
    bolt_press.skill_held[2U] = true;
    bolt_press.skill_pressed[2U] = true;
    (void)game_core::tick_3d(world, bolt_press, scene);
    game_core::InputFrame walk_forward{};
    walk_forward.move_up = true;
    bool saw_bolt_slow{false};
    bool saw_sphere_mesh{false};
    // 55 ticks (~0.92 s) finishes 0.40 s cast and flies linear bolt into TrainingDummy at z = -6.5.
    constexpr std::size_t kBoltTicks{55U};
    for (std::size_t t{0U}; t < kBoltTicks; ++t) {
        const game_core::InputFrame step_in{(t < 15U) ? walk_forward : game_core::InputFrame{}};
        (void)game_core::tick_3d(world, step_in, scene);
        if ((t == 12U) &&
            nearly_equal(world.player.velocity.z, -(world.movement_config.run_speed_mps * 0.75F), 0.1F)) {
            saw_bolt_slow = true;
        }
        for (std::size_t m{0U}; m < scene.mesh_count(); ++m) {
            const auto cmd{scene.get_mesh(m)};
            if (cmd.has_value() && (cmd->mesh_id == game_core::MeshId::Sphere)) {
                saw_sphere_mesh = true;
            }
        }
    }
    const bool bolt_hit_dummy{
        nearly_equal(world.enemies.enemies[0U].health.current_hp, bolt_dummy_hp0 - 30.0F, kTolerance)};
    // Also aim straight at the NW pillar (-9, 0, -9) from (-9, 0, -4): pillar must block the bolt.
    world.player.position = game_core::Vec3f{-9.0F, 0.0F, -4.0F};
    world.enemies.enemies[0U].position = game_core::Vec3f{-9.0F, 0.0F, -12.0F};
    world.enemies.enemies[0U].spawn_position = world.enemies.enemies[0U].position;
    world.player_combat.cooldowns_remaining.fill(0.0F);
    const float blocked_dummy_hp0{world.enemies.enemies[0U].health.current_hp};
    game_core::InputFrame bolt_pillar{};
    bolt_pillar.skill_held[2U] = true;
    bolt_pillar.skill_pressed[2U] = true;
    (void)game_core::tick_3d(world, bolt_pillar, scene);
    for (std::size_t t{0U}; t < kBoltTicks; ++t) {
        (void)game_core::tick_3d(world, game_core::InputFrame{}, scene);
    }
    ok = check(
             saw_bolt_slow && saw_sphere_mesh && bolt_hit_dummy &&
                 nearly_equal(world.enemies.enemies[0U].health.current_hp, blocked_dummy_hp0, kTolerance),
             "Integrated RangedBolt applies 0.75x slow, emits Sphere bolt, hits Dummy, and blocks on pillar") &&
         ok;

    // Scenario 4: Aggro TelegraphStriker, observe 32 telegraph ring lines, DodgeDash (key 4) safely out.
    (void)game_core::init_world_3d(world);
    world.player.position = game_core::Vec3f{-6.0F, 0.0F, -9.5F};
    bool saw_telegraph_rings{false};
    bool dodged{false};
    // 75 ticks (~1.25 s) aggros Striker, triggers 0.85 s telegraph, dodges out, and resolves Attack.
    constexpr std::size_t kStrikerFightTicks{75U};
    for (std::size_t t{0U}; t < kStrikerFightTicks; ++t) {
        game_core::InputFrame step_in{};
        if ((!dodged) && (world.enemies.enemies[1U].ai_state == game_core::EnemyAiState::Telegraph) &&
            (world.enemies.enemies[1U].ai_timer_seconds > 0.55F)) {
            step_in.move_right = true;
            step_in.skill_held[3U] = true;
            step_in.skill_pressed[3U] = true;
            dodged = true;
        }
        (void)game_core::tick_3d(world, step_in, scene);
        if (scene.line_count() >= (kExpectedDebugLineCount + 32U)) {
            saw_telegraph_rings = true;
        }
    }
    ok = check(
             saw_telegraph_rings && dodged &&
                 nearly_equal(world.player_combat.health.current_hp, 100.0F, kTolerance),
             "TelegraphStriker emits AoE rings and DodgeDash avoids blast damage cleanly") &&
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

    // 60 ticks exercises forward run, RMB orbit, sprint, jump, QuickSlash, RangedBolt, and DodgeDash.
    constexpr std::size_t kReplayTicks{60U};
    for (std::size_t t{0U}; t < kReplayTicks; ++t) {
        game_core::InputFrame input{};
        input.tick_index = static_cast<std::uint64_t>(t);
        input.move_up = (t < 45U);
        input.move_right = (t >= 10U) && (t < 30U);
        input.sprint_held = (t >= 5U) && (t < 25U);
        input.mouse_right_held = (t >= 8U) && (t < 20U);
        input.look_delta_x = input.mouse_right_held ? 14.0F : 0.0F;
        input.look_delta_y = input.mouse_right_held ? 4.0F : 0.0F;
        input.zoom_delta = (t == 12U) ? 2.0F : 0.0F;
        input.jump_pressed = (t == 15U);
        input.jump_held = (t >= 15U) && (t < 20U);
        input.skill_pressed[0U] = (t == 22U);
        input.skill_held[0U] = (t == 22U);
        input.skill_pressed[2U] = (t == 32U);
        input.skill_held[2U] = (t == 32U);
        input.skill_pressed[3U] = (t == 50U);
        input.skill_held[3U] = (t == 50U);

        ok = check(
                 game_core::tick_3d(world_a, input, scene_a) == game_core::ErrorCode::Ok &&
                     game_core::tick_3d(world_b, input, scene_b) == game_core::ErrorCode::Ok,
                 "Replay tick succeeds on both worlds") &&
             ok;
    }

    // Verify exact equality of tick count, player/combat/enemy state, camera, and emitted scene.
    const auto player_a{scene_a.get_mesh(world_a.arena.block_count + 1U)};
    const auto player_b{scene_b.get_mesh(world_b.arena.block_count + 1U)};
    ok = check(
             world_a.tick_count == kReplayTicks && world_a.tick_count == world_b.tick_count &&
                 world_a.player.position.x == world_b.player.position.x &&
                 world_a.player.position.y == world_b.player.position.y &&
                 world_a.player.position.z == world_b.player.position.z &&
                 world_a.player.velocity.x == world_b.player.velocity.x &&
                 world_a.player.velocity.y == world_b.player.velocity.y &&
                 world_a.player.velocity.z == world_b.player.velocity.z &&
                 world_a.player.facing_yaw_radians == world_b.player.facing_yaw_radians &&
                 world_a.player_combat.phase == world_b.player_combat.phase &&
                 world_a.player_combat.health.current_hp == world_b.player_combat.health.current_hp &&
                 world_a.enemies.enemies[0U].health.current_hp ==
                     world_b.enemies.enemies[0U].health.current_hp &&
                 world_a.enemies.enemies[1U].position.x == world_b.enemies.enemies[1U].position.x &&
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
             "Identical combat input sequence yields bit-identical WorldState3D and RenderScene3D") &&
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
    all_ok = test_integrated_skillshot_combat() && all_ok;
    all_ok = test_deterministic_replay() && all_ok;
    return all_ok ? 0 : 1;
}
