#ifndef FANT_GAME_GAME_CORE_ENEMY_AI_HPP
#define FANT_GAME_GAME_CORE_ENEMY_AI_HPP

#include "arena_physics_3d.hpp"
#include "combat_entities.hpp"
#include "math_3d.hpp"
#include "types.hpp"

namespace game_core {

/**
 * @brief Centralized tuning parameters for TrainingDummy and TelegraphStriker enemy AI.
 *
 * Keeps aggro/leash radii, chase speed, telegraph timings, damage, and respawn windows in a
 * single trivially copyable value struct for deterministic simulation and tuning.
 */
struct EnemyAiConfig {
    // 4.0 s without taking damage lets players finish multi-skill combos before dummy heals.
    float dummy_regen_delay_seconds{4.0F};
    // 3.0 s respawn keeps dummy practice brisk after lethal damage testing.
    float dummy_respawn_seconds{3.0F};
    // 12.0 m aggro radius engages players entering the northwest courtyard without pulling at spawn.
    float striker_aggro_radius_meters{12.0F};
    // 22.0 m leash radius allows kiting around courtyard pillars before resetting home.
    float striker_leash_radius_meters{22.0F};
    // 3.8 m trigger distance lets Striker commit to a 2.6 m AoE telegraph once close enough.
    float striker_attack_trigger_meters{3.8F};
    // 4.2 m/s (60% of 7.0 m/s player run speed) enables kiting and moving-cast spacing.
    float striker_move_speed_mps{4.2F};
    // 0.85 s telegraph windup gives clear visual warning to sidestep or DodgeDash cleanly.
    float striker_telegraph_duration_seconds{0.85F};
    // 2.6 m blast radius demands active movement or DodgeDash (3.85 m burst) to escape.
    float striker_telegraph_radius_meters{2.6F};
    // 0.18 s (~11 ticks) flashes the resolved blast ring clearly after impact.
    float striker_attack_flash_seconds{0.18F};
    // 1.10 s recovery window rewards dodging with a safe counter-attack opening.
    float striker_recover_seconds{1.10F};
    // 22.0 damage (~5 hits on 100 HP player) makes enemy telegraphs dangerous yet forgiving.
    float striker_damage{22.0F};
    // 4.0 s striker respawn refreshes the sandbox encounter cleanly after defeat.
    float striker_respawn_seconds{4.0F};
};

/**
 * @brief Validates that every timing, radius, speed, and damage field in EnemyAiConfig is valid.
 *
 * @param config Enemy AI configuration to validate.
 * @return ErrorCode::Ok if all fields are finite, positive, and satisfy leash >= aggro;
 *         ErrorCode::InvalidArgument otherwise.
 */
[[nodiscard]] ErrorCode validate_enemy_ai_config(const EnemyAiConfig& config) noexcept;

/**
 * @brief Advances all active arena enemies (TrainingDummy and TelegraphStriker) by one fixed tick.
 *
 * Resolves TrainingDummy idle regeneration/respawn and TelegraphStriker Idle -> Chase (with
 * obstacle-sliding AABB sweeps) -> locked non-tracking Telegraph -> Attack (honoring player
 * i-frames) -> Recover -> Dead/Respawn deterministically.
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
[[nodiscard]] ErrorCode step_enemies_ai(
    CombatEntityPool& pool,
    float dt_seconds,
    const Vec3f& player_position,
    const Aabb3D& player_aabb,
    HealthState& player_health,
    const ArenaGeometry3D& arena,
    const EnemyAiConfig& config) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_ENEMY_AI_HPP
