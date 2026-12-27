#ifndef FANT_GAME_GAME_CORE_COMBAT_ENTITIES_HPP
#define FANT_GAME_GAME_CORE_COMBAT_ENTITIES_HPP

#include "arena_physics_3d.hpp"
#include "math_3d.hpp"
#include "types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace game_core {

// 0.15 s (~9 ticks at 60 Hz) makes hit-flash feedback unmistakably visible without blurring combos.
inline constexpr float kDefaultHitFlashSeconds{0.15F};

/**
 * @brief Combat allegiance determining which entities a skill shot or projectile can damage.
 */
enum class EntityFaction : std::uint8_t {
    Player = 0U, ///< Player-controlled character and player-fired skill shots.
    Enemy = 1U   ///< Arena enemies and enemy-fired attacks.
};

/**
 * @brief Graybox enemy archetypes available in the combat sandbox.
 */
enum class EnemyArchetype : std::uint8_t {
    TrainingDummy = 0U,   ///< Stationary high-HP practice target with idle regeneration.
    TelegraphStriker = 1U ///< Chasing arena enemy that commits to dodgeable ground AoE telegraphs.
};

/**
 * @brief Deterministic AI lifecycle state for arena enemies.
 */
enum class EnemyAiState : std::uint8_t {
    Idle = 0U,      ///< Standing watch at spawn awaiting aggro or resting.
    Chase = 1U,     ///< Advancing around arena obstacles toward the player.
    Telegraph = 2U, ///< Stationary windup displaying locked ground AoE warning rings.
    Attack = 3U,    ///< Impact resolution and brief blast flash window.
    Recover = 4U,   ///< Post-attack cooldown pause before resuming chase.
    Dead = 5U       ///< Defeated and awaiting automatic sandbox respawn.
};

/**
 * @brief Reusable combat health, hit-flash, and invulnerability-frame state for any actor.
 */
struct HealthState {
    // 100.0F establishes a clean percentage-scale default player health pool.
    float current_hp{100.0F};             ///< Active hit points in [0.0F, max_hp].
    float max_hp{100.0F};                 ///< Maximum hit points (> 0).
    float hit_flash_timer_seconds{0.0F};  ///< Remaining white hit-flash tint duration (s).
    float iframe_timer_seconds{0.0F};     ///< Remaining invulnerability-frame duration (s).
    bool alive{true};                     ///< False once current_hp reaches 0.0F.
};

/**
 * @brief Fixed-size deterministic combat enemy record stored inside CombatEntityPool.
 */
struct EnemyEntity {
    bool active{false};                                      ///< True when this pool slot is occupied.
    EnemyArchetype archetype{EnemyArchetype::TrainingDummy}; ///< Behavior and visual archetype.
    Vec3f spawn_position{0.0F, 0.0F, 0.0F};                  ///< World-space home/respawn feet pos (m).
    Vec3f position{0.0F, 0.0F, 0.0F};                        ///< Current world-space feet position (m).
    Vec3f velocity{0.0F, 0.0F, 0.0F};                        ///< Current world-space velocity (m/s).
    float facing_yaw_radians{0.0F};                          ///< Facing around +Y (0 faces -Z).
    // 0.45 m half-width (0.90 m width) gives clear melee/bolt silhouette slightly broader than player.
    float half_width{0.45F};                                 ///< Horizontal collider half-extent (m).
    // 1.85 m collider height matches standard graybox humanoid stature.
    float height{1.85F};                                     ///< Vertical collider height (m).
    HealthState health{};                                    ///< Enemy HP, hit-flash, and alive state.
    EnemyAiState ai_state{EnemyAiState::Idle};               ///< Active AI state-machine phase.
    float ai_timer_seconds{0.0F};                            ///< Elapsed/remaining timer for current state.
    float time_since_damaged_seconds{0.0F};                  ///< Idle timer driving dummy self-regen (s).
    Vec3f telegraph_center{0.0F, 0.0F, 0.0F};                ///< Locked non-tracking AoE blast center (m).
    // 2.6 m blast radius demands active sidestepping or DodgeDash (3.85 m burst) to clear.
    float telegraph_radius{2.6F};                            ///< Ground AoE blast radius in meters.
    // 0.85 s windup provides fair human reaction window to read rings and dodge cleanly.
    float telegraph_duration_seconds{0.85F};                 ///< Total windup duration before impact (s).
    bool telegraph_hit_applied{false};                       ///< Ensures Attack phase resolves once.
};

/**
 * @brief Fixed-capacity enemy storage pool with zero dynamic allocation.
 */
struct CombatEntityPool {
    // 16U active enemy slots comfortably handle sandbox encounters without heap allocation.
    static constexpr std::size_t kMaxEnemies{16U};

    std::array<EnemyEntity, kMaxEnemies> enemies{};  ///< Fixed-size enemy storage array.
    std::size_t enemy_count{0U};                     ///< Active enemy count in [0, kMaxEnemies].
};

/**
 * @brief Linear free-flying 3D skill-shot projectile (strictly zero homing).
 */
struct Projectile3D {
    bool active{false};                                  ///< True while flying in the arena.
    EntityFaction owner_faction{EntityFaction::Player};  ///< Faction immune to this projectile.
    Vec3f position{0.0F, 0.0F, 0.0F};                    ///< World-space center coordinates (m).
    Vec3f velocity{0.0F, 0.0F, 0.0F};                    ///< Constant linear velocity vector (m/s).
    // 0.30 m radius matches starter RangedBolt collision sphere.
    float radius_meters{0.30F};                          ///< Sphere collision radius in meters (> 0).
    // 30.0F matches starter RangedBolt direct impact damage.
    float damage{30.0F};                                 ///< Direct damage dealt on entity impact.
    float remaining_lifetime_seconds{0.0F};              ///< Remaining flight duration before despawn (s).
};

/**
 * @brief Fixed-capacity skill-shot projectile pool with zero dynamic allocation.
 */
struct ProjectilePool {
    // 32U concurrent projectiles cover rapid casting and multi-actor encounters in stack storage.
    static constexpr std::size_t kMaxProjectiles{32U};

    std::array<Projectile3D, kMaxProjectiles> projectiles{};  ///< Fixed-size projectile slots.
};

/**
 * @brief Applies combat damage to a HealthState while honoring alive status and i-frames.
 *
 * Returns false without modifying HP when target is dead, currently invulnerable
 * (iframe_timer_seconds > 0), or amount is non-finite/non-positive. Otherwise clamps current_hp
 * into [0.0F, max_hp], sets alive = false at 0.0F, and refreshes hit_flash_timer_seconds.
 *
 * @param target Mutable HealthState receiving damage.
 * @param amount Positive finite damage amount.
 * @param hit_flash_seconds Duration of visual hit-flash feedback (>= 0).
 * @return true if damage was applied; false if ignored due to dead/i-frames/invalid amount.
 */
[[nodiscard]] bool apply_damage(
    HealthState& target,
    float amount,
    float hit_flash_seconds) noexcept;

/**
 * @brief Advances hit-flash and i-frame countdown timers cleanly toward zero.
 *
 * @param target Mutable HealthState whose timers are decremented.
 * @param dt_seconds Positive elapsed simulation timestep in seconds.
 */
void tick_health_timers(HealthState& target, float dt_seconds) noexcept;

/**
 * @brief Computes an EnemyEntity's world-space axis-aligned bounding box from feet position.
 *
 * @param enemy Read-only enemy entity supplying position, half_width, and height.
 * @return World-space Aabb3D enclosing the enemy body.
 */
[[nodiscard]] Aabb3D compute_enemy_aabb(const EnemyEntity& enemy) noexcept;

/**
 * @brief Builds the default graybox combat enemy roster clear of all default arena obstacles.
 *
 * Spawns one stationary TrainingDummy at (0.0, 0.0, -6.5) facing +Z toward origin (250 HP) and
 * one TelegraphStriker at (-6.0, 0.0, -12.0) (140 HP).
 *
 * @return Populated CombatEntityPool ready for simulation.
 */
[[nodiscard]] CombatEntityPool build_default_combat_enemies() noexcept;

/**
 * @brief Inserts a validated linear skill-shot projectile into the first inactive pool slot.
 *
 * @param pool Mutable ProjectilePool receiving the new projectile.
 * @param projectile Projectile parameters (finite pos/velocity, non-zero speed, positive radius/lifetime).
 * @return ErrorCode::Ok on insertion, ErrorCode::InvalidArgument on invalid parameters, or
 *         ErrorCode::BufferFull when all kMaxProjectiles slots are occupied.
 */
[[nodiscard]] ErrorCode spawn_projectile(
    ProjectilePool& pool,
    const Projectile3D& projectile) noexcept;

/**
 * @brief Steps all active linear projectiles against arena geometry, boundaries, enemies, and player.
 *
 * Integrates constant linear velocity (zero homing), despawns expired/out-of-bounds shots, blocks
 * shots colliding with static arena obstacles (pillars/walls), and applies damage on impact with
 * opposing living actors (phasing harmlessly through invulnerable i-framed actors).
 *
 * @param pool Mutable pool of active projectiles stepped in place.
 * @param dt_seconds Positive finite simulation timestep in seconds.
 * @param arena Read-only static arena floor, perimeter, and obstacle blocks.
 * @param enemies Mutable enemy pool checked against player-owned projectiles.
 * @param player_aabb Read-only player world-space bounding box checked against enemy projectiles.
 * @param player_health Mutable player health state checked against enemy projectiles.
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid timestep/arena/pool/AABB.
 */
[[nodiscard]] ErrorCode step_projectiles(
    ProjectilePool& pool,
    float dt_seconds,
    const ArenaGeometry3D& arena,
    CombatEntityPool& enemies,
    const Aabb3D& player_aabb,
    HealthState& player_health) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_COMBAT_ENTITIES_HPP
