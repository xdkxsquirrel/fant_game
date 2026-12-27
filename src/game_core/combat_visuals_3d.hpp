#ifndef FANT_GAME_GAME_CORE_COMBAT_VISUALS_3D_HPP
#define FANT_GAME_GAME_CORE_COMBAT_VISUALS_3D_HPP

#include "arena_physics_3d.hpp"
#include "combat_entities.hpp"
#include "player_combat.hpp"
#include "render_scene_3d.hpp"
#include "types.hpp"

#include <cstddef>

namespace game_core {

// 10 arc segments + 2 radial edges = 12 debug lines tracing the exact QuickSlash fan sector.
inline constexpr std::size_t kSlashArcSegmentCount{10U};

// 12 wireframe edges trace the exact oriented 3D ChargedThrust corridor box.
inline constexpr std::size_t kThrustCorridorLineCount{12U};

// 16 polygon segments yield a crisp ground telegraph ring while staying well inside kMaxDebugLines.
inline constexpr std::size_t kTelegraphRingSegmentCount{16U};

// 4 tick segments form the screen-center '+' crosshair reticle in free mouse-look mode.
inline constexpr std::size_t kCrosshairLineCount{4U};

/**
 * @brief Selects the visual tint color for the player CharacterProxy based on combat and movement state.
 *
 * Priority order: defeated dark crimson -> bright white hit-flash -> electric cyan Dodge i-frames
 * -> warm orange Charging/Active cast -> airborne sky cyan -> sprint amber -> grounded emerald.
 *
 * @param player Read-only 3D player kinematic state.
 * @param combat Read-only 3D player combat state.
 * @return Solid RGBA tint color for rendering the player proxy.
 */
[[nodiscard]] ColorRgba select_player_combat_color(
    const Player3DState& player,
    const PlayerCombatState& combat) noexcept;

/**
 * @brief Emits combat solid meshes (enemies, projectile spheres, overhead HP and cast/charge bars).
 *
 * Strictly read-only over simulation state with zero dynamic allocation. Propagates BufferFull
 * immediately if out_scene lacks remaining mesh slots.
 *
 * @param player Read-only 3D player kinematic state.
 * @param combat Read-only player combat, HP, and cast/charge progress state.
 * @param enemies Read-only arena enemy pool.
 * @param projectiles Read-only active skill-shot projectile pool.
 * @param movement_config Read-only movement config supplying player height for overhead bar placement.
 * @param camera_yaw_radians Active camera yaw used to orient camera-facing overhead bars.
 * @param out_scene Destination RenderScene3D receiving emitted solid mesh commands.
 * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument on corrupt counts/yaw, or
 *         ErrorCode::BufferFull if out_scene reaches mesh_capacity().
 */
[[nodiscard]] ErrorCode emit_combat_meshes(
    const Player3DState& player,
    const PlayerCombatState& combat,
    const CombatEntityPool& enemies,
    const ProjectilePool& projectiles,
    const MovementConfig& movement_config,
    float camera_yaw_radians,
    RenderScene3D& out_scene) noexcept;

/**
 * @brief Emits 3D combat debug lines (slash arcs, thrust corridors, enemy AoE rings, crosshair).
 *
 * Strictly read-only over simulation state with zero dynamic allocation. Propagates BufferFull
 * immediately if out_scene lacks remaining debug line slots.
 *
 * @param player Read-only 3D player kinematic state.
 * @param combat Read-only player combat and active melee visual state.
 * @param enemies Read-only arena enemy pool supplying TelegraphStriker AoE ring states.
 * @param camera_state Read-only active frame camera state used to suspend the near-plane crosshair.
 * @param crosshair_cam_active True when free mouse-look crosshair reticle should be emitted.
 * @param out_scene Destination RenderScene3D receiving emitted debug line segments.
 * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument on invalid camera/counts, or
 *         ErrorCode::BufferFull if out_scene reaches line_capacity().
 */
[[nodiscard]] ErrorCode emit_combat_debug_lines(
    const Player3DState& player,
    const PlayerCombatState& combat,
    const CombatEntityPool& enemies,
    const CameraState3D& camera_state,
    bool crosshair_cam_active,
    RenderScene3D& out_scene) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_COMBAT_VISUALS_3D_HPP
