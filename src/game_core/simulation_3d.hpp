#ifndef FANT_GAME_GAME_CORE_SIMULATION_3D_HPP
#define FANT_GAME_GAME_CORE_SIMULATION_3D_HPP

#include "arena_physics_3d.hpp"
#include "combat_entities.hpp"
#include "enemy_ai.hpp"
#include "input_frame.hpp"
#include "orbit_camera_3d.hpp"
#include "player_combat.hpp"
#include "render_scene_3d.hpp"
#include "types.hpp"

#include <cstdint>

namespace game_core {

/**
 * @brief Complete deterministic 3D combat sandbox simulation state with zero heap allocation.
 *
 * Encapsulates movement/camera/AI tuning configs, static graybox arena geometry, player kinematics
 * and skill-shot combat state, arena enemies, linear projectiles, Hybrid MMO / Crosshair orbit
 * camera state, and simulation tick counter in a single trivially copyable value.
 */
struct WorldState3D {
    MovementConfig movement_config{};  ///< Player movement, sprint, jump, and collider tuning.
    CameraConfig camera_config{};      ///< Hybrid MMO / Crosshair orbit camera configuration.
    EnemyAiConfig enemy_ai_config{};   ///< TrainingDummy and TelegraphStriker AI tuning config.
    ArenaGeometry3D arena{};           ///< Static 60 m x 60 m graybox arena bounds and AABB blocks.
    Player3DState player{};            ///< Controllable 3D character kinematic and jump state.
    PlayerCombatState player_combat{}; ///< Player HP, skill cooldowns, moving cast/charge, and dodge.
    CombatEntityPool enemies{};        ///< Fixed-capacity arena enemies (Dummy + Striker).
    ProjectilePool projectiles{};      ///< Fixed-capacity linear skill-shot projectiles.
    OrbitCameraState camera{};         ///< Persistent third-person spherical orbit camera state.
    std::uint64_t tick_count{0ULL};    ///< Total completed fixed ticks since init_world_3d().
    bool initialized{false};           ///< Guard flag preventing tick_3d() before init_world_3d().
};

/**
 * @brief Validates tuning configs, builds the default 3D graybox arena and enemies, and spawns player.
 *
 * Places the player grounded at (0, arena.ground_y, 0) facing -Z, resets player combat state and
 * projectiles, populates default combat enemies, resets the orbit camera behind the player at
 * default distance/pitch, zeroes tick_count, and marks world.initialized = true.
 *
 * @param world WorldState3D instance initialized in place.
 * @return ErrorCode::Ok if movement_config, camera_config, and enemy_ai_config are valid;
 *         ErrorCode::InvalidArgument otherwise.
 */
[[nodiscard]] ErrorCode init_world_3d(WorldState3D& world) noexcept;

/**
 * @brief Advances the 3D combat sandbox simulation by one validated tick and emits a RenderScene3D.
 *
 * Always clears out_scene at entry so failed ticks never leave stale draw commands. Validates
 * world initialization and input invariants, steps player skill-shot combat and movement physics,
 * advances linear projectiles and enemy AI, updates the orbit/crosshair camera, increments
 * tick_count, and emits arena, combat meshes (enemies, projectiles, overhead bars), and debug lines
 * (perimeter, facing ray, slash arcs, thrust corridors, enemy AoE rings, and crosshair reticle).
 *
 * @param world Mutable 3D simulation state advanced by one fixed timestep.
 * @param input Validated platform-agnostic input snapshot for this tick.
 * @param out_scene Caller-owned 3D render scene populated with frame commands.
 * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument on invalid world/input/state, or
 *         ErrorCode::BufferFull if out_scene cannot store all emitted meshes or debug lines.
 */
[[nodiscard]] ErrorCode tick_3d(
    WorldState3D& world,
    const InputFrame& input,
    RenderScene3D& out_scene) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_SIMULATION_3D_HPP
