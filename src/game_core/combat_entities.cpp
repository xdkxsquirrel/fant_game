#include "combat_entities.hpp"

#include "combat_skills.hpp"

#include <cmath>
#include <iterator>

namespace game_core {

namespace {

// 250.0F gives the TrainingDummy enough HP to survive multiple melee/thrust/bolt combos.
constexpr float kTrainingDummyMaxHp{250.0F};

// 140.0F lets the TelegraphStriker survive several slashes or two fully charged thrusts.
constexpr float kTelegraphStrikerMaxHp{140.0F};

// Spawn coordinates chosen strictly inside the open central courtyard, clear of all default blocks.
constexpr Vec3f kDummySpawnPosition{0.0F, 0.0F, -6.5F};
constexpr Vec3f kStrikerSpawnPosition{-6.0F, 0.0F, -12.0F};

// 1.0e-12F squared-length guard distinguishes stationary vectors from valid projectile speeds.
constexpr float kMinVelocitySq{1.0e-12F};

/**
 * @brief Checks whether all three components of a Vec3f are finite numbers.
 *
 * @param vec Vector to check.
 * @return true if x, y, and z are finite; false otherwise.
 */
[[nodiscard]] bool is_finite_vec3(const Vec3f& vec) noexcept {
    return std::isfinite(vec.x) && std::isfinite(vec.y) && std::isfinite(vec.z);
}

/**
 * @brief Checks whether a projectile's movement segment or endpoint hits any static arena block.
 *
 * Expands each block by projectile radius for swept center-ray testing and also tests endpoint
 * sphere overlap so fast projectiles never tunnel through pillars or cover walls.
 *
 * @param prev_pos Projectile center at start of tick.
 * @param next_pos Projectile center at end of tick.
 * @param radius Projectile collision sphere radius in meters.
 * @param arena Read-only static arena blocks.
 * @return true if any active block intercepts the projectile; false otherwise.
 */
[[nodiscard]] bool projectile_hits_arena_block(
    const Vec3f& prev_pos,
    const Vec3f& next_pos,
    const float radius,
    const ArenaGeometry3D& arena) noexcept {
    const Vec3f delta{vec3_sub(next_pos, prev_pos)};
    const float step_len{vec3_length(delta)};
    const Vec3f dir{normalize_vec3(delta)};

    // Test every active static block in the arena against both endpoint sphere and swept ray.
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const Aabb3D& bounds{block_it->bounds};
        if (sphere_intersects_aabb(next_pos, radius, bounds)) {
            return true;
        }
        if (step_len > 0.0F) {
            const Aabb3D expanded{
                Vec3f{bounds.min.x - radius, bounds.min.y - radius, bounds.min.z - radius},
                Vec3f{bounds.max.x + radius, bounds.max.y + radius, bounds.max.z + radius}};
            if (ray_intersects_aabb(Ray3D{prev_pos, dir}, expanded, step_len).has_value()) {
                return true;
            }
        }
    }

    return false;
}

/**
 * @brief Tests whether a projectile segment or endpoint overlaps a target entity AABB.
 *
 * @param prev_pos Projectile center at start of tick.
 * @param next_pos Projectile center at end of tick.
 * @param radius Projectile sphere radius in meters.
 * @param target_box Target entity bounding box.
 * @return true if the projectile overlaps target_box during this step; false otherwise.
 */
[[nodiscard]] bool projectile_hits_box(
    const Vec3f& prev_pos,
    const Vec3f& next_pos,
    const float radius,
    const Aabb3D& target_box) noexcept {
    // Check endpoint overlap first for fast common-case hits.
    if (sphere_intersects_aabb(next_pos, radius, target_box)) {
        return true;
    }

    // Check swept ray against radius-expanded AABB to prevent tunneling on larger timesteps.
    const Vec3f delta{vec3_sub(next_pos, prev_pos)};
    const float step_len{vec3_length(delta)};
    if (step_len <= 0.0F) {
        return false;
    }

    const Vec3f dir{normalize_vec3(delta)};
    const Aabb3D expanded{
        Vec3f{target_box.min.x - radius, target_box.min.y - radius, target_box.min.z - radius},
        Vec3f{target_box.max.x + radius, target_box.max.y + radius, target_box.max.z + radius}};
    return ray_intersects_aabb(Ray3D{prev_pos, dir}, expanded, step_len).has_value();
}

/**
 * @brief Resolves a single player-owned projectile against all living enemies in the pool.
 *
 * @param proj Active player-owned projectile (deactivated on impact).
 * @param prev_pos Projectile center before this tick's displacement.
 * @param enemies Mutable enemy pool checked in index order.
 */
void resolve_player_projectile_vs_enemies(
    Projectile3D& proj,
    const Vec3f& prev_pos,
    CombatEntityPool& enemies) noexcept {
    // Check each active living enemy in deterministic slot order and despawn on first hit.
    for (std::size_t i{0U}; i < enemies.enemy_count; ++i) {
        const auto enemy_it{std::next(enemies.enemies.begin(), static_cast<std::ptrdiff_t>(i))};
        if ((!enemy_it->active) || (!enemy_it->health.alive)) {
            continue;
        }
        const Aabb3D enemy_box{compute_enemy_aabb(*enemy_it)};
        if (projectile_hits_box(prev_pos, proj.position, proj.radius_meters, enemy_box)) {
            if (apply_damage(enemy_it->health, proj.damage, kDefaultHitFlashSeconds)) {
                proj.active = false;
                return;
            }
        }
    }
}

}  // namespace

/**
 * @brief Applies combat damage to a HealthState while honoring alive status and i-frames.
 *
 * @param target Mutable HealthState receiving damage.
 * @param amount Positive finite damage amount.
 * @param hit_flash_seconds Duration of visual hit-flash feedback (>= 0).
 * @return true if damage was applied; false if ignored due to dead/i-frames/invalid amount.
 */
bool apply_damage(
    HealthState& target,
    const float amount,
    const float hit_flash_seconds) noexcept {
    // Ignore hits on already defeated actors or actors protected by active invulnerability frames.
    if ((!target.alive) || (target.iframe_timer_seconds > 0.0F)) {
        return false;
    }

    // Reject non-finite or non-positive damage amounts and corrupt health pools.
    if ((!std::isfinite(amount)) || (amount <= 0.0F) || (!std::isfinite(target.current_hp)) ||
        (!std::isfinite(target.max_hp)) || (target.max_hp <= 0.0F)) {
        return false;
    }

    // Subtract damage clamped to [0.0F, max_hp] and mark defeated when HP reaches zero.
    target.current_hp = clamp_float(target.current_hp - amount, 0.0F, target.max_hp);
    if (target.current_hp <= 0.0F) {
        target.alive = false;
    }

    // Trigger or extend visual hit-flash when a positive finite flash duration is supplied.
    if (std::isfinite(hit_flash_seconds) && (hit_flash_seconds > target.hit_flash_timer_seconds)) {
        target.hit_flash_timer_seconds = hit_flash_seconds;
    }

    return true;
}

/**
 * @brief Advances hit-flash and i-frame countdown timers cleanly toward zero.
 *
 * @param target Mutable HealthState whose timers are decremented.
 * @param dt_seconds Positive elapsed simulation timestep in seconds.
 */
void tick_health_timers(HealthState& target, const float dt_seconds) noexcept {
    // Ignore non-finite or non-positive timesteps without mutating timers.
    if ((!std::isfinite(dt_seconds)) || (dt_seconds <= 0.0F)) {
        return;
    }

    // Count down hit-flash timer safely to 0.0F (resetting corrupt non-finite state).
    if (!std::isfinite(target.hit_flash_timer_seconds)) {
        target.hit_flash_timer_seconds = 0.0F;
    } else {
        target.hit_flash_timer_seconds =
            (target.hit_flash_timer_seconds > dt_seconds)
                ? (target.hit_flash_timer_seconds - dt_seconds)
                : 0.0F;
    }

    // Count down i-frame timer safely to 0.0F (resetting corrupt non-finite state).
    if (!std::isfinite(target.iframe_timer_seconds)) {
        target.iframe_timer_seconds = 0.0F;
    } else {
        target.iframe_timer_seconds =
            (target.iframe_timer_seconds > dt_seconds)
                ? (target.iframe_timer_seconds - dt_seconds)
                : 0.0F;
    }
}

/**
 * @brief Computes an EnemyEntity's world-space axis-aligned bounding box from feet position.
 *
 * @param enemy Read-only enemy entity supplying position, half_width, and height.
 * @return World-space Aabb3D enclosing the enemy body.
 */
Aabb3D compute_enemy_aabb(const EnemyEntity& enemy) noexcept {
    return Aabb3D{
        Vec3f{
            enemy.position.x - enemy.half_width,
            enemy.position.y,
            enemy.position.z - enemy.half_width},
        Vec3f{
            enemy.position.x + enemy.half_width,
            enemy.position.y + enemy.height,
            enemy.position.z + enemy.half_width}};
}

/**
 * @brief Builds the default graybox combat enemy roster clear of all default arena obstacles.
 *
 * @return Populated CombatEntityPool ready for simulation.
 */
CombatEntityPool build_default_combat_enemies() noexcept {
    CombatEntityPool pool{};

    // Slot 0: Stationary TrainingDummy ahead of spawn facing +Z (kPi radians) toward origin.
    EnemyEntity dummy{};
    dummy.active = true;
    dummy.archetype = EnemyArchetype::TrainingDummy;
    dummy.spawn_position = kDummySpawnPosition;
    dummy.position = kDummySpawnPosition;
    dummy.facing_yaw_radians = kPi;
    dummy.health.max_hp = kTrainingDummyMaxHp;
    dummy.health.current_hp = kTrainingDummyMaxHp;
    dummy.health.alive = true;
    dummy.ai_state = EnemyAiState::Idle;
    *pool.enemies.begin() = dummy;

    // Slot 1: Active TelegraphStriker patrolling the northwest courtyard facing +Z.
    EnemyEntity striker{};
    striker.active = true;
    striker.archetype = EnemyArchetype::TelegraphStriker;
    striker.spawn_position = kStrikerSpawnPosition;
    striker.position = kStrikerSpawnPosition;
    striker.facing_yaw_radians = kPi;
    striker.health.max_hp = kTelegraphStrikerMaxHp;
    striker.health.current_hp = kTelegraphStrikerMaxHp;
    striker.health.alive = true;
    striker.ai_state = EnemyAiState::Idle;
    *std::next(pool.enemies.begin(), 1) = striker;

    pool.enemy_count = 2U;
    return pool;
}

/**
 * @brief Inserts a validated linear skill-shot projectile into the first inactive pool slot.
 *
 * @param pool Mutable ProjectilePool receiving the new projectile.
 * @param projectile Projectile parameters (finite pos/velocity, non-zero speed, positive radius/lifetime).
 * @return ErrorCode::Ok on insertion, ErrorCode::InvalidArgument on invalid parameters, or
 *         ErrorCode::BufferFull when all kMaxProjectiles slots are occupied.
 */
ErrorCode spawn_projectile(ProjectilePool& pool, const Projectile3D& projectile) noexcept {
    // Reject non-finite kinematics, stationary velocities, or invalid radius/damage/lifetime.
    const bool valid_projectile{
        is_finite_vec3(projectile.position) && is_finite_vec3(projectile.velocity) &&
        (vec3_length_sq(projectile.velocity) > kMinVelocitySq) &&
        std::isfinite(projectile.radius_meters) && (projectile.radius_meters > 0.0F) &&
        std::isfinite(projectile.damage) && (projectile.damage >= 0.0F) &&
        std::isfinite(projectile.remaining_lifetime_seconds) &&
        (projectile.remaining_lifetime_seconds > 0.0F)};
    if (!valid_projectile) {
        return ErrorCode::InvalidArgument;
    }

    // Store projectile in the first free fixed-capacity slot with active forced true.
    for (Projectile3D& slot : pool.projectiles) {
        if (!slot.active) {
            slot = projectile;
            slot.active = true;
            return ErrorCode::Ok;
        }
    }

    return ErrorCode::BufferFull;
}

/**
 * @brief Steps all active linear projectiles against arena geometry, boundaries, enemies, and player.
 *
 * @param pool Mutable pool of active projectiles stepped in place.
 * @param dt_seconds Positive finite simulation timestep in seconds.
 * @param arena Read-only static arena floor, perimeter, and obstacle blocks.
 * @param enemies Mutable enemy pool checked against player-owned projectiles.
 * @param player_aabb Read-only player world-space bounding box checked against enemy projectiles.
 * @param player_health Mutable player health state checked against enemy projectiles.
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid timestep/arena/pool/AABB.
 */
ErrorCode step_projectiles(
    ProjectilePool& pool,
    const float dt_seconds,
    const ArenaGeometry3D& arena,
    CombatEntityPool& enemies,
    const Aabb3D& player_aabb,
    HealthState& player_health) noexcept {
    // Validate timestep, arena bounds/counts, enemy count, and player bounding box.
    if ((!std::isfinite(dt_seconds)) || (dt_seconds <= 0.0F) ||
        (!std::isfinite(arena.ground_y)) || (!std::isfinite(arena.half_extent_x)) ||
        (!std::isfinite(arena.half_extent_z)) || (arena.block_count > ArenaGeometry3D::kMaxBlocks) ||
        (enemies.enemy_count > CombatEntityPool::kMaxEnemies) || (!aabb_is_valid(player_aabb))) {
        return ErrorCode::InvalidArgument;
    }

    // Advance each active projectile linearly (zero homing) and resolve obstacle/actor collisions.
    for (Projectile3D& proj : pool.projectiles) {
        if (!proj.active) {
            continue;
        }

        const Vec3f prev_pos{proj.position};
        proj.position = vec3_add(proj.position, vec3_scale(proj.velocity, dt_seconds));
        proj.remaining_lifetime_seconds -= dt_seconds;

        // Despawn on lifetime expiry, floor impact, or exiting the playable arena perimeter.
        const bool out_of_bounds{
            (proj.remaining_lifetime_seconds <= 0.0F) || (proj.position.y <= arena.ground_y) ||
            (std::fabs(proj.position.x) > arena.half_extent_x) ||
            (std::fabs(proj.position.z) > arena.half_extent_z)};
        if (out_of_bounds ||
            projectile_hits_arena_block(prev_pos, proj.position, proj.radius_meters, arena)) {
            proj.active = false;
            continue;
        }

        // Dispatch collision against the opposing faction exhaustively without a default case.
        switch (proj.owner_faction) {
            case EntityFaction::Player:
                resolve_player_projectile_vs_enemies(proj, prev_pos, enemies);
                break;
            case EntityFaction::Enemy:
                if (player_health.alive &&
                    projectile_hits_box(prev_pos, proj.position, proj.radius_meters, player_aabb)) {
                    if (apply_damage(player_health, proj.damage, kDefaultHitFlashSeconds)) {
                        proj.active = false;
                    }
                }
                break;
        }
    }

    return ErrorCode::Ok;
}

}  // namespace game_core
