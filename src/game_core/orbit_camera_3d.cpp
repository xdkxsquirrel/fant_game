#include "orbit_camera_3d.hpp"

#include <cmath>
#include <cstddef>
#include <iterator>

namespace game_core {

namespace {

// 0.5 m hard minimum arm length prevents eye == target degeneracy if a block abuts the pivot.
constexpr float kMinSafeArmDistanceMeters{0.5F};

// 1.50 rad (~86 deg) caps maximum configured pitch magnitude safely short of +/-pi/2 gimbal lock.
constexpr float kMaxAllowedPitchMagnitude{1.50F};

// 1.0e-5F epsilon identifies downward-pointing camera arms before intersecting the ground plane.
constexpr float kDownwardRayEpsilon{1.0e-5F};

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
 * @brief Validates incoming OrbitCameraState and ArenaGeometry3D fields before raycasting.
 *
 * @param camera Persistent orbit camera state to inspect.
 * @param arena Static arena geometry to inspect.
 * @return true if all state scalars are finite and arena block_count is within capacity.
 */
[[nodiscard]] bool is_valid_camera_and_arena(
    const OrbitCameraState& camera,
    const ArenaGeometry3D& arena) noexcept {
    // Reject non-finite camera state fields before updating angles or distances.
    if ((!std::isfinite(camera.yaw_radians)) || (!std::isfinite(camera.pitch_radians)) ||
        (!std::isfinite(camera.target_distance_meters)) ||
        (!std::isfinite(camera.current_distance_meters))) {
        return false;
    }

    // Reject non-finite floor elevation or out-of-range static block count.
    if ((!std::isfinite(arena.ground_y)) || (arena.block_count > ArenaGeometry3D::kMaxBlocks)) {
        return false;
    }

    return true;
}

/**
 * @brief Computes the unit spring-arm direction pointing from the character pivot toward the eye.
 *
 * At yaw = 0, pitch = 0, arm points along +Z (behind a character facing -Z); positive pitch
 * elevates the camera arm toward +Y so the camera looks downward at the character.
 *
 * @param camera Orbit camera state supplying yaw_radians and pitch_radians.
 * @return Normalized unit direction vector from pivot to desired camera eye.
 */
[[nodiscard]] Vec3f compute_arm_direction(const OrbitCameraState& camera) noexcept {
    const float cos_pitch{std::cos(camera.pitch_radians)};
    const float sin_pitch{std::sin(camera.pitch_radians)};
    const float sin_yaw{std::sin(camera.yaw_radians)};
    const float cos_yaw{std::cos(camera.yaw_radians)};
    return Vec3f{sin_yaw * cos_pitch, sin_pitch, cos_yaw * cos_pitch};
}

/**
 * @brief Computes the occlusion-clamped spring-arm distance against arena blocks and floor plane.
 *
 * @param arm_ray Unit ray originating at the character pivot pointing toward desired camera eye.
 * @param target_distance Desired unobstructed spring-arm distance in meters.
 * @param arena Read-only arena static blocks and floor elevation.
 * @param config CameraConfig supplying collision_margin_meters and min_eye_height_above_ground.
 * @return Safe arm distance in [min(kMinSafeArmDistanceMeters, target_distance), target_distance].
 */
[[nodiscard]] float resolve_spring_arm_distance(
    const Ray3D& arm_ray,
    const float target_distance,
    const ArenaGeometry3D& arena,
    const CameraConfig& config) noexcept {
    float safe_distance{target_distance};

    // Test every active static block in the arena and pull camera in front of the nearest hit.
    for (std::size_t i{0U}; i < arena.block_count; ++i) {
        const auto block_it{std::next(arena.blocks.cbegin(), static_cast<std::ptrdiff_t>(i))};
        const auto hit_t{ray_intersects_aabb(arm_ray, block_it->bounds, target_distance)};
        if (!hit_t.has_value()) {
            continue;
        }
        const float pulled_distance{*hit_t - config.collision_margin_meters};
        if (pulled_distance < safe_distance) {
            safe_distance = pulled_distance;
        }
    }

    // Intersect the downward camera arm with the horizontal ground clearance plane.
    const float floor_clearance_y{arena.ground_y + config.min_eye_height_above_ground};
    if ((arm_ray.direction.y < -kDownwardRayEpsilon) && (arm_ray.origin.y > floor_clearance_y)) {
        const float floor_t{(floor_clearance_y - arm_ray.origin.y) / arm_ray.direction.y};
        if ((floor_t >= 0.0F) && (floor_t < safe_distance)) {
            safe_distance = floor_t;
        }
    }

    // Clamp cleanly above kMinSafeArmDistanceMeters so eye never collapses onto pivot.
    const float lower_bound{
        (target_distance < kMinSafeArmDistanceMeters) ? target_distance : kMinSafeArmDistanceMeters};
    return clamp_float(safe_distance, lower_bound, target_distance);
}

}  // namespace

/**
 * @brief Validates that all CameraConfig limits, angles, and projection bounds are valid.
 *
 * @param config Camera tuning configuration to validate.
 * @return ErrorCode::Ok if all parameters are finite and strictly within valid bounds;
 *         ErrorCode::InvalidArgument otherwise.
 */
ErrorCode validate_camera_config(const CameraConfig& config) noexcept {
    // Require every scalar tuning field to be finite before testing ordering constraints.
    const bool all_finite{
        std::isfinite(config.pivot_height_meters) &&
        std::isfinite(config.default_distance_meters) &&
        std::isfinite(config.min_distance_meters) &&
        std::isfinite(config.max_distance_meters) && std::isfinite(config.zoom_step_meters) &&
        std::isfinite(config.min_pitch_radians) && std::isfinite(config.max_pitch_radians) &&
        std::isfinite(config.mouse_sensitivity_rad_per_px) &&
        std::isfinite(config.collision_margin_meters) &&
        std::isfinite(config.min_eye_height_above_ground) &&
        std::isfinite(config.fov_y_radians) && std::isfinite(config.near_z) &&
        std::isfinite(config.far_z)};
    if (!all_finite) {
        return ErrorCode::InvalidArgument;
    }

    // Enforce positive distances/steps/clip planes and non-singular pitch/FOV ranges.
    const bool valid_ranges{
        (config.pivot_height_meters >= 0.0F) &&
        (config.min_distance_meters >= kMinSafeArmDistanceMeters) &&
        (config.default_distance_meters >= config.min_distance_meters) &&
        (config.max_distance_meters >= config.default_distance_meters) &&
        (config.zoom_step_meters > 0.0F) &&
        (config.min_pitch_radians >= -kMaxAllowedPitchMagnitude) &&
        (config.max_pitch_radians <= kMaxAllowedPitchMagnitude) &&
        (config.min_pitch_radians <= config.max_pitch_radians) &&
        (config.mouse_sensitivity_rad_per_px > 0.0F) &&
        (config.collision_margin_meters >= 0.0F) &&
        (config.min_eye_height_above_ground >= 0.0F) && (config.fov_y_radians > 0.0F) &&
        (config.fov_y_radians < kPi) && (config.near_z > 0.0F) && (config.far_z > config.near_z)};
    if (!valid_ranges) {
        return ErrorCode::InvalidArgument;
    }

    return ErrorCode::Ok;
}

/**
 * @brief Steps the Hybrid MMO orbit camera, applies zoom & raycast occlusion, and emits CameraState3D.
 *
 * @param camera Mutable persistent orbit camera state updated in place.
 * @param input Validated fixed-size player input snapshot for this tick.
 * @param player_feet_position World-space player feet coordinates in meters.
 * @param arena Read-only static arena blocks and floor elevation for spring-arm occlusion.
 * @param config Read-only camera tuning limits and projection parameters.
 * @param out_camera_state Output CameraState3D populated for rendering when ErrorCode::Ok returns.
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid inputs/config/state.
 */
ErrorCode update_orbit_camera_3d(
    OrbitCameraState& camera,
    const InputFrame& input,
    const Vec3f& player_feet_position,
    const ArenaGeometry3D& arena,
    const CameraConfig& config,
    CameraState3D& out_camera_state) noexcept {
    // Reject invalid input, non-finite position, invalid config, or invalid camera/arena state.
    if ((validate_input_frame(input) != ErrorCode::Ok) || (!is_finite_vec3(player_feet_position)) ||
        (validate_camera_config(config) != ErrorCode::Ok) ||
        (!is_valid_camera_and_arena(camera, arena))) {
        return ErrorCode::InvalidArgument;
    }

    // Apply mouse orbit while dragging LMB/RMB or while free mouse-look crosshair mode is active.
    if (input.mouse_left_held || input.mouse_right_held || input.crosshair_cam_active) {
        const float delta_yaw{input.look_delta_x * config.mouse_sensitivity_rad_per_px};
        const float delta_pitch{input.look_delta_y * config.mouse_sensitivity_rad_per_px};
        camera.yaw_radians = wrap_angle_radians(camera.yaw_radians - delta_yaw);
        camera.pitch_radians = clamp_float(
            camera.pitch_radians + delta_pitch,
            config.min_pitch_radians,
            config.max_pitch_radians);
    } else {
        camera.yaw_radians = wrap_angle_radians(camera.yaw_radians);
        camera.pitch_radians =
            clamp_float(camera.pitch_radians, config.min_pitch_radians, config.max_pitch_radians);
    }

    // Apply scroll-wheel zoom (positive zoom_delta pulls closer; negative pushes farther).
    camera.target_distance_meters = clamp_float(
        camera.target_distance_meters - (input.zoom_delta * config.zoom_step_meters),
        config.min_distance_meters,
        config.max_distance_meters);

    // Build pivot and spring-arm ray, then pull distance forward in front of blocks and floor.
    const Vec3f pivot{
        player_feet_position.x,
        player_feet_position.y + config.pivot_height_meters,
        player_feet_position.z};
    const Vec3f arm_dir{compute_arm_direction(camera)};
    camera.current_distance_meters = resolve_spring_arm_distance(
        Ray3D{pivot, arm_dir},
        camera.target_distance_meters,
        arena,
        config);

    // Place camera eye along the resolved spring arm and enforce final ground clearance.
    Vec3f eye{vec3_add(pivot, vec3_scale(arm_dir, camera.current_distance_meters))};
    const float floor_clearance_y{arena.ground_y + config.min_eye_height_above_ground};
    if (eye.y < floor_clearance_y) {
        eye.y = floor_clearance_y;
    }

    // Populate output CameraState3D with live viewport aspect ratio and validate invariants.
    out_camera_state.eye = eye;
    out_camera_state.target = pivot;
    out_camera_state.up = Vec3f{0.0F, 1.0F, 0.0F};
    out_camera_state.fov_y_radians = config.fov_y_radians;
    out_camera_state.aspect_ratio =
        static_cast<float>(input.viewport_width) / static_cast<float>(input.viewport_height);
    out_camera_state.near_z = config.near_z;
    out_camera_state.far_z = config.far_z;
    return validate_camera_state_3d(out_camera_state);
}

}  // namespace game_core
