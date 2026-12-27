#include "combat_entities.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <iterator>
#include <limits>
#include <type_traits>

// Compile-time contract checks ensuring all combat state structs remain trivially copyable.
static_assert(
    std::is_trivially_copyable_v<game_core::HealthState>,
    "HealthState must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::EnemyEntity>,
    "EnemyEntity must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::CombatEntityPool>,
    "CombatEntityPool must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::Projectile3D>,
    "Projectile3D must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::ProjectilePool>,
    "ProjectilePool must be trivially copyable");

namespace {

// 1.0e-4F tolerance handles single-precision health and position arithmetic.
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
    // Log failures immediately so CTest output identifies the broken combat-entity invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies default enemy spawns fit inside the default arena without overlapping obstacles.
 *
 * @return true if all default enemy spawn invariants pass; false otherwise.
 */
[[nodiscard]] bool test_default_enemy_spawns() noexcept {
    bool ok{true};
    const game_core::ArenaGeometry3D arena{game_core::build_default_graybox_arena()};
    const game_core::CombatEntityPool pool{game_core::build_default_combat_enemies()};

    ok = check(
             pool.enemy_count == 2U && pool.enemies[0U].active && pool.enemies[1U].active &&
                 pool.enemies[0U].archetype == game_core::EnemyArchetype::TrainingDummy &&
                 pool.enemies[1U].archetype == game_core::EnemyArchetype::TelegraphStriker,
             "Default enemy pool spawns TrainingDummy and TelegraphStriker cleanly") &&
         ok;

    // Verify neither default enemy intersects any static arena block or exits arena extents.
    for (std::size_t e{0U}; e < pool.enemy_count; ++e) {
        const auto enemy_it{std::next(pool.enemies.cbegin(), static_cast<std::ptrdiff_t>(e))};
        const game_core::Aabb3D enemy_box{game_core::compute_enemy_aabb(*enemy_it)};
        const bool in_bounds{
            (enemy_box.min.x >= -arena.half_extent_x) && (enemy_box.max.x <= arena.half_extent_x) &&
            (enemy_box.min.z >= -arena.half_extent_z) && (enemy_box.max.z <= arena.half_extent_z)};
        bool overlaps_block{false};
        for (std::size_t b{0U}; b < arena.block_count; ++b) {
            const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(b))};
            if (game_core::aabb_intersects(enemy_box, block_it->bounds)) {
                overlaps_block = true;
                break;
            }
        }
        ok = check(
                 in_bounds && (!overlaps_block),
                 "Default enemy spawn lies within arena bounds and clear of all static blocks") &&
             ok;
    }

    return ok;
}

/**
 * @brief Verifies apply_damage and tick_health_timers across normal, i-frame, and lethal hits.
 *
 * @return true if all HealthState assertions pass; false otherwise.
 */
[[nodiscard]] bool test_health_damage_and_iframes() noexcept {
    bool ok{true};
    game_core::HealthState hp{};
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};

    // Reject NaN/non-positive damage cleanly without altering HP or hit-flash.
    ok = check(
             (!game_core::apply_damage(hp, 0.0F, game_core::kDefaultHitFlashSeconds)) &&
                 (!game_core::apply_damage(hp, -10.0F, game_core::kDefaultHitFlashSeconds)) &&
                 (!game_core::apply_damage(hp, nan_val, game_core::kDefaultHitFlashSeconds)) &&
                 nearly_equal(hp.current_hp, 100.0F, kTolerance),
             "apply_damage rejects zero, negative, and NaN damage amounts") &&
         ok;

    // Active i-frames completely negate incoming damage until countdown reaches 0.0F.
    hp.iframe_timer_seconds = 0.20F;
    ok = check(
             (!game_core::apply_damage(hp, 35.0F, game_core::kDefaultHitFlashSeconds)) &&
                 nearly_equal(hp.current_hp, 100.0F, kTolerance) &&
                 nearly_equal(hp.hit_flash_timer_seconds, 0.0F, kTolerance),
             "Active i-frames block damage and skip hit-flash") &&
         ok;

    // Advance past i-frame window, apply normal hit, verify HP and hit-flash, then apply lethal hit.
    game_core::tick_health_timers(hp, 0.25F);
    ok = check(
             nearly_equal(hp.iframe_timer_seconds, 0.0F, kTolerance) &&
                 game_core::apply_damage(hp, 40.0F, game_core::kDefaultHitFlashSeconds) &&
                 nearly_equal(hp.current_hp, 60.0F, kTolerance) && hp.alive &&
                 nearly_equal(hp.hit_flash_timer_seconds, game_core::kDefaultHitFlashSeconds, kTolerance),
             "After i-frames expire, apply_damage subtracts HP and activates hit-flash") &&
         ok;

    // Lethal overkill clamps cleanly to 0.0F, marks dead, and subsequent damage returns false.
    ok = check(
             game_core::apply_damage(hp, 90.0F, game_core::kDefaultHitFlashSeconds) &&
                 nearly_equal(hp.current_hp, 0.0F, kTolerance) && (!hp.alive) &&
                 (!game_core::apply_damage(hp, 10.0F, game_core::kDefaultHitFlashSeconds)),
             "Lethal damage clamps HP to 0.0, marks alive=false, and ignores further hits") &&
         ok;

    return ok;
}

/**
 * @brief Verifies ProjectilePool capacity, linear hits, pillar blocking, i-frames, and expiry.
 *
 * @return true if all projectile simulation assertions pass; false otherwise.
 */
[[nodiscard]] bool test_projectile_pool_and_collisions() noexcept {
    bool ok{true};

    // Test 1: Filling ProjectilePool to kMaxProjectiles succeeds and next spawn returns BufferFull.
    game_core::ProjectilePool cap_pool{};
    game_core::Projectile3D valid_shot{};
    valid_shot.owner_faction = game_core::EntityFaction::Player;
    valid_shot.position = game_core::Vec3f{0.0F, 1.2F, 0.0F};
    valid_shot.velocity = game_core::Vec3f{0.0F, 0.0F, -20.0F};
    valid_shot.radius_meters = 0.30F;
    valid_shot.damage = 30.0F;
    valid_shot.remaining_lifetime_seconds = 2.0F;

    for (std::size_t i{0U}; i < game_core::ProjectilePool::kMaxProjectiles; ++i) {
        if (game_core::spawn_projectile(cap_pool, valid_shot) != game_core::ErrorCode::Ok) {
            ok = check(false, "Filling ProjectilePool up to kMaxProjectiles must succeed") && ok;
            break;
        }
    }
    game_core::Projectile3D stationary_shot{valid_shot};
    stationary_shot.velocity = game_core::Vec3f{0.0F, 0.0F, 0.0F};
    ok = check(
             game_core::spawn_projectile(cap_pool, valid_shot) ==
                     game_core::ErrorCode::BufferFull &&
                 game_core::spawn_projectile(cap_pool, stationary_shot) ==
                     game_core::ErrorCode::InvalidArgument,
             "spawn_projectile returns BufferFull when full and InvalidArgument on zero velocity") &&
         ok;

    // Test 2: Player bolt travels linearly to hit TrainingDummy at z = -6.5 and despawns.
    const game_core::ArenaGeometry3D empty_arena{};
    game_core::CombatEntityPool enemies{game_core::build_default_combat_enemies()};
    const float dummy_start_hp{enemies.enemies[0U].health.current_hp};
    const game_core::Aabb3D player_box{
        game_core::Vec3f{-0.4F, 0.0F, -0.4F},
        game_core::Vec3f{0.4F, 1.8F, 0.4F}};
    game_core::HealthState player_hp{};
    game_core::ProjectilePool live_pool{};
    (void)game_core::spawn_projectile(live_pool, valid_shot);

    // 30 ticks at 60 Hz (0.5 s * 20 m/s = 10 m) comfortably reaches TrainingDummy at z = -6.5.
    constexpr std::size_t kFlightTicks{30U};
    for (std::size_t t{0U}; t < kFlightTicks; ++t) {
        ok = check(
                 game_core::step_projectiles(
                     live_pool,
                     game_core::kFixedTimestepSeconds,
                     empty_arena,
                     enemies,
                     player_box,
                     player_hp) == game_core::ErrorCode::Ok,
                 "step_projectiles succeeds during flight") &&
             ok;
    }
    ok = check(
             nearly_equal(enemies.enemies[0U].health.current_hp, dummy_start_hp - 30.0F, kTolerance) &&
                 (!live_pool.projectiles[0U].active),
             "Linear player bolt hits TrainingDummy for 30 damage and despawns") &&
         ok;

    // Test 3: Static pillar between player (z=0) and dummy (z=-6.5) blocks bolt before dummy is hit.
    game_core::ArenaGeometry3D cover_arena{};
    cover_arena.blocks[0U] = game_core::StaticBlock3D{
        game_core::Aabb3D{game_core::Vec3f{-1.5F, 0.0F, -4.0F}, game_core::Vec3f{1.5F, 4.0F, -2.5F}},
        game_core::ColorRgba{120U, 120U, 120U, 255U}};
    cover_arena.block_count = 1U;
    const float dummy_hp_before_cover{enemies.enemies[0U].health.current_hp};
    (void)game_core::spawn_projectile(live_pool, valid_shot);
    for (std::size_t t{0U}; t < kFlightTicks; ++t) {
        (void)game_core::step_projectiles(
            live_pool,
            game_core::kFixedTimestepSeconds,
            cover_arena,
            enemies,
            player_box,
            player_hp);
    }
    ok = check(
             nearly_equal(enemies.enemies[0U].health.current_hp, dummy_hp_before_cover, kTolerance) &&
                 (!live_pool.projectiles[0U].active),
             "Arena cover pillar blocks projectile before reaching enemy behind it") &&
         ok;

    // Test 4: Enemy projectile is negated by player i-frames; expired/OOB shots despawn cleanly.
    game_core::Projectile3D enemy_shot{};
    enemy_shot.owner_faction = game_core::EntityFaction::Enemy;
    enemy_shot.position = game_core::Vec3f{0.0F, 1.0F, -2.0F};
    enemy_shot.velocity = game_core::Vec3f{0.0F, 0.0F, 20.0F};
    enemy_shot.radius_meters = 0.30F;
    enemy_shot.damage = 25.0F;
    enemy_shot.remaining_lifetime_seconds = 0.25F;
    player_hp.iframe_timer_seconds = 0.50F;
    (void)game_core::spawn_projectile(live_pool, enemy_shot);
    for (std::size_t t{0U}; t < kFlightTicks; ++t) {
        (void)game_core::step_projectiles(
            live_pool,
            game_core::kFixedTimestepSeconds,
            empty_arena,
            enemies,
            player_box,
            player_hp);
    }
    ok = check(
             nearly_equal(player_hp.current_hp, 100.0F, kTolerance) &&
                 (!live_pool.projectiles[0U].active),
             "Enemy projectile deals zero damage during player i-frames and despawns on expiry") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_combat_entities CTest suite.
 *
 * @return 0 if all test groups pass; 1 if any assertion fails.
 */
int main() {
    // Run every test group unconditionally so all failures report in a single pass.
    bool all_ok{true};
    all_ok = test_default_enemy_spawns() && all_ok;
    all_ok = test_health_damage_and_iframes() && all_ok;
    all_ok = test_projectile_pool_and_collisions() && all_ok;
    return all_ok ? 0 : 1;
}
