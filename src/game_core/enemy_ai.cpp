#include "enemy_ai.hpp"

#include "combat_skills.hpp"

#include <cmath>
#include <cstddef>
#include <iterator>

namespace game_core {

namespace {

// 0.10 m arrival epsilon stops home-returning enemies cleanly on their spawn coordinate.
constexpr float kSpawnArrivalEpsilonMeters{0.10F};

// 1.0e-6F squared horizontal distance guard prevents atan2(0, 0) / zero-division when coincident.
constexpr float kMinHorizontalDistSq{1.0e-6F};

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
 * @brief Computes horizontal Euclidean distance on the XZ plane between two 3D points.
 *
 * @param lhs First world-space position.
 * @param rhs Second world-space position.
 * @return Non-negative XZ distance in meters.
 */
[[nodiscard]] float distance_xz(const Vec3f& lhs, const Vec3f& rhs) noexcept {
    const float dx{lhs.x - rhs.x};
    const float dz{lhs.z - rhs.z};
    return std::sqrt((dx * dx) + (dz * dz));
}

/**
 * @brief Tests strict open-interval overlap between two Aabb3D boxes on all three axes.
 *
 * @param lhs First bounding box.
 * @param rhs Second bounding box.
 * @return true if boxes strictly penetrate on X, Y, and Z; false otherwise.
 */
[[nodiscard]] bool aabb_strictly_overlaps(const Aabb3D& lhs, const Aabb3D& rhs) noexcept {
    const bool overlap_x{(lhs.min.x < rhs.max.x) && (lhs.max.x > rhs.min.x)};
    const bool overlap_y{(lhs.min.y < rhs.max.y) && (lhs.max.y > rhs.min.y)};
    const bool overlap_z{(lhs.min.z < rhs.max.z) && (lhs.max.z > rhs.min.z)};
    return overlap_x && overlap_y && overlap_z;
}

/**
 * @brief Sweeps enemy X movement against static arena blocks and outer X perimeter bounds.
 *
 * @param enemy Mutable enemy entity updated along X.
 * @param dt_seconds Validated positive timestep in seconds.
 * @param arena Read-only static arena extents and obstacle blocks.
 */
void sweep_enemy_axis_x(
    EnemyEntity& enemy,
    const float dt_seconds,
    const ArenaGeometry3D& arena) noexcept {
    const float delta_x{enemy.velocity.x * dt_seconds};
    enemy.position.x += delta_x;

    // Resolve horizontal penetrations against every active static arena block along X.
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const Aabb3D enemy_box{compute_enemy_aabb(enemy)};
        if (!aabb_strictly_overlaps(enemy_box, block_it->bounds)) {
            continue;
        }
        if (delta_x > 0.0F) {
            enemy.position.x = block_it->bounds.min.x - enemy.half_width;
            enemy.velocity.x = 0.0F;
        } else if (delta_x < 0.0F) {
            enemy.position.x = block_it->bounds.max.x + enemy.half_width;
            enemy.velocity.x = 0.0F;
        }
    }

    // Clamp enemy cleanly inside outer X arena bounds.
    const float min_x{-arena.half_extent_x + enemy.half_width};
    const float max_x{arena.half_extent_x - enemy.half_width};
    const float clamped_x{clamp_float(enemy.position.x, min_x, max_x)};
    if (clamped_x != enemy.position.x) {
        enemy.position.x = clamped_x;
        enemy.velocity.x = 0.0F;
    }
}

/**
 * @brief Sweeps enemy Z movement against static arena blocks and outer Z perimeter bounds.
 *
 * @param enemy Mutable enemy entity updated along Z.
 * @param dt_seconds Validated positive timestep in seconds.
 * @param arena Read-only static arena extents and obstacle blocks.
 */
void sweep_enemy_axis_z(
    EnemyEntity& enemy,
    const float dt_seconds,
    const ArenaGeometry3D& arena) noexcept {
    const float delta_z{enemy.velocity.z * dt_seconds};
    enemy.position.z += delta_z;

    // Resolve horizontal penetrations against every active static arena block along Z.
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const Aabb3D enemy_box{compute_enemy_aabb(enemy)};
        if (!aabb_strictly_overlaps(enemy_box, block_it->bounds)) {
            continue;
        }
        if (delta_z > 0.0F) {
            enemy.position.z = block_it->bounds.min.z - enemy.half_width;
            enemy.velocity.z = 0.0F;
        } else if (delta_z < 0.0F) {
            enemy.position.z = block_it->bounds.max.z + enemy.half_width;
            enemy.velocity.z = 0.0F;
        }
    }

    // Clamp enemy cleanly inside outer Z arena bounds.
    const float min_z{-arena.half_extent_z + enemy.half_width};
    const float max_z{arena.half_extent_z - enemy.half_width};
    const float clamped_z{clamp_float(enemy.position.z, min_z, max_z)};
    if (clamped_z != enemy.position.z) {
        enemy.position.z = clamped_z;
        enemy.velocity.z = 0.0F;
    }
}

/**
 * @brief Faces and moves an enemy horizontally toward target_xz with obstacle-sliding sweeps.
 *
 * @param enemy Mutable enemy entity updated in place.
 * @param target_xz World-space destination point (X and Z used).
 * @param dt_seconds Validated positive timestep in seconds.
 * @param arena Read-only static arena geometry for X/Z sweeps.
 * @param config Read-only enemy AI config supplying striker_move_speed_mps.
 */
void move_enemy_toward_xz(
    EnemyEntity& enemy,
    const Vec3f& target_xz,
    const float dt_seconds,
    const ArenaGeometry3D& arena,
    const EnemyAiConfig& config) noexcept {
    const float dx{target_xz.x - enemy.position.x};
    const float dz{target_xz.z - enemy.position.z};
    const float dist_sq{(dx * dx) + (dz * dz)};
    // Stop cleanly when already coincident with the target on XZ.
    if (dist_sq <= kMinHorizontalDistSq) {
        enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
        return;
    }

    const float dist{std::sqrt(dist_sq)};
    const float dir_x{dx / dist};
    const float dir_z{dz / dist};
    enemy.facing_yaw_radians = wrap_angle_radians(std::atan2(-dir_x, -dir_z));
    enemy.velocity = Vec3f{
        dir_x * config.striker_move_speed_mps,
        0.0F,
        dir_z * config.striker_move_speed_mps};

    // Sweep X then Z independently so the enemy slides cleanly around pillars and walls.
    sweep_enemy_axis_x(enemy, dt_seconds, arena);
    sweep_enemy_axis_z(enemy, dt_seconds, arena);
}

/**
 * @brief Resets a defeated enemy back to spawn_position with full HP and Idle AI state.
 *
 * @param enemy Mutable enemy entity to respawn.
 */
void respawn_enemy(EnemyEntity& enemy) noexcept {
    enemy.position = enemy.spawn_position;
    enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
    enemy.health.current_hp = enemy.health.max_hp;
    enemy.health.hit_flash_timer_seconds = 0.0F;
    enemy.health.iframe_timer_seconds = 0.0F;
    enemy.health.alive = true;
    enemy.ai_state = EnemyAiState::Idle;
    enemy.ai_timer_seconds = 0.0F;
    enemy.time_since_damaged_seconds = 0.0F;
    enemy.telegraph_hit_applied = false;
}

/**
 * @brief Steps a stationary TrainingDummy (idle self-regeneration and defeat respawn).
 *
 * @param enemy Mutable TrainingDummy entity.
 * @param dt_seconds Validated positive timestep in seconds.
 * @param config Read-only enemy AI config supplying dummy regen and respawn delays.
 */
void step_training_dummy(
    EnemyEntity& enemy,
    const float dt_seconds,
    const EnemyAiConfig& config) noexcept {
    // Handle death transition and respawn countdown when defeated.
    if (!enemy.health.alive) {
        if (enemy.ai_state != EnemyAiState::Dead) {
            enemy.ai_state = EnemyAiState::Dead;
            enemy.ai_timer_seconds = 0.0F;
            enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
        }
        enemy.ai_timer_seconds += dt_seconds;
        if (enemy.ai_timer_seconds >= config.dummy_respawn_seconds) {
            respawn_enemy(enemy);
        }
        return;
    }

    // Keep TrainingDummy anchored at spawn and heal to max_hp after idle delay without hits.
    enemy.position = enemy.spawn_position;
    enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
    enemy.ai_state = EnemyAiState::Idle;
    if ((enemy.health.hit_flash_timer_seconds > 0.0F) ||
        (enemy.health.current_hp >= enemy.health.max_hp)) {
        enemy.time_since_damaged_seconds = 0.0F;
    } else {
        enemy.time_since_damaged_seconds += dt_seconds;
        if (enemy.time_since_damaged_seconds >= config.dummy_regen_delay_seconds) {
            enemy.health.current_hp = enemy.health.max_hp;
            enemy.time_since_damaged_seconds = 0.0F;
        }
    }
}

/**
 * @brief Steps the Chase state for TelegraphStriker (leashing, obstacle chasing, telegraph lock).
 *
 * @param enemy Mutable TelegraphStriker entity currently in EnemyAiState::Chase.
 * @param dt_seconds Validated positive timestep in seconds.
 * @param player_position World-space player feet position.
 * @param player_alive True if player is currently alive.
 * @param arena Read-only static arena blocks and perimeter.
 * @param config Read-only enemy AI config.
 */
void step_striker_chase(
    EnemyEntity& enemy,
    const float dt_seconds,
    const Vec3f& player_position,
    const bool player_alive,
    const ArenaGeometry3D& arena,
    const EnemyAiConfig& config) noexcept {
    // Disengage and return to Idle if player died or Striker exceeded home leash radius.
    if ((!player_alive) ||
        (distance_xz(enemy.position, enemy.spawn_position) > config.striker_leash_radius_meters)) {
        enemy.ai_state = EnemyAiState::Idle;
        enemy.ai_timer_seconds = 0.0F;
        enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
        return;
    }

    // Lock a stationary non-tracking ground AoE telegraph once within attack trigger range.
    if (distance_xz(enemy.position, player_position) <= config.striker_attack_trigger_meters) {
        enemy.ai_state = EnemyAiState::Telegraph;
        enemy.ai_timer_seconds = 0.0F;
        enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
        enemy.telegraph_center = Vec3f{player_position.x, enemy.position.y, player_position.z};
        enemy.telegraph_radius = config.striker_telegraph_radius_meters;
        enemy.telegraph_duration_seconds = config.striker_telegraph_duration_seconds;
        enemy.telegraph_hit_applied = false;
        const float dx{enemy.telegraph_center.x - enemy.position.x};
        const float dz{enemy.telegraph_center.z - enemy.position.z};
        if (((dx * dx) + (dz * dz)) > kMinHorizontalDistSq) {
            enemy.facing_yaw_radians = wrap_angle_radians(std::atan2(-dx, -dz));
        }
        return;
    }

    move_enemy_toward_xz(enemy, player_position, dt_seconds, arena, config);
}

/**
 * @brief Steps the full deterministic state machine for a TelegraphStriker enemy.
 *
 * @param enemy Mutable TelegraphStriker entity.
 * @param dt_seconds Validated positive timestep in seconds.
 * @param player_position World-space player feet position.
 * @param player_aabb Player world-space bounding box tested on Attack impact.
 * @param player_health Mutable player health receiving impact damage (honoring i-frames).
 * @param arena Read-only static arena blocks and bounds.
 * @param config Read-only enemy AI config.
 */
void step_telegraph_striker(
    EnemyEntity& enemy,
    const float dt_seconds,
    const Vec3f& player_position,
    const Aabb3D& player_aabb,
    HealthState& player_health,
    const ArenaGeometry3D& arena,
    const EnemyAiConfig& config) noexcept {
    // Enter Dead state immediately whenever Striker HP reaches zero.
    if ((!enemy.health.alive) && (enemy.ai_state != EnemyAiState::Dead)) {
        enemy.ai_state = EnemyAiState::Dead;
        enemy.ai_timer_seconds = 0.0F;
        enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
        enemy.telegraph_hit_applied = false;
    }

    // Dispatch exhaustively across all EnemyAiState enumerators without default fallback.
    switch (enemy.ai_state) {
        case EnemyAiState::Idle:
            if (player_health.alive &&
                (distance_xz(enemy.position, player_position) <= config.striker_aggro_radius_meters)) {
                enemy.ai_state = EnemyAiState::Chase;
                enemy.ai_timer_seconds = 0.0F;
            } else if (distance_xz(enemy.position, enemy.spawn_position) > kSpawnArrivalEpsilonMeters) {
                move_enemy_toward_xz(enemy, enemy.spawn_position, dt_seconds, arena, config);
            } else {
                enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
            }
            break;

        case EnemyAiState::Chase:
            step_striker_chase(enemy, dt_seconds, player_position, player_health.alive, arena, config);
            break;

        case EnemyAiState::Telegraph:
            enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
            enemy.ai_timer_seconds += dt_seconds;
            if (enemy.ai_timer_seconds >= enemy.telegraph_duration_seconds) {
                enemy.ai_state = EnemyAiState::Attack;
                enemy.ai_timer_seconds = 0.0F;
                enemy.telegraph_hit_applied = false;
            }
            break;

        case EnemyAiState::Attack:
            enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
            if (!enemy.telegraph_hit_applied) {
                enemy.telegraph_hit_applied = true;
                if (sphere_intersects_aabb(
                        enemy.telegraph_center,
                        enemy.telegraph_radius,
                        player_aabb)) {
                    (void)apply_damage(
                        player_health,
                        config.striker_damage,
                        kDefaultHitFlashSeconds);
                }
            }
            enemy.ai_timer_seconds += dt_seconds;
            if (enemy.ai_timer_seconds >= config.striker_attack_flash_seconds) {
                enemy.ai_state = EnemyAiState::Recover;
                enemy.ai_timer_seconds = 0.0F;
            }
            break;

        case EnemyAiState::Recover:
            enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
            enemy.ai_timer_seconds += dt_seconds;
            if (enemy.ai_timer_seconds >= config.striker_recover_seconds) {
                enemy.ai_state = player_health.alive ? EnemyAiState::Chase : EnemyAiState::Idle;
                enemy.ai_timer_seconds = 0.0F;
            }
            break;

        case EnemyAiState::Dead:
            enemy.velocity = Vec3f{0.0F, 0.0F, 0.0F};
            enemy.ai_timer_seconds += dt_seconds;
            if (enemy.ai_timer_seconds >= config.striker_respawn_seconds) {
                respawn_enemy(enemy);
            }
            break;
    }
}

}  // namespace

/**
 * @brief Validates that every timing, radius, speed, and damage field in EnemyAiConfig is valid.
 *
 * @param config Enemy AI configuration to validate.
 * @return ErrorCode::Ok if all fields are finite, positive, and satisfy leash >= aggro;
 *         ErrorCode::InvalidArgument otherwise.
 */
ErrorCode validate_enemy_ai_config(const EnemyAiConfig& config) noexcept {
    // Reject any NaN/Inf fields before checking ordering and positivity invariants.
    const bool all_finite{
        std::isfinite(config.dummy_regen_delay_seconds) &&
        std::isfinite(config.dummy_respawn_seconds) &&
        std::isfinite(config.striker_aggro_radius_meters) &&
        std::isfinite(config.striker_leash_radius_meters) &&
        std::isfinite(config.striker_attack_trigger_meters) &&
        std::isfinite(config.striker_move_speed_mps) &&
        std::isfinite(config.striker_telegraph_duration_seconds) &&
        std::isfinite(config.striker_telegraph_radius_meters) &&
        std::isfinite(config.striker_attack_flash_seconds) &&
        std::isfinite(config.striker_recover_seconds) && std::isfinite(config.striker_damage) &&
        std::isfinite(config.striker_respawn_seconds)};
    if (!all_finite) {
        return ErrorCode::InvalidArgument;
    }

    // Require strictly positive durations/radii/speeds/damage and leash >= aggro >= trigger.
    const bool valid_ranges{
        (config.dummy_regen_delay_seconds > 0.0F) && (config.dummy_respawn_seconds > 0.0F) &&
        (config.striker_aggro_radius_meters > 0.0F) &&
        (config.striker_leash_radius_meters >= config.striker_aggro_radius_meters) &&
        (config.striker_attack_trigger_meters > 0.0F) && (config.striker_move_speed_mps > 0.0F) &&
        (config.striker_telegraph_duration_seconds > 0.0F) &&
        (config.striker_telegraph_radius_meters > 0.0F) &&
        (config.striker_attack_flash_seconds > 0.0F) && (config.striker_recover_seconds >= 0.0F) &&
        (config.striker_damage > 0.0F) && (config.striker_respawn_seconds > 0.0F)};
    return valid_ranges ? ErrorCode::Ok : ErrorCode::InvalidArgument;
}

/**
 * @brief Advances all active arena enemies (TrainingDummy and TelegraphStriker) by one fixed tick.
 *
 * @param pool Mutable enemy pool updated in place.
 * @param dt_seconds Validated positive timestep in seconds.
 * @param player_position World-space player feet position in meters.
 * @param player_aabb Player world-space bounding box tested against resolved AoE blasts.
 * @param player_health Mutable player health state receiving telegraph impact damage.
 * @param arena Read-only static arena blocks and perimeter bounds for enemy obstacle sliding.
 * @param config Read-only enemy AI tuning parameters.
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid args/config/state.
 */
ErrorCode step_enemies_ai(
    CombatEntityPool& pool,
    const float dt_seconds,
    const Vec3f& player_position,
    const Aabb3D& player_aabb,
    HealthState& player_health,
    const ArenaGeometry3D& arena,
    const EnemyAiConfig& config) noexcept {
    // Reject invalid timestep, non-finite player position, invalid AABB/arena/config, or pool count.
    if ((!std::isfinite(dt_seconds)) || (dt_seconds <= 0.0F) || (!is_finite_vec3(player_position)) ||
        (!aabb_is_valid(player_aabb)) || (pool.enemy_count > CombatEntityPool::kMaxEnemies) ||
        (arena.block_count > ArenaGeometry3D::kMaxBlocks) ||
        (validate_enemy_ai_config(config) != ErrorCode::Ok)) {
        return ErrorCode::InvalidArgument;
    }

    // Step every active enemy exhaustively by EnemyArchetype without relying on default.
    for (std::size_t i{0U}; i < pool.enemy_count; ++i) {
        const auto enemy_it{std::next(pool.enemies.begin(), static_cast<std::ptrdiff_t>(i))};
        if (!enemy_it->active) {
            continue;
        }
        tick_health_timers(enemy_it->health, dt_seconds);

        switch (enemy_it->archetype) {
            case EnemyArchetype::TrainingDummy:
                step_training_dummy(*enemy_it, dt_seconds, config);
                break;
            case EnemyArchetype::TelegraphStriker:
                step_telegraph_striker(
                    *enemy_it,
                    dt_seconds,
                    player_position,
                    player_aabb,
                    player_health,
                    arena,
                    config);
                break;
        }
    }

    return ErrorCode::Ok;
}

}  // namespace game_core
