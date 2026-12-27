#ifndef FANT_GAME_GAME_CORE_ARENA_PHYSICS_3D_HPP
#define FANT_GAME_GAME_CORE_ARENA_PHYSICS_3D_HPP

#include "input_frame.hpp"
#include "math_3d.hpp"
#include "types.hpp"

#include <array>
#include <cstddef>

namespace game_core {

// 2.0F upper bound caps combat movement speed multipliers (normal 1.0x, cast slows < 1.0x,
// minor haste effects up to 2.0x) while preventing pathological runaway velocities.
inline constexpr float kMaxMovementSpeedMultiplier{2.0F};

/**
 * @brief Centralized tuning parameters for 3D character movement, sprinting, jumping, and size.
 *
 * Keeps all feel constants in a single MISRA-clean value struct so future combat and movement
 * iterations can swap presets or bind runtime tuning without touching simulation code.
 */
struct MovementConfig {
    // 7.0 m/s delivers brisk third-person action-MMO run speed across a 60 m arena.
    float run_speed_mps{7.0F};
    // 1.45x sprint multiplier yields ~10.15 m/s sprinting without feeling uncontrollable.
    float sprint_multiplier{1.45F};
    // 9.2 m/s vertical takeoff speed reaches ~1.76 m apex under 24 m/s^2 gravity, clearing 1.2 m steps.
    float jump_speed_mps{9.2F};
    // 24.0 m/s^2 (~2.45g) gives snappy action-MMO jump arcs rather than floaty lunar gravity.
    float gravity_mps2{24.0F};
    // 65.0 m/s^2 ground acceleration reaches full run speed in ~0.11 s for responsive footwork.
    float ground_accel_mps2{65.0F};
    // 18.0 m/s^2 airborne acceleration allows light-to-moderate mid-air landing adjustments.
    float air_accel_mps2{18.0F};
    // 12.0 rad/s (~688 deg/s) smoothly turns the character proxy within ~0.25 s on 180-deg flips.
    float turn_speed_rad_per_sec{12.0F};
    // 0.10 s (6 ticks at 60 Hz) coyote grace window allows jumping cleanly right after leaving a ledge.
    float coyote_time_seconds{0.10F};
    // 0.12 s (~7 ticks at 60 Hz) pre-landing jump buffer prevents dropped jumps on touch-down.
    float jump_buffer_seconds{0.12F};
    // 0.40 m half-width (0.80 m total width) matches human shoulder clearance in 1-meter world scale.
    float player_half_width{0.40F};
    // 1.80 m collider height matches standard human-scale character height.
    float player_height{1.80F};
};

/**
 * @brief Axis-aligned static graybox world block with visual tint color.
 */
struct StaticBlock3D {
    Aabb3D bounds{};                            ///< World-space AABB collider in meters.
    // Cool gray-slate (130, 140, 158, 255) distinguishes default architecture from ground and player.
    ColorRgba color{130U, 140U, 158U, 255U};    ///< Solid RGBA tint used when rendering this block.
};

/**
 * @brief Fixed-capacity static 3D graybox arena geometry (ground bounds + static AABB obstacles).
 */
struct ArenaGeometry3D {
    // 32U static blocks comfortably model stepped platforms, pillars, cover walls, and arches
    // without heap allocation.
    static constexpr std::size_t kMaxBlocks{32U};

    // 30.0 m half-extents establish a 60 m x 60 m playable arena spanning [-30, +30] on X and Z.
    float half_extent_x{30.0F};
    float half_extent_z{30.0F};
    float ground_y{0.0F};                       ///< Elevation of the flat floor plane in meters.
    std::array<StaticBlock3D, kMaxBlocks> blocks{};  ///< Fixed-size array of static world AABBs.
    std::size_t block_count{0U};                ///< Number of active blocks in [0, kMaxBlocks].
};

/**
 * @brief Deterministic 3D character kinematic and jump-timer state.
 */
struct Player3DState {
    Vec3f position{0.0F, 0.0F, 0.0F};           ///< Feet center on XZ, bottom contact at Y (meters).
    Vec3f velocity{0.0F, 0.0F, 0.0F};           ///< World-space linear velocity in m/s.
    float facing_yaw_radians{0.0F};             ///< Character facing around +Y (0.0F faces -Z).
    bool grounded{true};                        ///< True when supported by ground or a block top.
    float coyote_timer_seconds{0.0F};           ///< Remaining post-ledge coyote jump window (s).
    float jump_buffer_timer_seconds{0.0F};      ///< Remaining pre-landing buffered jump window (s).
    bool sprinting{false};                      ///< True when Shift sprint is active while moving.
};

/**
 * @brief Per-tick combat movement overrides applied during casts, charges, and dodge dashes.
 *
 * Keeps combat skill tuning decoupled from physics sweeps while supporting moving-cast speed
 * scaling, camera-forward facing alignment, and collision-safe dash velocity overrides.
 */
struct MovementModifier {
    // 1.0F preserves unmodified run speed during idle movement or full-mobility skills.
    float speed_multiplier{1.0F};
    bool allow_sprint{true};                  ///< False suppresses Shift sprinting (e.g., while charging).
    bool lock_facing_to_camera{false};        ///< True smoothly rotates facing toward camera yaw.
    bool snap_facing_to_camera{false};        ///< True immediately aligns facing to camera yaw this tick.
    bool dash_override_active{false};         ///< True drives XZ velocity directly from dash_velocity_xz.
    Vec3f dash_velocity_xz{0.0F, 0.0F, 0.0F}; ///< World-space horizontal dash velocity in m/s.
};

/**
 * @brief Builds the deterministic modular 60 m x 60 m graybox test arena.
 *
 * Keeps the origin spawn area clear and populates stepped jump platforms (0.8 m, 1.6 m, 2.4 m),
 * an elevated terrace + high jump pad, tall sightline/camera-occlusion pillars, cover walls, and
 * an overhead archway for testing verticality, wall-sliding, and camera occlusion.
 *
 * @return Populated ArenaGeometry3D with all blocks validated inside arena extents.
 */
[[nodiscard]] ArenaGeometry3D build_default_graybox_arena() noexcept;

/**
 * @brief Computes the player's axis-aligned 3D bounding box from feet position and MovementConfig.
 *
 * @param feet_position Player feet center on XZ and bottom elevation on Y.
 * @param config MovementConfig supplying player_half_width and player_height.
 * @return World-space Aabb3D enclosing the player body.
 */
[[nodiscard]] Aabb3D compute_player_aabb(
    const Vec3f& feet_position,
    const MovementConfig& config) noexcept;

/**
 * @brief Validates that all numeric fields in MovementConfig are finite and physically valid.
 *
 * @param config Movement tuning parameters to validate.
 * @return ErrorCode::Ok if all speeds, accelerations, timers, and dimensions are valid;
 *         ErrorCode::InvalidArgument otherwise.
 */
[[nodiscard]] ErrorCode validate_movement_config(const MovementConfig& config) noexcept;

/**
 * @brief Validates that all fields in MovementModifier are finite and within allowed bounds.
 *
 * @param modifier Per-tick combat movement modifier to validate.
 * @return ErrorCode::Ok if speed_multiplier is finite in [0.0F, kMaxMovementSpeedMultiplier]
 *         and dash_velocity_xz components are finite; ErrorCode::InvalidArgument otherwise.
 */
[[nodiscard]] ErrorCode validate_movement_modifier(const MovementModifier& modifier) noexcept;

/**
 * @brief Advances player 3D movement, facing, sprint, jump physics, and AABB collisions by one tick.
 *
 * Delegates to the 6-argument overload using default unmodified MovementModifier{}.
 *
 * @param player Mutable player kinematic state updated in place.
 * @param input Validated fixed-size player input snapshot for this tick.
 * @param camera_yaw_radians Active camera horizontal yaw in radians (0.0F looks toward -Z).
 * @param arena Read-only static arena bounds and obstacle AABBs.
 * @param config Read-only movement and jump tuning parameters.
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid input/config/arena.
 */
[[nodiscard]] ErrorCode step_player_movement_3d(
    Player3DState& player,
    const InputFrame& input,
    float camera_yaw_radians,
    const ArenaGeometry3D& arena,
    const MovementConfig& config) noexcept;

/**
 * @brief Advances player 3D movement, facing, sprint, jump physics, and collisions with combat overrides.
 *
 * Implements FFXIV-Legacy camera-relative WASD (plus LMB+RMB forward run), RMB/crosshair/combat
 * facing alignment, per-skill speed scaling, sprint gating, collision-safe dash velocity overrides,
 * coyote time, jump buffering, light air steering, horizontal wall-sliding, top-surface landing,
 * underside ceiling stops, and outer arena boundary clamping.
 *
 * @param player Mutable player kinematic state updated in place.
 * @param input Validated fixed-size player input snapshot for this tick.
 * @param camera_yaw_radians Active camera horizontal yaw in radians (0.0F looks toward -Z).
 * @param arena Read-only static arena bounds and obstacle AABBs.
 * @param config Read-only movement and jump tuning parameters.
 * @param modifier Read-only per-tick combat speed, facing, sprint, and dash overrides.
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid arguments/state.
 */
[[nodiscard]] ErrorCode step_player_movement_3d(
    Player3DState& player,
    const InputFrame& input,
    float camera_yaw_radians,
    const ArenaGeometry3D& arena,
    const MovementConfig& config,
    const MovementModifier& modifier) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_ARENA_PHYSICS_3D_HPP
