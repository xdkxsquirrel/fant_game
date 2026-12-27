#include "arena_physics_3d.hpp"

#include <cmath>
#include <cstddef>
#include <iterator>

namespace game_core {

namespace {

// 1.0e-6F threshold classifies non-zero horizontal move intent without reacting to float noise.
constexpr float kMinIntentSquared{1.0e-6F};

// 1.0F unit step accumulates opposing digital movement inputs so opposite keys cancel cleanly.
constexpr float kAxisUnitStep{1.0F};

/**
 * @brief Horizontal XZ target velocity and active intent flag derived from player input.
 */
struct HorizontalIntent {
    Vec3f direction{0.0F, 0.0F, 0.0F};  ///< Normalized world-space XZ movement direction.
    bool active{false};                 ///< True when net horizontal movement intent is non-zero.
};

/**
 * @brief Appends a validated static block to ArenaGeometry3D if capacity remains.
 *
 * @param arena Target arena geometry populated in place.
 * @param block Static block bounds and color to store.
 */
void append_block(ArenaGeometry3D& arena, const StaticBlock3D& block) noexcept {
    // Guard against exceeding fixed block storage or inserting invalid bounding boxes.
    if ((arena.block_count >= ArenaGeometry3D::kMaxBlocks) || (!aabb_is_valid(block.bounds))) {
        return;
    }

    // Store via iterator offset to satisfy MISRA/clang-tidy bounds checks under -fno-exceptions.
    const auto slot{
        std::next(arena.blocks.begin(), static_cast<std::ptrdiff_t>(arena.block_count))};
    *slot = block;
    ++arena.block_count;
}

/**
 * @brief Tests strict open-interval overlap between two Aabb3D boxes on all three axes.
 *
 * Strict inequalities ensure resting flush on a platform top or sliding flush along a wall
 * never triggers false sideways or vertical snagging.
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
 * @brief Validates that ArenaGeometry3D extents and active block count are finite and usable.
 *
 * @param arena Arena geometry to validate.
 * @param config MovementConfig supplying player_half_width to ensure the arena can fit the player.
 * @return true if arena extents, ground_y, block_count, and active blocks are valid.
 */
[[nodiscard]] bool is_valid_arena(
    const ArenaGeometry3D& arena,
    const MovementConfig& config) noexcept {
    // Reject non-finite extents/ground, out-of-range block counts, or arenas narrower than player.
    if ((!std::isfinite(arena.half_extent_x)) || (!std::isfinite(arena.half_extent_z)) ||
        (!std::isfinite(arena.ground_y)) || (arena.half_extent_x < config.player_half_width) ||
        (arena.half_extent_z < config.player_half_width) ||
        (arena.block_count > ArenaGeometry3D::kMaxBlocks)) {
        return false;
    }

    // Verify every active static block holds a valid finite AABB.
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        if (!aabb_is_valid(block_it->bounds)) {
            return false;
        }
    }

    return true;
}

/**
 * @brief Computes FFXIV-Legacy camera-relative horizontal movement intent on the XZ plane.
 *
 * @param input Validated player input frame for this tick.
 * @param camera_yaw_radians Active camera horizontal yaw in radians.
 * @return Normalized XZ direction and active flag.
 */
[[nodiscard]] HorizontalIntent compute_horizontal_intent(
    const InputFrame& input,
    const float camera_yaw_radians) noexcept {
    float forward_axis{0.0F};
    float right_axis{0.0F};

    // Treat W/Up or simultaneous LMB+RMB hold as forward movement along camera XZ forward.
    if (input.move_up || (input.mouse_left_held && input.mouse_right_held)) {
        forward_axis += kAxisUnitStep;
    }
    // Treat S/Down as full-speed backward movement along camera -forward (cancels W cleanly).
    if (input.move_down) {
        forward_axis -= kAxisUnitStep;
    }
    // Treat D/Right and A/Left as pure camera-relative strafing.
    if (input.move_right) {
        right_axis += kAxisUnitStep;
    }
    if (input.move_left) {
        right_axis -= kAxisUnitStep;
    }

    // Combine camera XZ forward/right basis vectors and normalize diagonals to unit speed.
    const Vec3f cam_fwd{yaw_forward_xz(camera_yaw_radians)};
    const Vec3f cam_right{yaw_right_xz(camera_yaw_radians)};
    const Vec3f raw_wish{
        vec3_add(vec3_scale(cam_fwd, forward_axis), vec3_scale(cam_right, right_axis))};
    const Vec3f norm_wish{normalize_vec3(raw_wish)};
    return HorizontalIntent{norm_wish, vec3_length_sq(norm_wish) > kMinIntentSquared};
}

/**
 * @brief Updates horizontal player velocity with combat overrides, ground accel, or air steering.
 *
 * @param player Mutable player state whose X/Z velocity and sprinting flag are updated.
 * @param intent Camera-relative horizontal movement direction and active flag.
 * @param sprint_held Whether Shift sprint is currently held.
 * @param dt_seconds Validated step duration in seconds.
 * @param config Movement speed and acceleration parameters.
 * @param modifier Per-tick combat speed scaling, sprint gating, and dash velocity override.
 */
void integrate_horizontal_velocity(
    Player3DState& player,
    const HorizontalIntent& intent,
    const bool sprint_held,
    const float dt_seconds,
    const MovementConfig& config,
    const MovementModifier& modifier) noexcept {
    // Override horizontal velocity directly during Dodge/Dash while suppressing sprint state.
    if (modifier.dash_override_active) {
        player.sprinting = false;
        player.velocity.x = modifier.dash_velocity_xz.x;
        player.velocity.z = modifier.dash_velocity_xz.z;
        return;
    }

    // Activate sprinting only when allowed by combat state and Shift is held with move intent.
    player.sprinting = modifier.allow_sprint && sprint_held && intent.active;

    // Preserve airborne horizontal momentum when no directional steering keys are held.
    if ((!player.grounded) && (!intent.active)) {
        return;
    }

    // Compute desired XZ velocity scaled by sprint and combat modifier within accel * dt budget.
    const float speed_scale{player.sprinting ? config.sprint_multiplier : 1.0F};
    const float target_speed{
        intent.active ? (config.run_speed_mps * speed_scale * modifier.speed_multiplier) : 0.0F};
    const float target_vx{intent.direction.x * target_speed};
    const float target_vz{intent.direction.z * target_speed};

    const float delta_vx{target_vx - player.velocity.x};
    const float delta_vz{target_vz - player.velocity.z};
    const float delta_len{std::sqrt((delta_vx * delta_vx) + (delta_vz * delta_vz))};
    const float accel{player.grounded ? config.ground_accel_mps2 : config.air_accel_mps2};
    const float max_delta{accel * dt_seconds};

    // Snap directly to target velocity if reachable this tick; otherwise step toward it smoothly.
    if (delta_len <= max_delta) {
        player.velocity.x = target_vx;
        player.velocity.z = target_vz;
    } else if (delta_len > 0.0F) {
        const float ratio{max_delta / delta_len};
        player.velocity.x += delta_vx * ratio;
        player.velocity.z += delta_vz * ratio;
    }
}

/**
 * @brief Rotates or snaps player facing yaw toward camera forward (RMB/crosshair/combat) or travel.
 *
 * @param player Mutable player state whose facing_yaw_radians is updated.
 * @param intent Camera-relative movement intent for the current tick.
 * @param input Validated player input supplying mouse_right_held, crosshair_cam_active, and dt.
 * @param camera_yaw_radians Active camera horizontal yaw in radians.
 * @param config MovementConfig supplying turn_speed_rad_per_sec.
 * @param modifier Per-tick combat facing lock and instant-snap overrides.
 */
void update_facing_yaw(
    Player3DState& player,
    const HorizontalIntent& intent,
    const InputFrame& input,
    const float camera_yaw_radians,
    const MovementConfig& config,
    const MovementModifier& modifier) noexcept {
    // Snap facing immediately to camera forward on skill launch when requested by combat state.
    if (modifier.snap_facing_to_camera) {
        player.facing_yaw_radians = wrap_angle_radians(camera_yaw_radians);
        return;
    }

    const bool camera_facing_locked{
        input.mouse_right_held || input.crosshair_cam_active || modifier.lock_facing_to_camera};
    // Keep existing facing when idle and no camera-facing lock is active.
    if ((!camera_facing_locked) && (!intent.active)) {
        return;
    }

    // Lock facing toward camera forward under RMB/crosshair/combat; otherwise align to travel.
    const float desired_yaw{
        camera_facing_locked
            ? wrap_angle_radians(camera_yaw_radians)
            : std::atan2(-intent.direction.x, -intent.direction.z)};

    // Step along the shortest wrapped angular path clamped to turn_speed * dt.
    const float angle_diff{wrap_angle_radians(desired_yaw - player.facing_yaw_radians)};
    const float max_turn{config.turn_speed_rad_per_sec * input.dt_seconds};
    const float applied_turn{clamp_float(angle_diff, -max_turn, max_turn)};
    player.facing_yaw_radians = wrap_angle_radians(player.facing_yaw_radians + applied_turn);
}

/**
 * @brief Updates coyote/jump-buffer timers and triggers vertical jump impulse when eligible.
 *
 * @param player Mutable player state updated with timers and vertical takeoff velocity.
 * @param jump_pressed True on the rising edge of Space press this tick.
 * @param dt_seconds Validated step duration in seconds.
 * @param config MovementConfig supplying jump_speed_mps, coyote_time, and jump_buffer_seconds.
 */
void update_jump_state(
    Player3DState& player,
    const bool jump_pressed,
    const float dt_seconds,
    const MovementConfig& config) noexcept {
    // Refresh coyote timer while grounded; otherwise count down remaining ledge grace time.
    if (player.grounded) {
        player.coyote_timer_seconds = config.coyote_time_seconds;
    } else {
        player.coyote_timer_seconds =
            clamp_float(player.coyote_timer_seconds - dt_seconds, 0.0F, config.coyote_time_seconds);
    }

    // Prime pre-landing jump buffer on rising Space edge; otherwise count down remaining window.
    if (jump_pressed) {
        player.jump_buffer_timer_seconds = config.jump_buffer_seconds;
    } else {
        player.jump_buffer_timer_seconds = clamp_float(
            player.jump_buffer_timer_seconds - dt_seconds,
            0.0F,
            config.jump_buffer_seconds);
    }

    // Trigger jump immediately when both buffered jump intent and grounded/coyote eligibility hold.
    if ((player.jump_buffer_timer_seconds > 0.0F) && (player.coyote_timer_seconds > 0.0F)) {
        player.velocity.y = config.jump_speed_mps;
        player.grounded = false;
        player.coyote_timer_seconds = 0.0F;
        player.jump_buffer_timer_seconds = 0.0F;
    }
}

/**
 * @brief Sweeps and resolves horizontal X movement against static blocks and outer arena bounds.
 *
 * @param player Mutable player state updated along X.
 * @param dt_seconds Validated step duration in seconds.
 * @param arena Static arena extents and blocks.
 * @param config MovementConfig supplying player collider dimensions.
 */
void sweep_axis_x(
    Player3DState& player,
    const float dt_seconds,
    const ArenaGeometry3D& arena,
    const MovementConfig& config) noexcept {
    const float delta_x{player.velocity.x * dt_seconds};
    player.position.x += delta_x;

    // Resolve penetrations against every active static block along the X axis.
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const Aabb3D player_box{compute_player_aabb(player.position, config)};
        if (!aabb_strictly_overlaps(player_box, block_it->bounds)) {
            continue;
        }
        // Push back flush against the struck face according to travel direction.
        if (delta_x > 0.0F) {
            player.position.x = block_it->bounds.min.x - config.player_half_width;
            player.velocity.x = 0.0F;
        } else if (delta_x < 0.0F) {
            player.position.x = block_it->bounds.max.x + config.player_half_width;
            player.velocity.x = 0.0F;
        }
    }

    // Clamp player within the arena's outer X perimeter and stop outward velocity on contact.
    const float min_x{-arena.half_extent_x + config.player_half_width};
    const float max_x{arena.half_extent_x - config.player_half_width};
    const float clamped_x{clamp_float(player.position.x, min_x, max_x)};
    if (clamped_x != player.position.x) {
        player.position.x = clamped_x;
        player.velocity.x = 0.0F;
    }
}

/**
 * @brief Sweeps and resolves horizontal Z movement against static blocks and outer arena bounds.
 *
 * @param player Mutable player state updated along Z.
 * @param dt_seconds Validated step duration in seconds.
 * @param arena Static arena extents and blocks.
 * @param config MovementConfig supplying player collider dimensions.
 */
void sweep_axis_z(
    Player3DState& player,
    const float dt_seconds,
    const ArenaGeometry3D& arena,
    const MovementConfig& config) noexcept {
    const float delta_z{player.velocity.z * dt_seconds};
    player.position.z += delta_z;

    // Resolve penetrations against every active static block along the Z axis.
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const Aabb3D player_box{compute_player_aabb(player.position, config)};
        if (!aabb_strictly_overlaps(player_box, block_it->bounds)) {
            continue;
        }
        // Push back flush against the struck Z face according to travel direction.
        if (delta_z > 0.0F) {
            player.position.z = block_it->bounds.min.z - config.player_half_width;
            player.velocity.z = 0.0F;
        } else if (delta_z < 0.0F) {
            player.position.z = block_it->bounds.max.z + config.player_half_width;
            player.velocity.z = 0.0F;
        }
    }

    // Clamp player within the arena's outer Z perimeter and stop outward velocity on contact.
    const float min_z{-arena.half_extent_z + config.player_half_width};
    const float max_z{arena.half_extent_z - config.player_half_width};
    const float clamped_z{clamp_float(player.position.z, min_z, max_z)};
    if (clamped_z != player.position.z) {
        player.position.z = clamped_z;
        player.velocity.z = 0.0F;
    }
}

/**
 * @brief Sweeps and resolves vertical Y movement against static block tops/undersides and ground_y.
 *
 * @param player Mutable player state updated along Y and grounded status.
 * @param dt_seconds Validated step duration in seconds.
 * @param arena Static arena floor elevation and obstacle blocks.
 * @param config MovementConfig supplying player_height.
 */
void sweep_axis_y(
    Player3DState& player,
    const float dt_seconds,
    const ArenaGeometry3D& arena,
    const MovementConfig& config) noexcept {
    const float delta_y{player.velocity.y * dt_seconds};
    player.position.y += delta_y;
    player.grounded = false;

    // Resolve vertical block landings (delta_y <= 0) and ceiling head-bumps (delta_y > 0).
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const Aabb3D player_box{compute_player_aabb(player.position, config)};
        if (!aabb_strictly_overlaps(player_box, block_it->bounds)) {
            continue;
        }
        if (delta_y <= 0.0F) {
            player.position.y = block_it->bounds.max.y;
            player.velocity.y = 0.0F;
            player.grounded = true;
        } else {
            player.position.y = block_it->bounds.min.y - config.player_height;
            player.velocity.y = 0.0F;
        }
    }

    // Clamp player cleanly onto the flat arena ground plane when descending to or below ground_y.
    if (player.position.y <= arena.ground_y) {
        player.position.y = arena.ground_y;
        if (player.velocity.y < 0.0F) {
            player.velocity.y = 0.0F;
        }
        player.grounded = true;
    }
}

}  // namespace

/**
 * @brief Builds the deterministic modular 60 m x 60 m graybox test arena.
 *
 * @return Populated ArenaGeometry3D with stepped platforms, terrace, pillars, walls, and arch.
 */
ArenaGeometry3D build_default_graybox_arena() noexcept {
    ArenaGeometry3D arena{};

    // Color palette differentiating jumpable steps, terrace, tall pillars, cover walls, and arch.
    constexpr ColorRgba kStepColor{182U, 152U, 108U, 255U};
    constexpr ColorRgba kTerraceColor{156U, 134U, 110U, 255U};
    constexpr ColorRgba kPillarColor{116U, 128U, 148U, 255U};
    constexpr ColorRgba kWallColor{136U, 144U, 158U, 255U};
    constexpr ColorRgba kArchColor{104U, 122U, 142U, 255U};

    // Stepped jump platforms (0.8 m, 1.6 m, 2.4 m terrace, and 3.6 m high jump pad) in NE quadrant.
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{4.0F, 0.0F, -10.0F}, Vec3f{7.0F, 0.8F, -7.0F}}, kStepColor});
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{7.0F, 0.0F, -10.0F}, Vec3f{10.0F, 1.6F, -7.0F}}, kStepColor});
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{10.0F, 0.0F, -12.0F}, Vec3f{18.0F, 2.4F, -5.0F}}, kTerraceColor});
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{14.0F, 0.0F, -18.0F}, Vec3f{18.0F, 3.6F, -14.0F}}, kStepColor});

    // Four tall sightline and camera-occlusion pillars framing the central 20 m courtyard.
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{-10.0F, 0.0F, -10.0F}, Vec3f{-8.0F, 6.0F, -8.0F}}, kPillarColor});
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{8.0F, 0.0F, -18.0F}, Vec3f{10.0F, 6.0F, -16.0F}}, kPillarColor});
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{-10.0F, 0.0F, 8.0F}, Vec3f{-8.0F, 5.5F, 10.0F}}, kPillarColor});
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{8.0F, 0.0F, 8.0F}, Vec3f{10.0F, 5.5F, 10.0F}}, kPillarColor});

    // West cover wall (tests diagonal wall-sliding) and south low jump block behind spawn.
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{-16.0F, 0.0F, -4.0F}, Vec3f{-14.5F, 2.2F, 4.0F}}, kWallColor});
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{-3.0F, 0.0F, 12.0F}, Vec3f{3.0F, 1.0F, 14.0F}}, kStepColor});

    // North archway (3.2 m clearance lintel tests running underneath and jumping into a ceiling).
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{-4.0F, 0.0F, -18.0F}, Vec3f{-2.5F, 4.5F, -16.5F}}, kArchColor});
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{2.5F, 0.0F, -18.0F}, Vec3f{4.0F, 4.5F, -16.5F}}, kArchColor});
    append_block(arena, StaticBlock3D{Aabb3D{Vec3f{-4.0F, 3.2F, -18.0F}, Vec3f{4.0F, 4.5F, -16.5F}}, kArchColor});

    return arena;
}

/**
 * @brief Computes the player's axis-aligned 3D bounding box from feet position and MovementConfig.
 *
 * @param feet_position Player feet center on XZ and bottom elevation on Y.
 * @param config MovementConfig supplying player_half_width and player_height.
 * @return World-space Aabb3D enclosing the player body.
 */
Aabb3D compute_player_aabb(const Vec3f& feet_position, const MovementConfig& config) noexcept {
    return Aabb3D{
        Vec3f{
            feet_position.x - config.player_half_width,
            feet_position.y,
            feet_position.z - config.player_half_width},
        Vec3f{
            feet_position.x + config.player_half_width,
            feet_position.y + config.player_height,
            feet_position.z + config.player_half_width}};
}

/**
 * @brief Validates that all numeric fields in MovementConfig are finite and physically valid.
 *
 * @param config Movement tuning parameters to validate.
 * @return ErrorCode::Ok if all speeds, accelerations, timers, and dimensions are valid;
 *         ErrorCode::InvalidArgument otherwise.
 */
ErrorCode validate_movement_config(const MovementConfig& config) noexcept {
    // Require all tuning quantities to be finite numbers before checking sign/range bounds.
    const bool all_finite{
        std::isfinite(config.run_speed_mps) && std::isfinite(config.sprint_multiplier) &&
        std::isfinite(config.jump_speed_mps) && std::isfinite(config.gravity_mps2) &&
        std::isfinite(config.ground_accel_mps2) && std::isfinite(config.air_accel_mps2) &&
        std::isfinite(config.turn_speed_rad_per_sec) &&
        std::isfinite(config.coyote_time_seconds) &&
        std::isfinite(config.jump_buffer_seconds) && std::isfinite(config.player_half_width) &&
        std::isfinite(config.player_height)};
    if (!all_finite) {
        return ErrorCode::InvalidArgument;
    }

    // Require positive speeds, accelerations, gravity, dimensions, multiplier >= 1, and timers >= 0.
    const bool valid_ranges{
        (config.run_speed_mps > 0.0F) && (config.sprint_multiplier >= 1.0F) &&
        (config.jump_speed_mps > 0.0F) && (config.gravity_mps2 > 0.0F) &&
        (config.ground_accel_mps2 > 0.0F) && (config.air_accel_mps2 >= 0.0F) &&
        (config.turn_speed_rad_per_sec > 0.0F) && (config.coyote_time_seconds >= 0.0F) &&
        (config.jump_buffer_seconds >= 0.0F) && (config.player_half_width > 0.0F) &&
        (config.player_height > 0.0F)};
    if (!valid_ranges) {
        return ErrorCode::InvalidArgument;
    }

    return ErrorCode::Ok;
}

/**
 * @brief Validates that all fields in MovementModifier are finite and within allowed bounds.
 *
 * @param modifier Per-tick combat movement modifier to validate.
 * @return ErrorCode::Ok if speed_multiplier is finite in [0.0F, kMaxMovementSpeedMultiplier]
 *         and dash_velocity_xz components are finite; ErrorCode::InvalidArgument otherwise.
 */
ErrorCode validate_movement_modifier(const MovementModifier& modifier) noexcept {
    // Reject non-finite multiplier or dash velocity components before stepping kinematics.
    const bool all_finite{
        std::isfinite(modifier.speed_multiplier) && std::isfinite(modifier.dash_velocity_xz.x) &&
        std::isfinite(modifier.dash_velocity_xz.y) && std::isfinite(modifier.dash_velocity_xz.z)};
    if (!all_finite) {
        return ErrorCode::InvalidArgument;
    }

    // Enforce speed_multiplier in [0.0F, kMaxMovementSpeedMultiplier] (0 = rooted, 1 = normal).
    if ((modifier.speed_multiplier < 0.0F) ||
        (modifier.speed_multiplier > kMaxMovementSpeedMultiplier)) {
        return ErrorCode::InvalidArgument;
    }

    return ErrorCode::Ok;
}

/**
 * @brief Advances player 3D movement, facing, sprint, jump physics, and AABB collisions by one tick.
 *
 * @param player Mutable player kinematic state updated in place.
 * @param input Validated fixed-size player input snapshot for this tick.
 * @param camera_yaw_radians Active camera horizontal yaw in radians (0.0F looks toward -Z).
 * @param arena Read-only static arena bounds and obstacle AABBs.
 * @param config Read-only movement and jump tuning parameters.
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid input/config/arena.
 */
ErrorCode step_player_movement_3d(
    Player3DState& player,
    const InputFrame& input,
    const float camera_yaw_radians,
    const ArenaGeometry3D& arena,
    const MovementConfig& config) noexcept {
    // Delegate to the 6-argument overload using default unmodified combat movement rules.
    return step_player_movement_3d(
        player,
        input,
        camera_yaw_radians,
        arena,
        config,
        MovementModifier{});
}

/**
 * @brief Advances player 3D movement, facing, sprint, jump physics, and collisions with combat overrides.
 *
 * @param player Mutable player kinematic state updated in place.
 * @param input Validated fixed-size player input snapshot for this tick.
 * @param camera_yaw_radians Active camera horizontal yaw in radians (0.0F looks toward -Z).
 * @param arena Read-only static arena bounds and obstacle AABBs.
 * @param config Read-only movement and jump tuning parameters.
 * @param modifier Read-only per-tick combat speed, facing, sprint, and dash overrides.
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid arguments/state.
 */
ErrorCode step_player_movement_3d(
    Player3DState& player,
    const InputFrame& input,
    const float camera_yaw_radians,
    const ArenaGeometry3D& arena,
    const MovementConfig& config,
    const MovementModifier& modifier) noexcept {
    // Reject invalid inputs, non-finite camera yaw, invalid config/modifier, or corrupt arenas.
    if ((validate_input_frame(input) != ErrorCode::Ok) || (!std::isfinite(camera_yaw_radians)) ||
        (validate_movement_config(config) != ErrorCode::Ok) ||
        (validate_movement_modifier(modifier) != ErrorCode::Ok) || (!is_valid_arena(arena, config))) {
        return ErrorCode::InvalidArgument;
    }

    // Reject non-finite incoming player state to keep integration strictly deterministic.
    if ((!std::isfinite(player.position.x)) || (!std::isfinite(player.position.y)) ||
        (!std::isfinite(player.position.z)) || (!std::isfinite(player.velocity.x)) ||
        (!std::isfinite(player.velocity.y)) || (!std::isfinite(player.velocity.z)) ||
        (!std::isfinite(player.facing_yaw_radians))) {
        return ErrorCode::InvalidArgument;
    }

    // Step 1: Resolve camera-relative intent, horizontal velocity with combat overrides, and facing.
    const HorizontalIntent intent{compute_horizontal_intent(input, camera_yaw_radians)};
    integrate_horizontal_velocity(
        player,
        intent,
        input.sprint_held,
        input.dt_seconds,
        config,
        modifier);
    update_facing_yaw(player, intent, input, camera_yaw_radians, config, modifier);

    // Step 2: Update coyote/jump-buffer windows, apply jump impulse, and integrate gravity.
    update_jump_state(player, input.jump_pressed, input.dt_seconds, config);
    player.velocity.y -= config.gravity_mps2 * input.dt_seconds;

    // Step 3: Resolve separated-axis sweeps (X, then Z for wall-sliding, then Y for landings).
    sweep_axis_x(player, input.dt_seconds, arena, config);
    sweep_axis_z(player, input.dt_seconds, arena, config);
    sweep_axis_y(player, input.dt_seconds, arena, config);

    return ErrorCode::Ok;
}

}  // namespace game_core
