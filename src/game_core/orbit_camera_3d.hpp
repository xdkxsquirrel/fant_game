#ifndef FANT_GAME_GAME_CORE_ORBIT_CAMERA_3D_HPP
#define FANT_GAME_GAME_CORE_ORBIT_CAMERA_3D_HPP

#include "arena_physics_3d.hpp"
#include "input_frame.hpp"
#include "math_3d.hpp"
#include "render_scene_3d.hpp"
#include "types.hpp"

namespace game_core {

/**
 * @brief Centralized tuning parameters for the Classic Hybrid MMO third-person orbit camera.
 *
 * Keeps zoom limits, pitch bounds, sensitivity, spring-arm clearance, and projection settings
 * in a single MISRA-clean value struct for rapid playtest iteration.
 */
struct CameraConfig {
    // 1.45 m places the orbit pivot near upper chest/neck height on a 1.80 m tall character.
    float pivot_height_meters{1.45F};
    // 7.5 m provides a balanced default MMO view showing both character footing and nearby space.
    float default_distance_meters{7.5F};
    // 3.0 m minimum zoom prevents the camera from clipping inside the player proxy up close.
    float min_distance_meters{3.0F};
    // 16.0 m maximum zoom gives a wide MMO tactical overview across the 60 m arena.
    float max_distance_meters{16.0F};
    // 1.25 m per scroll tick steps smoothly from min (3 m) to max (16 m) in ~10 mouse wheel clicks.
    float zoom_step_meters{1.25F};
    // -1.22 rad (~ -70 deg) lets the player look upward without hitting gimbal singularity at -90 deg.
    float min_pitch_radians{-1.22F};
    // +1.22 rad (~ +70 deg) gives a steep top-down view without hitting gimbal singularity at +90 deg.
    float max_pitch_radians{1.22F};
    // 0.0045 rad/px turns roughly 180 deg across ~700 px of mouse drag for responsive orbiting.
    float mouse_sensitivity_rad_per_px{0.0045F};
    // 0.25 m pull-in clearance keeps the near clip plane (0.1 m) safely outside struck walls/pillars.
    float collision_margin_meters{0.25F};
    // 0.25 m minimum height above arena.ground_y keeps the camera eye cleanly above the floor plane.
    float min_eye_height_above_ground{0.25F};
    // 60 deg vertical FOV matches standard third-person 3D MMO camera framing.
    float fov_y_radians{60.0F * kDegToRad};
    // 0.1 m near clip balances close-up visibility against D32_FLOAT depth precision.
    float near_z{0.1F};
    // 250.0 m far clip covers the full 60 m x 60 m arena plus horizon sightlines.
    float far_z{250.0F};
};

/**
 * @brief Persistent spherical orbit state for the Classic Hybrid MMO third-person camera.
 */
struct OrbitCameraState {
    float yaw_radians{0.0F};               ///< Horizontal look yaw (0.0F looks -Z, eye behind +Z).
    // 0.35 rad (~20 deg) angles the camera gently downward behind the character on startup.
    float pitch_radians{0.35F};            ///< Vertical elevation pitch in [min_pitch, max_pitch].
    // 7.5 m default matches CameraConfig::default_distance_meters.
    float target_distance_meters{7.5F};    ///< Player-selected scroll zoom distance in meters.
    float current_distance_meters{7.5F};   ///< Effective spring-arm distance after occlusion pull-in.
};

/**
 * @brief Validates that all CameraConfig limits, angles, and projection bounds are valid.
 *
 * @param config Camera tuning configuration to validate.
 * @return ErrorCode::Ok if all parameters are finite and strictly within valid bounds;
 *         ErrorCode::InvalidArgument otherwise.
 */
[[nodiscard]] ErrorCode validate_camera_config(const CameraConfig& config) noexcept;

/**
 * @brief Steps the Hybrid MMO orbit camera, applies zoom & raycast occlusion, and emits CameraState3D.
 *
 * Orbits yaw/pitch while LMB or RMB is held or while crosshair mouse-look mode is toggled on
 * (free cursor never rotates the camera otherwise), applies scroll-wheel zoom clamped to
 * [min_distance, max_distance], and casts a deterministic spring-arm ray from the character
 * pivot against arena blocks and the ground clearance plane.
 *
 * @param camera Mutable persistent orbit camera state updated in place.
 * @param input Validated fixed-size player input snapshot for this tick.
 * @param player_feet_position World-space player feet coordinates in meters.
 * @param arena Read-only static arena blocks and floor elevation for spring-arm occlusion.
 * @param config Read-only camera tuning limits and projection parameters.
 * @param out_camera_state Output CameraState3D populated for rendering when ErrorCode::Ok returns.
 * @return ErrorCode::Ok on success, or ErrorCode::InvalidArgument on invalid inputs/config/state.
 */
[[nodiscard]] ErrorCode update_orbit_camera_3d(
    OrbitCameraState& camera,
    const InputFrame& input,
    const Vec3f& player_feet_position,
    const ArenaGeometry3D& arena,
    const CameraConfig& config,
    CameraState3D& out_camera_state) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_ORBIT_CAMERA_3D_HPP
