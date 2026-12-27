#include "enemy_ai.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <type_traits>

// Compile-time check ensuring EnemyAiConfig remains trivially copyable.
static_assert(
    std::is_trivially_copyable_v<game_core::EnemyAiConfig>,
    "EnemyAiConfig must be trivially copyable");

namespace {

// 1.0e-4F tolerance accommodates single-precision distance, HP, and timer comparisons.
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
    // Emit failure lines immediately so CTest pinpoints the broken enemy-AI invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies validate_enemy_ai_config and TrainingDummy idle regeneration and respawn.
 *
 * @return true if all config and TrainingDummy assertions pass; false otherwise.
 */
[[nodiscard]] bool test_config_and_training_dummy() noexcept {
    bool ok{true};
    const game_core::EnemyAiConfig cfg{};
    const game_core::ArenaGeometry3D empty_arena{};
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};

    // Verify invalid/non-finite/inverted leash configs are rejected cleanly.
    game_core::EnemyAiConfig bad_leash{cfg};
    bad_leash.striker_leash_radius_meters = cfg.striker_aggro_radius_meters - 1.0F;
    game_core::EnemyAiConfig bad_nan{cfg};
    bad_nan.striker_damage = nan_val;
    ok = check(
             game_core::validate_enemy_ai_config(cfg) == game_core::ErrorCode::Ok &&
                 game_core::validate_enemy_ai_config(bad_leash) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_enemy_ai_config(bad_nan) ==
                     game_core::ErrorCode::InvalidArgument,
             "validate_enemy_ai_config accepts defaults and rejects invalid leash/NaN") &&
         ok;

    // Damage TrainingDummy, verify it heals back to full after 4.0 s idle without further hits.
    game_core::CombatEntityPool pool{game_core::build_default_combat_enemies()};
    pool.enemy_count = 1U;
    game_core::EnemyEntity& dummy{pool.enemies[0U]};
    const game_core::Vec3f far_player{25.0F, 0.0F, 25.0F};
    const game_core::Aabb3D player_box{
        game_core::Vec3f{24.6F, 0.0F, 24.6F},
        game_core::Vec3f{25.4F, 1.8F, 25.4F}};
    game_core::HealthState player_hp{};

    (void)game_core::apply_damage(dummy.health, 80.0F, game_core::kDefaultHitFlashSeconds);
    // 260 ticks (~4.33 s > 0.15 s flash + 4.0 s regen delay) triggers full dummy heal.
    constexpr std::size_t kRegenTicks{260U};
    for (std::size_t t{0U}; t < kRegenTicks; ++t) {
        (void)game_core::step_enemies_ai(
            pool,
            game_core::kFixedTimestepSeconds,
            far_player,
            player_box,
            player_hp,
            empty_arena,
            cfg);
    }
    ok = check(
             nearly_equal(dummy.health.current_hp, dummy.health.max_hp, kTolerance) &&
                 nearly_equal(dummy.position.z, dummy.spawn_position.z, kTolerance),
             "TrainingDummy stays anchored and regenerates to max HP after idle delay") &&
         ok;

    // Defeat TrainingDummy and confirm automatic respawn after dummy_respawn_seconds (3.0 s).
    (void)game_core::apply_damage(dummy.health, 500.0F, game_core::kDefaultHitFlashSeconds);
    // 190 ticks (~3.17 s > 3.0 s respawn delay) respawns TrainingDummy with full HP.
    constexpr std::size_t kRespawnTicks{190U};
    for (std::size_t t{0U}; t < kRespawnTicks; ++t) {
        (void)game_core::step_enemies_ai(
            pool,
            game_core::kFixedTimestepSeconds,
            far_player,
            player_box,
            player_hp,
            empty_arena,
            cfg);
    }
    ok = check(
             dummy.health.alive &&
                 nearly_equal(dummy.health.current_hp, dummy.health.max_hp, kTolerance) &&
                 dummy.ai_state == game_core::EnemyAiState::Idle,
             "TrainingDummy respawns cleanly with full HP after 3.0 s") &&
         ok;

    return ok;
}

/**
 * @brief Verifies TelegraphStriker aggro, obstacle blocking, locked telegraph, hit, dodge, and respawn.
 *
 * @return true if all TelegraphStriker assertions pass; false otherwise.
 */
[[nodiscard]] bool test_telegraph_striker_lifecycle_and_dodge() noexcept {
    bool ok{true};
    const game_core::EnemyAiConfig cfg{};
    const game_core::MovementConfig move_cfg{};

    // Build an arena with a pillar between Striker (0, 0, -6) and Player (0, 0, 0).
    game_core::ArenaGeometry3D pillar_arena{};
    pillar_arena.blocks[0U] = game_core::StaticBlock3D{
        game_core::Aabb3D{game_core::Vec3f{-1.0F, 0.0F, -4.0F}, game_core::Vec3f{1.0F, 4.0F, -2.5F}},
        game_core::ColorRgba{120U, 120U, 120U, 255U}};
    pillar_arena.block_count = 1U;

    game_core::CombatEntityPool pool{};
    game_core::EnemyEntity striker{};
    striker.active = true;
    striker.archetype = game_core::EnemyArchetype::TelegraphStriker;
    striker.spawn_position = game_core::Vec3f{0.0F, 0.0F, -6.0F};
    striker.position = striker.spawn_position;
    striker.health.max_hp = 140.0F;
    striker.health.current_hp = 140.0F;
    pool.enemies[0U] = striker;
    pool.enemy_count = 1U;

    // 1. Player outside aggro radius (20 m away) keeps Striker strictly Idle.
    game_core::HealthState player_hp{};
    const game_core::Vec3f far_pos{0.0F, 0.0F, 14.0F};
    (void)game_core::step_enemies_ai(
        pool,
        game_core::kFixedTimestepSeconds,
        far_pos,
        game_core::compute_player_aabb(far_pos, move_cfg),
        player_hp,
        pillar_arena,
        cfg);
    ok = check(
             pool.enemies[0U].ai_state == game_core::EnemyAiState::Idle,
             "TelegraphStriker stays Idle when player is outside aggro radius") &&
         ok;

    // 2. Player inside aggro behind pillar -> Striker chases and stops flush at pillar z = -4.0 - half_width.
    const game_core::Vec3f origin{0.0F, 0.0F, 0.0F};
    // 60 ticks (1.0 s * 4.2 m/s = 4.2 m) guarantees contact with pillar face at z = -4.0.
    constexpr std::size_t kChaseTicks{60U};
    for (std::size_t t{0U}; t < kChaseTicks; ++t) {
        (void)game_core::step_enemies_ai(
            pool,
            game_core::kFixedTimestepSeconds,
            origin,
            game_core::compute_player_aabb(origin, move_cfg),
            player_hp,
            pillar_arena,
            cfg);
    }
    const float expected_flush_z{-4.0F - pool.enemies[0U].half_width};
    ok = check(
             pool.enemies[0U].ai_state == game_core::EnemyAiState::Chase &&
                 nearly_equal(pool.enemies[0U].position.z, expected_flush_z, kTolerance),
             "TelegraphStriker chases inside aggro and stops flush against blocking pillar") &&
         ok;

    // 3. In open arena within trigger distance (3.0 m), Striker locks stationary telegraph and hits standing player.
    const game_core::ArenaGeometry3D open_arena{};
    pool.enemies[0U].position = game_core::Vec3f{0.0F, 0.0F, -3.0F};
    pool.enemies[0U].ai_state = game_core::EnemyAiState::Chase;
    (void)game_core::step_enemies_ai(
        pool,
        game_core::kFixedTimestepSeconds,
        origin,
        game_core::compute_player_aabb(origin, move_cfg),
        player_hp,
        open_arena,
        cfg);
    const game_core::Vec3f locked_center{pool.enemies[0U].telegraph_center};
    ok = check(
             pool.enemies[0U].ai_state == game_core::EnemyAiState::Telegraph &&
                 nearly_equal(locked_center.x, 0.0F, kTolerance) &&
                 nearly_equal(locked_center.z, 0.0F, kTolerance),
             "TelegraphStriker locks telegraph_center at player position on trigger") &&
         ok;

    // Step through 0.85 s telegraph + 0.18 s attack flash while player stands still -> takes 22 dmg and enters Recover.
    // 68 ticks (~1.13 s > 0.85 s + 0.18 s) resolves Attack and transitions to Recover.
    constexpr std::size_t kResolveAttackTicks{68U};
    for (std::size_t t{0U}; t < kResolveAttackTicks; ++t) {
        (void)game_core::step_enemies_ai(
            pool,
            game_core::kFixedTimestepSeconds,
            origin,
            game_core::compute_player_aabb(origin, move_cfg),
            player_hp,
            open_arena,
            cfg);
    }
    ok = check(
             nearly_equal(player_hp.current_hp, 100.0F - cfg.striker_damage, kTolerance) &&
                 pool.enemies[0U].ai_state == game_core::EnemyAiState::Recover,
             "Standing inside locked telegraph deals striker_damage once and transitions to Recover") &&
         ok;

    // 4. Verify stepping outside locked telegraph radius avoids damage (telegraph does NOT track player).
    const float hp_before_dodge{player_hp.current_hp};
    pool.enemies[0U].ai_state = game_core::EnemyAiState::Chase;
    (void)game_core::step_enemies_ai(
        pool,
        game_core::kFixedTimestepSeconds,
        origin,
        game_core::compute_player_aabb(origin, move_cfg),
        player_hp,
        open_arena,
        cfg);
    // Player runs 5 m sideways after lock (outside 2.6 m blast radius); telegraph must NOT follow!
    const game_core::Vec3f dodged_pos{5.0F, 0.0F, 0.0F};
    for (std::size_t t{0U}; t < kResolveAttackTicks; ++t) {
        (void)game_core::step_enemies_ai(
            pool,
            game_core::kFixedTimestepSeconds,
            dodged_pos,
            game_core::compute_player_aabb(dodged_pos, move_cfg),
            player_hp,
            open_arena,
            cfg);
    }
    ok = check(
             nearly_equal(pool.enemies[0U].telegraph_center.x, 0.0F, kTolerance) &&
                 nearly_equal(player_hp.current_hp, hp_before_dodge, kTolerance),
             "Locked telegraph does not track player and misses cleanly when player steps out") &&
         ok;

    // 5. Verify standing inside telegraph WITH dodge i-frames takes zero damage, and defeat -> respawn works.
    pool.enemies[0U].ai_state = game_core::EnemyAiState::Chase;
    (void)game_core::step_enemies_ai(
        pool,
        game_core::kFixedTimestepSeconds,
        origin,
        game_core::compute_player_aabb(origin, move_cfg),
        player_hp,
        open_arena,
        cfg);
    player_hp.iframe_timer_seconds = 1.5F;
    for (std::size_t t{0U}; t < kResolveAttackTicks; ++t) {
        (void)game_core::step_enemies_ai(
            pool,
            game_core::kFixedTimestepSeconds,
            origin,
            game_core::compute_player_aabb(origin, move_cfg),
            player_hp,
            open_arena,
            cfg);
    }
    ok = check(
             nearly_equal(player_hp.current_hp, hp_before_dodge, kTolerance),
             "Active player i-frames negate TelegraphStriker AoE impact cleanly") &&
         ok;

    // Defeat Striker and verify respawn at spawn_position after striker_respawn_seconds (4.0 s).
    (void)game_core::apply_damage(pool.enemies[0U].health, 300.0F, game_core::kDefaultHitFlashSeconds);
    // 250 ticks (~4.17 s > 4.0 s respawn delay) restores Striker at spawn with full HP.
    constexpr std::size_t kStrikerRespawnTicks{250U};
    for (std::size_t t{0U}; t < kStrikerRespawnTicks; ++t) {
        (void)game_core::step_enemies_ai(
            pool,
            game_core::kFixedTimestepSeconds,
            far_pos,
            game_core::compute_player_aabb(far_pos, move_cfg),
            player_hp,
            open_arena,
            cfg);
    }
    ok = check(
             pool.enemies[0U].health.alive &&
                 nearly_equal(pool.enemies[0U].health.current_hp, 140.0F, kTolerance) &&
                 nearly_equal(pool.enemies[0U].position.z, -6.0F, kTolerance) &&
                 pool.enemies[0U].ai_state == game_core::EnemyAiState::Idle,
             "Defeated TelegraphStriker respawns at home spawn with full HP after 4.0 s") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_enemy_ai CTest suite.
 *
 * @return 0 if all test groups pass; 1 if any assertion fails.
 */
int main() {
    // Run every test group unconditionally so all failures report in a single pass.
    bool all_ok{true};
    all_ok = test_config_and_training_dummy() && all_ok;
    all_ok = test_telegraph_striker_lifecycle_and_dodge() && all_ok;
    return all_ok ? 0 : 1;
}
