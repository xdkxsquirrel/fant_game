#include "player_combat.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <type_traits>

// Compile-time contract verification: player combat state must remain trivially copyable.
static_assert(
    std::is_trivially_copyable_v<game_core::ActiveSkillVisual>,
    "ActiveSkillVisual must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::PlayerCombatState>,
    "PlayerCombatState must be trivially copyable");

namespace {

// 1.0e-4F tolerance handles single-precision damage, timing, and direction comparisons.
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
 * @brief Evaluates a test assertion and prints a failure diagnostic to stderr when false.
 *
 * @param condition Assertion result to check.
 * @param message Human-readable label describing the check.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Emit failure lines immediately so CTest pinpoints the broken player-combat invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies QuickSlash full move speed, single-hit arc damage, behind miss, and cooldown.
 *
 * @return true if all QuickSlash assertions pass; false otherwise.
 */
[[nodiscard]] bool test_quick_slash() noexcept {
    bool ok{true};
    const game_core::ArenaGeometry3D arena{};
    const game_core::MovementConfig move_cfg{};
    const game_core::CameraConfig cam_cfg{};
    const game_core::OrbitCameraState cam{};

    // Spawn two targets: one straight ahead (-Z, 2.0 m) and one directly behind (+Z, 2.0 m).
    game_core::CombatEntityPool enemies{game_core::build_default_combat_enemies()};
    enemies.enemies[0U].position = game_core::Vec3f{0.0F, 0.0F, -2.0F};
    enemies.enemies[1U].position = game_core::Vec3f{0.0F, 0.0F, 2.0F};
    const float front_start_hp{enemies.enemies[0U].health.current_hp};
    const float back_start_hp{enemies.enemies[1U].health.current_hp};

    game_core::Player3DState player{};
    game_core::PlayerCombatState combat{};
    game_core::ProjectilePool projectiles{};
    game_core::MovementModifier mod{};

    // Press key 1 (QuickSlash) and step through windup (0.06s), active (0.14s), and recovery (0.12s).
    game_core::InputFrame press_1{};
    press_1.skill_held[0U] = true;
    press_1.skill_pressed[0U] = true;
    ok = check(
             game_core::step_player_combat(
                 combat,
                 player,
                 press_1,
                 cam,
                 cam_cfg,
                 arena,
                 move_cfg,
                 enemies,
                 projectiles,
                 mod) == game_core::ErrorCode::Ok &&
                 nearly_equal(mod.speed_multiplier, 1.0F, kTolerance) &&
                 mod.allow_sprint && mod.snap_facing_to_camera,
             "QuickSlash launches at full 1.0x move speed with sprint allowed and snap facing") &&
         ok;

    // 25 ticks (~0.416 s) covers windup + full active + recovery while still inside 0.45 s CD.
    constexpr std::size_t kSlashTicks{25U};
    const game_core::InputFrame idle{};
    bool saw_slash_visual{false};
    for (std::size_t t{0U}; t < kSlashTicks; ++t) {
        (void)game_core::step_player_combat(
            combat,
            player,
            idle,
            cam,
            cam_cfg,
            arena,
            move_cfg,
            enemies,
            projectiles,
            mod);
        if (combat.active_visual.active &&
            (combat.active_visual.shape == game_core::SkillShape::MeleeArc)) {
            saw_slash_visual = true;
        }
    }

    ok = check(
             saw_slash_visual &&
                 nearly_equal(enemies.enemies[0U].health.current_hp, front_start_hp - 20.0F, kTolerance) &&
                 nearly_equal(enemies.enemies[1U].health.current_hp, back_start_hp, kTolerance) &&
                 combat.phase == game_core::CastPhase::Idle &&
                 combat.cooldowns_remaining[0U] > 0.0F,
             "QuickSlash hits front enemy exactly once (20 dmg), misses behind, and sets cooldown") &&
         ok;

    // Pressing key 1 immediately while cooldown > 0 must not start another swing.
    (void)game_core::step_player_combat(
        combat,
        player,
        press_1,
        cam,
        cam_cfg,
        arena,
        move_cfg,
        enemies,
        projectiles,
        mod);
    ok = check(
             combat.phase == game_core::CastPhase::Idle,
             "QuickSlash cannot re-trigger while cooldown remains active") &&
         ok;

    return ok;
}

/**
 * @brief Verifies ChargedThrust 0.45x move slow and early-release vs full-charge damage/reach.
 *
 * @return true if all ChargedThrust assertions pass; false otherwise.
 */
[[nodiscard]] bool test_charged_thrust_scaling_and_slow() noexcept {
    bool ok{true};
    const game_core::ArenaGeometry3D arena{};
    const game_core::MovementConfig move_cfg{};
    const game_core::CameraConfig cam_cfg{};
    const game_core::OrbitCameraState cam{};

    // Case A: Early release after min_charge (0.25 s) hits close target (3.0 m) for partial damage,
    // and misses far target (4.8 m, only reachable at full 5.2 m charge).
    game_core::CombatEntityPool early_enemies{game_core::build_default_combat_enemies()};
    early_enemies.enemies[0U].position = game_core::Vec3f{0.0F, 0.0F, -3.0F};
    early_enemies.enemies[1U].position = game_core::Vec3f{0.0F, 0.0F, -4.8F};
    const float close_hp0{early_enemies.enemies[0U].health.current_hp};
    const float far_hp0{early_enemies.enemies[1U].health.current_hp};

    game_core::Player3DState player{};
    game_core::PlayerCombatState early_combat{};
    game_core::ProjectilePool projectiles{};
    game_core::MovementModifier mod{};

    game_core::InputFrame press_2{};
    press_2.skill_held[1U] = true;
    press_2.skill_pressed[1U] = true;
    (void)game_core::step_player_combat(
        early_combat,
        player,
        press_2,
        cam,
        cam_cfg,
        arena,
        move_cfg,
        early_enemies,
        projectiles,
        mod);
    ok = check(
             early_combat.phase == game_core::CastPhase::Charging &&
                 nearly_equal(mod.speed_multiplier, 0.45F, kTolerance) && (!mod.allow_sprint),
             "ChargedThrust enforces 0.45x speed multiplier and disables sprint while charging") &&
         ok;

    // Hold key 2 for 16 ticks (~0.267 s >= 0.25 s min_charge), then release and step active phase.
    game_core::InputFrame hold_2{};
    hold_2.skill_held[1U] = true;
    constexpr std::size_t kEarlyHoldTicks{16U};
    for (std::size_t t{0U}; t < kEarlyHoldTicks; ++t) {
        (void)game_core::step_player_combat(
            early_combat,
            player,
            hold_2,
            cam,
            cam_cfg,
            arena,
            move_cfg,
            early_enemies,
            projectiles,
            mod);
    }
    const game_core::InputFrame release_2{};
    for (std::size_t t{0U}; t < 6U; ++t) {
        (void)game_core::step_player_combat(
            early_combat,
            player,
            release_2,
            cam,
            cam_cfg,
            arena,
            move_cfg,
            early_enemies,
            projectiles,
            mod);
    }
    const float early_damage{close_hp0 - early_enemies.enemies[0U].health.current_hp};

    // Case B: Full hold for 62 ticks (> 1.0 s max_cast) auto-fires at 100% charge, hitting both targets.
    game_core::CombatEntityPool full_enemies{game_core::build_default_combat_enemies()};
    full_enemies.enemies[0U].position = game_core::Vec3f{0.0F, 0.0F, -3.0F};
    full_enemies.enemies[1U].position = game_core::Vec3f{0.0F, 0.0F, -4.8F};
    game_core::PlayerCombatState full_combat{};
    (void)game_core::step_player_combat(
        full_combat,
        player,
        press_2,
        cam,
        cam_cfg,
        arena,
        move_cfg,
        full_enemies,
        projectiles,
        mod);
    // 65 ticks (~1.08 s) exceeds 1.0 s max_cast and executes Active thrust resolution.
    constexpr std::size_t kFullChargeTicks{65U};
    for (std::size_t t{0U}; t < kFullChargeTicks; ++t) {
        (void)game_core::step_player_combat(
            full_combat,
            player,
            hold_2,
            cam,
            cam_cfg,
            arena,
            move_cfg,
            full_enemies,
            projectiles,
            mod);
    }
    const float full_damage{close_hp0 - full_enemies.enemies[0U].health.current_hp};

    ok = check(
             early_damage > 28.0F && early_damage < 45.0F &&
                 nearly_equal(early_enemies.enemies[1U].health.current_hp, far_hp0, kTolerance) &&
                 full_damage > (early_damage + 20.0F) &&
                 full_enemies.enemies[1U].health.current_hp < far_hp0,
             "Full-charge thrust deals higher damage and reaches 4.8 m target missed by early release") &&
         ok;

    return ok;
}

/**
 * @brief Verifies RangedBolt 0.75x moving cast, single linear bolt spawn, and Hybrid vs Crosshair aim.
 *
 * @return true if all RangedBolt assertions pass; false otherwise.
 */
[[nodiscard]] bool test_ranged_bolt_and_aim_modes() noexcept {
    bool ok{true};
    const game_core::ArenaGeometry3D arena{};
    const game_core::MovementConfig move_cfg{};
    const game_core::CameraConfig cam_cfg{};
    game_core::OrbitCameraState cam{};
    cam.yaw_radians = 0.0F;
    // -0.35 rad pitch tilts camera eye downward looking UP toward elevated platforms in crosshair mode.
    cam.pitch_radians = -0.35F;

    const game_core::Vec3f feet{0.0F, 0.0F, 0.0F};
    const game_core::Vec3f chest{0.0F, 1.17F, 0.0F};
    const game_core::Vec3f hybrid_dir{
        game_core::compute_ranged_aim_direction(chest, cam, cam_cfg, arena, feet, false)};
    const game_core::Vec3f crosshair_dir{
        game_core::compute_ranged_aim_direction(chest, cam, cam_cfg, arena, feet, true)};
    ok = check(
             nearly_equal(hybrid_dir.y, 0.0F, kTolerance) &&
                 nearly_equal(hybrid_dir.z, -1.0F, kTolerance) && crosshair_dir.y > 0.25F &&
                 crosshair_dir.z < -0.5F,
             "Hybrid mode aims horizontally (-Z) while Crosshair mode pitches cleanly along camera ray") &&
         ok;

    // Trigger RangedBolt (key 3) and step through 0.40 s moving cast + 0.08 s active launch.
    game_core::Player3DState player{};
    game_core::PlayerCombatState combat{};
    game_core::CombatEntityPool enemies{};
    game_core::ProjectilePool projectiles{};
    game_core::MovementModifier mod{};

    game_core::InputFrame press_3{};
    press_3.skill_held[2U] = true;
    press_3.skill_pressed[2U] = true;
    (void)game_core::step_player_combat(
        combat,
        player,
        press_3,
        cam,
        cam_cfg,
        arena,
        move_cfg,
        enemies,
        projectiles,
        mod);
    ok = check(
             combat.phase == game_core::CastPhase::Charging &&
                 nearly_equal(mod.speed_multiplier, 0.75F, kTolerance) && (!mod.allow_sprint),
             "RangedBolt enforces 0.75x moving-cast speed multiplier and disables sprint") &&
         ok;

    // 32 ticks (~0.53 s) completes the 0.40 s cast + 0.08 s active phase; strictly 1 bolt must spawn.
    constexpr std::size_t kCastTicks{32U};
    const game_core::InputFrame idle{};
    for (std::size_t t{0U}; t < kCastTicks; ++t) {
        (void)game_core::step_player_combat(
            combat,
            player,
            idle,
            cam,
            cam_cfg,
            arena,
            move_cfg,
            enemies,
            projectiles,
            mod);
    }

    std::size_t active_bolts{0U};
    for (const game_core::Projectile3D& p : projectiles.projectiles) {
        if (p.active) {
            ++active_bolts;
        }
    }
    ok = check(
             active_bolts == 1U && nearly_equal(projectiles.projectiles[0U].velocity.z, -26.0F, kTolerance),
             "RangedBolt spawns strictly one linear 26 m/s projectile along camera forward") &&
         ok;

    return ok;
}

/**
 * @brief Verifies DodgeDash cast-cancel, directional velocity, i-frames, cooldown, and respawn.
 *
 * @return true if all DodgeDash and player respawn assertions pass; false otherwise.
 */
[[nodiscard]] bool test_dodge_dash_and_respawn() noexcept {
    bool ok{true};
    const game_core::ArenaGeometry3D arena{};
    const game_core::MovementConfig move_cfg{};
    const game_core::CameraConfig cam_cfg{};
    const game_core::OrbitCameraState cam{};

    game_core::Player3DState player{};
    game_core::PlayerCombatState combat{};
    game_core::CombatEntityPool enemies{};
    game_core::ProjectilePool projectiles{};
    game_core::MovementModifier mod{};

    // Start charging ChargedThrust (key 2), then immediately cancel it with DodgeDash (key 4 + D).
    game_core::InputFrame press_2{};
    press_2.skill_held[1U] = true;
    press_2.skill_pressed[1U] = true;
    (void)game_core::step_player_combat(
        combat,
        player,
        press_2,
        cam,
        cam_cfg,
        arena,
        move_cfg,
        enemies,
        projectiles,
        mod);

    game_core::InputFrame dodge_right{};
    dodge_right.move_right = true;
    dodge_right.skill_held[3U] = true;
    dodge_right.skill_pressed[3U] = true;
    (void)game_core::step_player_combat(
        combat,
        player,
        dodge_right,
        cam,
        cam_cfg,
        arena,
        move_cfg,
        enemies,
        projectiles,
        mod);

    ok = check(
             combat.phase == game_core::CastPhase::Active &&
                 combat.active_skill == game_core::SkillId::DodgeDash &&
                 mod.dash_override_active && nearly_equal(mod.dash_velocity_xz.x, 17.5F, kTolerance) &&
                 combat.health.iframe_timer_seconds > 0.20F && combat.cooldowns_remaining[3U] > 1.5F &&
                 nearly_equal(combat.cooldowns_remaining[1U], 0.0F, kTolerance),
             "DodgeDash cancels charge, emits +X 17.5 m/s velocity, grants i-frames, preserves cancelled skill CD") &&
         ok;

    // Defeat the player away from origin, verify movement is zeroed, and confirm respawn after 2.5 s.
    player.position = game_core::Vec3f{12.0F, 0.0F, -9.0F};
    combat.health.iframe_timer_seconds = 0.0F;
    (void)game_core::apply_damage(combat.health, 150.0F, game_core::kDefaultHitFlashSeconds);
    const game_core::InputFrame idle{};
    (void)game_core::step_player_combat(
        combat,
        player,
        idle,
        cam,
        cam_cfg,
        arena,
        move_cfg,
        enemies,
        projectiles,
        mod);
    ok = check(
             (!combat.health.alive) && combat.awaiting_respawn &&
                 nearly_equal(mod.speed_multiplier, 0.0F, kTolerance),
             "Defeated player zeroes movement speed and starts respawn countdown") &&
         ok;

    // 155 ticks (~2.58 s > 2.5 s) completes automatic sandbox respawn at (0, ground_y, 0).
    constexpr std::size_t kRespawnTicks{155U};
    for (std::size_t t{0U}; t < kRespawnTicks; ++t) {
        (void)game_core::step_player_combat(
            combat,
            player,
            idle,
            cam,
            cam_cfg,
            arena,
            move_cfg,
            enemies,
            projectiles,
            mod);
    }
    ok = check(
             combat.health.alive &&
                 nearly_equal(combat.health.current_hp, combat.health.max_hp, kTolerance) &&
                 nearly_equal(player.position.x, 0.0F, kTolerance) &&
                 nearly_equal(player.position.z, 0.0F, kTolerance),
             "Player cleanly respawns at origin with full HP after 2.5 s delay") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_player_combat CTest suite.
 *
 * @return 0 if all test groups pass; 1 if any assertion fails.
 */
int main() {
    // Run every test group unconditionally so all failures report in a single pass.
    bool all_ok{true};
    all_ok = test_quick_slash() && all_ok;
    all_ok = test_charged_thrust_scaling_and_slow() && all_ok;
    all_ok = test_ranged_bolt_and_aim_modes() && all_ok;
    all_ok = test_dodge_dash_and_respawn() && all_ok;
    return all_ok ? 0 : 1;
}
