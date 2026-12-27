#include "combat_visuals_3d.hpp"

#include <cstddef>
#include <cstdio>

namespace {

/**
 * @brief Compares two ColorRgba values for exact channel equality.
 *
 * @param lhs First color value.
 * @param rhs Second color value.
 * @return true if r, g, b, and a all match; false otherwise.
 */
[[nodiscard]] bool color_equal(
    const game_core::ColorRgba& lhs,
    const game_core::ColorRgba& rhs) noexcept {
    return (lhs.r == rhs.r) && (lhs.g == rhs.g) && (lhs.b == rhs.b) && (lhs.a == rhs.a);
}

/**
 * @brief Evaluates a test assertion and prints a failure diagnostic to stderr when false.
 *
 * @param condition Assertion result to check.
 * @param message Human-readable label describing the check.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Emit failure lines immediately so CTest pinpoints the broken visual emitter invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies select_player_combat_color strict priority ordering across all combat states.
 *
 * @return true if every priority transition produces a distinct expected color; false otherwise.
 */
[[nodiscard]] bool test_player_color_priority() noexcept {
    bool ok{true};
    game_core::Player3DState player{};
    game_core::PlayerCombatState combat{};

    // Collect canonical colors for each isolated state from lowest to highest priority.
    const game_core::ColorRgba grounded_c{game_core::select_player_combat_color(player, combat)};
    player.sprinting = true;
    const game_core::ColorRgba sprint_c{game_core::select_player_combat_color(player, combat)};
    player.grounded = false;
    const game_core::ColorRgba air_c{game_core::select_player_combat_color(player, combat)};
    combat.phase = game_core::CastPhase::Charging;
    const game_core::ColorRgba cast_c{game_core::select_player_combat_color(player, combat)};
    combat.health.iframe_timer_seconds = 0.2F;
    const game_core::ColorRgba iframe_c{game_core::select_player_combat_color(player, combat)};
    combat.health.hit_flash_timer_seconds = 0.1F;
    const game_core::ColorRgba flash_c{game_core::select_player_combat_color(player, combat)};
    combat.health.alive = false;
    const game_core::ColorRgba dead_c{game_core::select_player_combat_color(player, combat)};

    // Verify each higher-priority state strictly overrides lower-priority states with unique colors.
    ok = check(
             (!color_equal(grounded_c, sprint_c)) && (!color_equal(sprint_c, air_c)) &&
                 (!color_equal(air_c, cast_c)) && (!color_equal(cast_c, iframe_c)) &&
                 (!color_equal(iframe_c, flash_c)) && (!color_equal(flash_c, dead_c)) &&
                 flash_c.r == 255U && flash_c.g == 255U && flash_c.b == 255U,
             "select_player_combat_color enforces distinct tints across dead/flash/iframe/cast/move") &&
         ok;

    return ok;
}

/**
 * @brief Verifies emit_combat_meshes emits enemy proxies, HP/cast bars, projectiles, and guards full.
 *
 * @return true if all mesh emission and overflow assertions pass; false otherwise.
 */
[[nodiscard]] bool test_emit_combat_meshes() noexcept {
    bool ok{true};
    const game_core::Player3DState player{};
    const game_core::MovementConfig move_cfg{};
    game_core::PlayerCombatState combat{};
    const game_core::CombatEntityPool enemies{game_core::build_default_combat_enemies()};
    game_core::ProjectilePool projectiles{};
    game_core::RenderScene3D scene{};

    // Baseline: 2 living enemies (1 proxy + 2 HP bar boxes each = 6 meshes), full-HP idle player (0), 0 bolts.
    ok = check(
             game_core::emit_combat_meshes(player, combat, enemies, projectiles, move_cfg, 0.0F, scene) ==
                     game_core::ErrorCode::Ok &&
                 scene.mesh_count() == 6U,
             "Baseline emit_combat_meshes emits 2 enemy proxies + 4 HP bar boxes (6 meshes)") &&
         ok;

    // Damage player + enter Charging + spawn 1 bolt -> +2 player HP bar + 2 cast bar + 1 Sphere = 11 meshes.
    combat.health.current_hp = 60.0F;
    combat.phase = game_core::CastPhase::Charging;
    combat.active_skill = game_core::SkillId::ChargedThrust;
    combat.charge_ratio = 0.5F;
    combat.phase_elapsed_seconds = 0.5F;

    game_core::Projectile3D bolt{};
    bolt.owner_faction = game_core::EntityFaction::Player;
    bolt.position = game_core::Vec3f{0.0F, 1.2F, -3.0F};
    bolt.velocity = game_core::Vec3f{0.0F, 0.0F, -26.0F};
    bolt.radius_meters = 0.30F;
    bolt.damage = 30.0F;
    bolt.remaining_lifetime_seconds = 1.5F;
    (void)game_core::spawn_projectile(projectiles, bolt);

    scene.clear();
    ok = check(
             game_core::emit_combat_meshes(player, combat, enemies, projectiles, move_cfg, 0.0F, scene) ==
                     game_core::ErrorCode::Ok &&
                 scene.mesh_count() == 11U && scene.get_mesh(10U).has_value() &&
                 scene.get_mesh(10U)->mesh_id == game_core::MeshId::Sphere,
             "Damaged charging player + 1 bolt emits 11 meshes ending with MeshId::Sphere") &&
         ok;

    // Pre-fill RenderScene3D to mesh_capacity() and verify clean BufferFull propagation.
    while (scene.mesh_count() < scene.mesh_capacity()) {
        (void)scene.push_mesh(game_core::DrawMeshCommand{});
    }
    ok = check(
             game_core::emit_combat_meshes(player, combat, enemies, projectiles, move_cfg, 0.0F, scene) ==
                 game_core::ErrorCode::BufferFull,
             "emit_combat_meshes returns BufferFull cleanly when mesh buffer is saturated") &&
         ok;

    return ok;
}

/**
 * @brief Verifies emit_combat_debug_lines for slash arcs, thrust corridors, AoE rings, and crosshair.
 *
 * @return true if all debug-line emission and overflow assertions pass; false otherwise.
 */
[[nodiscard]] bool test_emit_combat_debug_lines() noexcept {
    bool ok{true};
    const game_core::Player3DState player{};
    const game_core::CameraState3D cam{};
    game_core::PlayerCombatState combat{};
    game_core::CombatEntityPool enemies{game_core::build_default_combat_enemies()};
    game_core::RenderScene3D scene{};

    // Case 1: Idle combat + Idle enemies + crosshair off -> 0 combat debug lines.
    ok = check(
             game_core::emit_combat_debug_lines(player, combat, enemies, cam, false, scene) ==
                     game_core::ErrorCode::Ok &&
                 scene.line_count() == 0U,
             "Idle state with crosshair off emits 0 combat debug lines") &&
         ok;

    // Case 2: Active QuickSlash (12 lines) + Striker Telegraph (32 lines) + crosshair on (4 lines) = 48 lines.
    combat.active_visual.active = true;
    combat.active_visual.shape = game_core::SkillShape::MeleeArc;
    combat.active_visual.origin = game_core::Vec3f{0.0F, 1.2F, 0.0F};
    combat.active_visual.range_meters = 2.8F;
    combat.active_visual.half_angle_radians = 0.96F;
    enemies.enemies[1U].ai_state = game_core::EnemyAiState::Telegraph;
    enemies.enemies[1U].ai_timer_seconds = 0.40F;

    scene.clear();
    ok = check(
             game_core::emit_combat_debug_lines(player, combat, enemies, cam, true, scene) ==
                     game_core::ErrorCode::Ok &&
                 scene.line_count() == 48U,
             "QuickSlash (12) + Striker Telegraph (32) + Crosshair (4) emits exactly 48 lines") &&
         ok;

    // Case 3: Charging ChargedThrust preview (12 lines) + Striker Attack flash (16 lines) + crosshair off = 28 lines.
    combat.active_visual.active = false;
    combat.phase = game_core::CastPhase::Charging;
    combat.active_skill = game_core::SkillId::ChargedThrust;
    combat.charge_ratio = 0.6F;
    combat.phase_elapsed_seconds = 0.6F;
    enemies.enemies[1U].ai_state = game_core::EnemyAiState::Attack;

    scene.clear();
    ok = check(
             game_core::emit_combat_debug_lines(player, combat, enemies, cam, false, scene) ==
                     game_core::ErrorCode::Ok &&
                 scene.line_count() == 28U,
             "Charging ChargedThrust preview (12) + Striker Attack ring (16) emits exactly 28 lines") &&
         ok;

    // Pre-fill RenderScene3D line buffer to line_capacity() and confirm BufferFull propagation.
    while (scene.line_count() < scene.line_capacity()) {
        (void)scene.push_line(game_core::DebugLineCommand{});
    }
    ok = check(
             game_core::emit_combat_debug_lines(player, combat, enemies, cam, true, scene) ==
                 game_core::ErrorCode::BufferFull,
             "emit_combat_debug_lines returns BufferFull cleanly when line buffer is saturated") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_combat_visuals_3d CTest suite.
 *
 * @return 0 if all test groups pass; 1 if any assertion fails.
 */
int main() {
    // Execute every test group unconditionally so all failures report in one pass.
    bool all_ok{true};
    all_ok = test_player_color_priority() && all_ok;
    all_ok = test_emit_combat_meshes() && all_ok;
    all_ok = test_emit_combat_debug_lines() && all_ok;
    return all_ok ? 0 : 1;
}
