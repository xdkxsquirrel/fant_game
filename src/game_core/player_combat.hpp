#ifndef FANT_GAME_GAME_CORE_PLAYER_COMBAT_HPP
#define FANT_GAME_GAME_CORE_PLAYER_COMBAT_HPP

#include "arena_physics_3d.hpp"
#include "combat_entities.hpp"
#include "combat_skills.hpp"
#include "input_frame.hpp"
#include "math_3d.hpp"
#include "orbit_camera_3d.hpp"
#include "types.hpp"

#include <array>

namespace game_core {

// 2.5 s player respawn delay gives clear defeat feedback without stalling sandbox iteration.
inline constexpr float kPlayerRespawnDelaySeconds{2.5F};

/**
 * @brief Short-lived geometric visual payload emitted when a player melee skill activates.
 *
 * Allows combat_visuals_3d to draw the exact slash arc or thrust corridor hitbox without
 * duplicating skill-scaling math in the renderer layer.
 */
struct ActiveSkillVisual {
    bool active{false};                          ///< True while the swing/thrust visual is visible.
    SkillShape shape{SkillShape::MeleeArc};      ///< Geometric primitive to draw (arc or box).
    Vec3f origin{0.0F, 0.0F, 0.0F};              ///< World-space origin of the swing/corridor (m).
    float aim_yaw_radians{0.0F};                 ///< Locked horizontal aim yaw around +Y (rad).
    float range_meters{0.0F};                    ///< Resolved arc radius or thrust reach (m).
    float half_angle_radians{0.0F};              ///< Resolved arc half-angle for MeleeArc (rad).
    float half_width_meters{0.0F};               ///< Resolved corridor half-width for MeleeBox (m).
    float remaining_seconds{0.0F};               ///< Remaining visual display duration (s).
    float duration_seconds{0.0F};                ///< Total visual display duration (s).
};

/**
 * @brief Complete deterministic player combat, cooldown, cast/charge, and respawn state.
 *
 * Zero dynamic allocation and trivially copyable for deterministic replay and snapshot testing.
 */
struct PlayerCombatState {
    HealthState health{};                                          ///< Player HP, flash, i-frames, alive.
    bool awaiting_respawn{false};                                  ///< True while defeated awaiting respawn.
    float respawn_timer_seconds{0.0F};                             ///< Remaining defeat respawn timer (s).
    CastPhase phase{CastPhase::Idle};                              ///< Active combat action phase.
    SkillId active_skill{SkillId::QuickSlash};                     ///< Currently executing skill ID.
    float phase_elapsed_seconds{0.0F};                             ///< Time spent in current CastPhase (s).
    float charge_ratio{0.0F};                                      ///< Normalized cast/charge ratio [0, 1].
    float locked_aim_yaw_radians{0.0F};                            ///< Camera aim yaw locked for skill.
    Vec3f dash_direction_xz{0.0F, 0.0F, -1.0F};                    ///< Unit XZ direction of active DodgeDash.
    bool projectile_spawned_this_cast{false};                      ///< Guards RangedBolt to 1 shot/cast.
    std::array<float, kSkillSlotCount> cooldowns_remaining{};      ///< Per-slot cooldown timers (s).
    std::array<bool, CombatEntityPool::kMaxEnemies> hit_enemies_this_swing{}; ///< Single-hit melee guard.
    ActiveSkillVisual active_visual{};                             ///< Latest melee hitbox visual state.
};

/**
 * @brief Computes the unit 3D launch direction for a manually aimed ranged skill-shot bolt.
 *
 * In Hybrid MMO mode (!crosshair_cam_active), returns horizontal yaw_forward_xz(camera.yaw_radians)
 * so bolts travel straight across the arena rather than diving into the ground from default orbit
 * elevation. In Crosshair mouse-look mode (crosshair_cam_active), casts the camera center ray
 * against arena blocks and floor up to 40 m ahead of pivot (clamped >= 4 m ahead of pivot) and
 * aims from chest_origin directly through that world point.
 *
 * @param chest_origin World-space projectile spawn origin near the player's chest (m).
 * @param camera Active orbit camera state supplying yaw, pitch, and resolved spring-arm distance.
 * @param camera_config Camera tuning parameters supplying pivot_height and floor clearance.
 * @param arena Read-only static arena blocks and floor elevation for crosshair aim raycasting.
 * @param player_feet World-space player feet coordinates (m).
 * @param crosshair_cam_active True when free mouse-look crosshair mode is active.
 * @return Normalized unit 3D launch direction vector (zero auto-targeting).
 */
[[nodiscard]] Vec3f compute_ranged_aim_direction(
    const Vec3f& chest_origin,
    const OrbitCameraState& camera,
    const CameraConfig& camera_config,
    const ArenaGeometry3D& arena,
    const Vec3f& player_feet,
    bool crosshair_cam_active) noexcept;

/**
 * @brief Steps the deterministic player skill-shot combat state machine by one fixed tick.
 *
 * Updates cooldowns, health timers, player defeat/respawn, DodgeDash cast-canceling and i-frames,
 * moving casts/hold-to-charge progress, per-skill MovementModifier speed scaling, melee arc/box
 * overlap resolution, and linear ranged bolt spawning with zero auto-targeting.
 *
 * @param combat Mutable player combat state updated in place.
 * @param player Mutable player kinematic state (reset to origin on respawn).
 * @param input Validated fixed-size player input snapshot for this tick.
 * @param camera Read-only active orbit camera state supplying aim yaw/pitch/distance.
 * @param camera_config Read-only camera tuning parameters.
 * @param arena Read-only static arena geometry for aim raycast and respawn ground elevation.
 * @param movement_config Read-only movement/collider tuning supplying player height.
 * @param enemies Mutable enemy pool checked against melee skill-shot hitboxes.
 * @param projectiles Mutable projectile pool receiving spawned ranged skill-shot bolts.
 * @param out_movement_modifier Output MovementModifier consumed by step_player_movement_3d().
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid inputs/configs/pools.
 */
[[nodiscard]] ErrorCode step_player_combat(
    PlayerCombatState& combat,
    Player3DState& player,
    const InputFrame& input,
    const OrbitCameraState& camera,
    const CameraConfig& camera_config,
    const ArenaGeometry3D& arena,
    const MovementConfig& movement_config,
    CombatEntityPool& enemies,
    ProjectilePool& projectiles,
    MovementModifier& out_movement_modifier) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_PLAYER_COMBAT_HPP
