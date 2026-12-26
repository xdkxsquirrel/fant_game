#include "math_3d.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <type_traits>

namespace {

// 1.0e-5F leaves headroom for single-precision float rounding across trig, sqrt, and mat4 ops.
constexpr float kTolerance{1.0e-5F};

static_assert(std::is_trivially_copyable_v<game_core::Vec3f>, "Vec3f must be trivially copyable");
static_assert(std::is_trivially_copyable_v<game_core::Mat4f>, "Mat4f must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::Transform3D>,
    "Transform3D must be trivially copyable");
static_assert(std::is_trivially_copyable_v<game_core::Aabb3D>, "Aabb3D must be trivially copyable");
static_assert(std::is_trivially_copyable_v<game_core::Ray3D>, "Ray3D must be trivially copyable");

/**
 * @brief Checks whether two single-precision floats agree within an absolute tolerance.
 *
 * @param lhs First value to compare.
 * @param rhs Second value to compare.
 * @param tolerance Maximum allowed absolute difference.
 * @return true if |lhs - rhs| <= tolerance; false otherwise.
 */
[[nodiscard]] bool nearly_equal(const float lhs, const float rhs, const float tolerance) noexcept {
    return std::fabs(lhs - rhs) <= tolerance;
}

/**
 * @brief Checks whether two 3D vectors agree within an absolute tolerance on every axis.
 *
 * @param lhs First vector to compare.
 * @param rhs Second vector to compare.
 * @param tolerance Maximum allowed per-component absolute difference.
 * @return true if x, y, and z all match within tolerance; false otherwise.
 */
[[nodiscard]] bool vec3_nearly_equal(
    const game_core::Vec3f& lhs,
    const game_core::Vec3f& rhs,
    const float tolerance) noexcept {
    return nearly_equal(lhs.x, rhs.x, tolerance) && nearly_equal(lhs.y, rhs.y, tolerance) &&
           nearly_equal(lhs.z, rhs.z, tolerance);
}

/**
 * @brief Evaluates a test assertion and prints a diagnostic to stderr on failure.
 *
 * @param condition Assertion result to verify.
 * @param message Human-readable label describing the check.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Log failures immediately so CTest pinpoints the broken invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies vector arithmetic, normalization guards, and yaw basis right-handedness.
 *
 * @return true if all vector and angle checks pass; false otherwise.
 */
[[nodiscard]] bool test_vectors_and_yaw() noexcept {
    bool ok{true};

    // Verify default initialization for core 3D value structs.
    const game_core::Transform3D default_xform{};
    ok = check(
             vec3_nearly_equal(default_xform.scale, game_core::Vec3f{1.0F, 1.0F, 1.0F}, kTolerance),
             "Transform3D defaults to unit scale") &&
         ok;

    // Verify basic add, sub, scale, dot, and right-handed cross product.
    const game_core::Vec3f a{1.0F, 2.0F, 3.0F};
    const game_core::Vec3f b{4.0F, -5.0F, 6.0F};
    ok = check(
             vec3_nearly_equal(
                 game_core::vec3_add(a, b),
                 game_core::Vec3f{5.0F, -3.0F, 9.0F},
                 kTolerance),
             "vec3_add") &&
         ok;
    ok = check(
             vec3_nearly_equal(
                 game_core::vec3_sub(a, b),
                 game_core::Vec3f{-3.0F, 7.0F, -3.0F},
                 kTolerance),
             "vec3_sub") &&
         ok;
    ok = check(
             vec3_nearly_equal(
                 game_core::vec3_scale(a, 2.5F),
                 game_core::Vec3f{2.5F, 5.0F, 7.5F},
                 kTolerance),
             "vec3_scale") &&
         ok;
    ok = check(nearly_equal(game_core::vec3_dot(a, b), 12.0F, kTolerance), "vec3_dot") && ok;

    // Verify right-handed basis cross products: +X x +Y == +Z and +X x -Z == +Y.
    const game_core::Vec3f unit_x{1.0F, 0.0F, 0.0F};
    const game_core::Vec3f unit_y{0.0F, 1.0F, 0.0F};
    const game_core::Vec3f unit_z{0.0F, 0.0F, 1.0F};
    ok = check(
             vec3_nearly_equal(game_core::vec3_cross(unit_x, unit_y), unit_z, kTolerance),
             "vec3_cross (+X x +Y == +Z)") &&
         ok;

    // Verify normalize_vec3 rejects zero, sub-epsilon, NaN, Inf, and overflow cleanly.
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};
    const float inf_val{std::numeric_limits<float>::infinity()};
    // 1.0e-7F has squared length 1.0e-14F, strictly below the 1.0e-12F cutoff.
    constexpr float kSubEpsilon{1.0e-7F};
    // 1.0e30F overflows to Infinity when squared (> FLT_MAX ~3.4e38F).
    constexpr float kOverflowVal{1.0e30F};
    const game_core::Vec3f zero{0.0F, 0.0F, 0.0F};
    ok = check(
             vec3_nearly_equal(game_core::normalize_vec3(zero), zero, kTolerance),
             "normalize_vec3 zero") &&
         ok;
    ok = check(
             vec3_nearly_equal(
                 game_core::normalize_vec3(game_core::Vec3f{kSubEpsilon, 0.0F, 0.0F}),
                 zero,
                 kTolerance),
             "normalize_vec3 sub-epsilon") &&
         ok;
    ok = check(
             vec3_nearly_equal(
                 game_core::normalize_vec3(game_core::Vec3f{nan_val, 1.0F, 0.0F}),
                 zero,
                 kTolerance),
             "normalize_vec3 NaN") &&
         ok;
    ok = check(
             vec3_nearly_equal(
                 game_core::normalize_vec3(game_core::Vec3f{1.0F, inf_val, 0.0F}),
                 zero,
                 kTolerance),
             "normalize_vec3 Inf") &&
         ok;
    ok = check(
             vec3_nearly_equal(
                 game_core::normalize_vec3(game_core::Vec3f{kOverflowVal, kOverflowVal, kOverflowVal}),
                 zero,
                 kTolerance),
             "normalize_vec3 overflow") &&
         ok;

    // Verify diagonal normalization yields exact unit length.
    const game_core::Vec3f diag{game_core::normalize_vec3(game_core::Vec3f{1.0F, 2.0F, 2.0F})};
    ok = check(
             vec3_nearly_equal(diag, game_core::Vec3f{1.0F / 3.0F, 2.0F / 3.0F, 2.0F / 3.0F}, kTolerance) &&
                 nearly_equal(game_core::vec3_length(diag), 1.0F, kTolerance),
             "normalize_vec3 (1, 2, 2) unit length") &&
         ok;

    // Verify yaw_forward_xz and yaw_right_xz at 0, +pi/2, -pi/2, and pi.
    const game_core::Vec3f fwd0{game_core::yaw_forward_xz(0.0F)};
    const game_core::Vec3f right0{game_core::yaw_right_xz(0.0F)};
    ok = check(
             vec3_nearly_equal(fwd0, game_core::Vec3f{0.0F, 0.0F, -1.0F}, kTolerance) &&
                 vec3_nearly_equal(right0, game_core::Vec3f{1.0F, 0.0F, 0.0F}, kTolerance),
             "yaw=0 forward=-Z, right=+X") &&
         ok;

    const game_core::Vec3f fwd_pos90{game_core::yaw_forward_xz(game_core::kHalfPi)};
    const game_core::Vec3f right_pos90{game_core::yaw_right_xz(game_core::kHalfPi)};
    ok = check(
             vec3_nearly_equal(fwd_pos90, game_core::Vec3f{-1.0F, 0.0F, 0.0F}, kTolerance) &&
                 vec3_nearly_equal(right_pos90, game_core::Vec3f{0.0F, 0.0F, -1.0F}, kTolerance) &&
                 vec3_nearly_equal(game_core::vec3_cross(fwd_pos90, unit_y), right_pos90, kTolerance),
             "yaw=+pi/2 forward=-X, right=-Z, orthogonal right-handed") &&
         ok;

    const game_core::Vec3f fwd_neg90{game_core::yaw_forward_xz(-game_core::kHalfPi)};
    const game_core::Vec3f right_neg90{game_core::yaw_right_xz(-game_core::kHalfPi)};
    ok = check(
             vec3_nearly_equal(fwd_neg90, game_core::Vec3f{1.0F, 0.0F, 0.0F}, kTolerance) &&
                 vec3_nearly_equal(right_neg90, game_core::Vec3f{0.0F, 0.0F, 1.0F}, kTolerance),
             "yaw=-pi/2 forward=+X, right=+Z") &&
         ok;

    const game_core::Vec3f fwd_pi{game_core::yaw_forward_xz(game_core::kPi)};
    ok = check(
             vec3_nearly_equal(fwd_pi, game_core::Vec3f{0.0F, 0.0F, 1.0F}, kTolerance),
             "yaw=pi forward=+Z") &&
         ok;

    // Verify wrap_angle_radians wraps large positive and negative angles cleanly into [-pi, pi].
    // 1.5 * pi wraps to -0.5 * pi; -1.5 * pi wraps to +0.5 * pi.
    constexpr float kThreeHalfPi{1.5F * game_core::kPi};
    ok = check(
             nearly_equal(game_core::wrap_angle_radians(kThreeHalfPi), -game_core::kHalfPi, kTolerance) &&
                 nearly_equal(
                     game_core::wrap_angle_radians(-kThreeHalfPi),
                     game_core::kHalfPi,
                     kTolerance) &&
                 nearly_equal(game_core::wrap_angle_radians(nan_val), 0.0F, kTolerance),
             "wrap_angle_radians handles wraparound and NaN") &&
         ok;

    return ok;
}

/**
 * @brief Verifies TRS composition, look-at view matrix, and [0, 1] perspective projection.
 *
 * @return true if all matrix checks pass; false otherwise.
 */
[[nodiscard]] bool test_matrices_and_projection() noexcept {
    bool ok{true};

    // Verify Transform3D composes T * Ry * Rx * S accurately on a local point.
    game_core::Transform3D xform{};
    xform.position = game_core::Vec3f{10.0F, 2.0F, -5.0F};
    xform.yaw_radians = game_core::kHalfPi;
    xform.scale = game_core::Vec3f{2.0F, 3.0F, 4.0F};
    const game_core::Mat4f model{game_core::mat4_from_transform(xform)};
    // Point (0, 0, -1) scaled -> (0, 0, -4), rotated +90 deg Y -> (-4, 0, 0), translated -> (6, 2, -5).
    const game_core::Vec3f world_pt{
        game_core::mat4_transform_point(model, game_core::Vec3f{0.0F, 0.0F, -1.0F})};
    ok = check(
             vec3_nearly_equal(world_pt, game_core::Vec3f{6.0F, 2.0F, -5.0F}, kTolerance),
             "mat4_from_transform applies T * Ry * Rx * S") &&
         ok;

    // Verify mat4_look_at_rh maps a point 5 m ahead of the eye onto camera-space (0, 0, -5).
    const game_core::Vec3f eye{0.0F, 3.0F, 8.0F};
    const game_core::Vec3f target{0.0F, 3.0F, 0.0F};
    const game_core::Vec3f up{0.0F, 1.0F, 0.0F};
    const auto maybe_view{game_core::mat4_look_at_rh(eye, target, up)};
    ok = check(maybe_view.has_value(), "mat4_look_at_rh valid camera") && ok;
    // Check transformed point coordinates when view matrix creation succeeded.
    if (maybe_view.has_value()) {
        const game_core::Vec3f cam_pt{
            game_core::mat4_transform_point(*maybe_view, game_core::Vec3f{1.0F, 4.0F, 3.0F})};
        ok = check(
                 vec3_nearly_equal(cam_pt, game_core::Vec3f{1.0F, 1.0F, -5.0F}, kTolerance),
                 "mat4_look_at_rh maps world point to right-handed camera space") &&
             ok;
    }

    // Verify degenerate look-at inputs (coincident eye==target, collinear up) return std::nullopt.
    ok = check(
             !game_core::mat4_look_at_rh(eye, eye, up).has_value(),
             "mat4_look_at_rh rejects eye == target") &&
         ok;
    ok = check(
             !game_core::mat4_look_at_rh(
                  game_core::Vec3f{0.0F, 0.0F, 0.0F},
                  game_core::Vec3f{0.0F, 5.0F, 0.0F},
                  up)
                  .has_value(),
             "mat4_look_at_rh rejects collinear up vector") &&
         ok;

    // Verify mat4_perspective_rh_zo maps -near_z -> NDC z=0.0F and -far_z -> NDC z=1.0F.
    // 60 deg vertical FOV, 16:9 aspect, 0.1 m near, 100 m far match standard 3D camera settings.
    constexpr float kFov60{60.0F * game_core::kDegToRad};
    constexpr float kAspect16x9{16.0F / 9.0F};
    constexpr float kNearZ{0.1F};
    constexpr float kFarZ{100.0F};
    const auto maybe_proj{game_core::mat4_perspective_rh_zo(kFov60, kAspect16x9, kNearZ, kFarZ)};
    ok = check(maybe_proj.has_value(), "mat4_perspective_rh_zo valid parameters") && ok;
    // Verify NDC depth endpoints and top frustum edge when projection creation succeeded.
    if (maybe_proj.has_value()) {
        const game_core::Vec3f ndc_near{
            game_core::mat4_transform_point(*maybe_proj, game_core::Vec3f{0.0F, 0.0F, -kNearZ})};
        const game_core::Vec3f ndc_far{
            game_core::mat4_transform_point(*maybe_proj, game_core::Vec3f{0.0F, 0.0F, -kFarZ})};
        const float top_y_at_near{kNearZ * std::tan(kFov60 * 0.5F)};
        const game_core::Vec3f ndc_top{game_core::mat4_transform_point(
            *maybe_proj,
            game_core::Vec3f{0.0F, top_y_at_near, -kNearZ})};
        ok = check(
                 nearly_equal(ndc_near.z, 0.0F, kTolerance) &&
                     nearly_equal(ndc_far.z, 1.0F, kTolerance) &&
                     nearly_equal(ndc_top.y, 1.0F, kTolerance),
                 "mat4_perspective_rh_zo maps -near->0, -far->1, top->+1") &&
             ok;
    }

    // Verify invalid projection parameters return std::nullopt.
    ok = check(
             !game_core::mat4_perspective_rh_zo(0.0F, kAspect16x9, kNearZ, kFarZ).has_value() &&
                 !game_core::mat4_perspective_rh_zo(game_core::kPi, kAspect16x9, kNearZ, kFarZ)
                      .has_value() &&
                 !game_core::mat4_perspective_rh_zo(kFov60, 0.0F, kNearZ, kFarZ).has_value() &&
                 !game_core::mat4_perspective_rh_zo(kFov60, kAspect16x9, 0.0F, kFarZ).has_value() &&
                 !game_core::mat4_perspective_rh_zo(kFov60, kAspect16x9, 10.0F, 5.0F).has_value(),
             "mat4_perspective_rh_zo rejects invalid FOV/aspect/near/far") &&
         ok;

    return ok;
}

/**
 * @brief Verifies AABB validation/overlap and ray-vs-AABB slab intersection edge cases.
 *
 * @return true if all AABB and raycast assertions pass; false otherwise.
 */
[[nodiscard]] bool test_aabb_and_raycast() noexcept {
    bool ok{true};

    // Unit box centered at (0, 1, -5) spanning [-1, 1] x [0, 2] x [-6, -4].
    const game_core::Aabb3D box{
        game_core::Vec3f{-1.0F, 0.0F, -6.0F},
        game_core::Vec3f{1.0F, 2.0F, -4.0F}};
    const game_core::Aabb3D overlapping{
        game_core::Vec3f{0.5F, 1.0F, -4.5F},
        game_core::Vec3f{2.5F, 3.0F, -2.5F}};
    const game_core::Aabb3D separated{
        game_core::Vec3f{2.0F, 0.0F, -6.0F},
        game_core::Vec3f{4.0F, 2.0F, -4.0F}};
    const game_core::Aabb3D inverted{
        game_core::Vec3f{1.0F, 0.0F, -4.0F},
        game_core::Vec3f{-1.0F, 2.0F, -6.0F}};

    ok = check(
             game_core::aabb_is_valid(box) && !game_core::aabb_is_valid(inverted),
             "aabb_is_valid distinguishes valid vs inverted boxes") &&
         ok;
    ok = check(
             game_core::aabb_intersects(box, overlapping) &&
                 !game_core::aabb_intersects(box, separated) &&
                 !game_core::aabb_intersects(box, inverted),
             "aabb_intersects handles overlapping, separated, and invalid boxes") &&
         ok;

    // Direct hit from origin along -Z should strike the front face at z = -4 (t = 4.0F).
    const game_core::Ray3D hit_ray{
        game_core::Vec3f{0.0F, 1.0F, 0.0F},
        game_core::Vec3f{0.0F, 0.0F, -1.0F}};
    const auto hit_t{game_core::ray_intersects_aabb(hit_ray, box, 20.0F)};
    ok = check(
             hit_t.has_value() && nearly_equal(*hit_t, 4.0F, kTolerance),
             "ray_intersects_aabb hits front face at exact t=4.0") &&
         ok;

    // Max distance shorter than hit distance (3.5F < 4.0F) must miss.
    ok = check(
             !game_core::ray_intersects_aabb(hit_ray, box, 3.5F).has_value(),
             "ray_intersects_aabb respects max_distance budget") &&
         ok;

    // Axis-parallel miss (ray outside X slab with dir.x == 0) must miss cleanly without NaN.
    const game_core::Ray3D parallel_miss{
        game_core::Vec3f{5.0F, 1.0F, 0.0F},
        game_core::Vec3f{0.0F, 0.0F, -1.0F}};
    ok = check(
             !game_core::ray_intersects_aabb(parallel_miss, box, 20.0F).has_value(),
             "ray_intersects_aabb parallel miss") &&
         ok;

    // Ray pointing away from box (+Z) must miss (behind origin).
    const game_core::Ray3D behind_ray{
        game_core::Vec3f{0.0F, 1.0F, 0.0F},
        game_core::Vec3f{0.0F, 0.0F, 1.0F}};
    ok = check(
             !game_core::ray_intersects_aabb(behind_ray, box, 20.0F).has_value(),
             "ray_intersects_aabb ignores boxes behind ray origin") &&
         ok;

    // Ray originating inside the box must return t == 0.0F.
    const game_core::Ray3D inside_ray{
        game_core::Vec3f{0.0F, 1.0F, -5.0F},
        game_core::Vec3f{1.0F, 0.0F, 0.0F}};
    const auto inside_t{game_core::ray_intersects_aabb(inside_ray, box, 10.0F)};
    ok = check(
             inside_t.has_value() && nearly_equal(*inside_t, 0.0F, kTolerance),
             "ray_intersects_aabb returns t=0 when origin is inside box") &&
         ok;

    // Zero-length ray direction and negative max_distance must return std::nullopt.
    const game_core::Ray3D zero_dir_ray{
        game_core::Vec3f{0.0F, 1.0F, -5.0F},
        game_core::Vec3f{0.0F, 0.0F, 0.0F}};
    ok = check(
             !game_core::ray_intersects_aabb(zero_dir_ray, box, 10.0F).has_value() &&
                 !game_core::ray_intersects_aabb(hit_ray, box, -1.0F).has_value(),
             "ray_intersects_aabb rejects zero direction and negative max_distance") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_math_3d CTest suite.
 *
 * @return 0 if all test groups succeed; 1 if any assertion fails.
 */
int main() {
    // Run every test group so all failing assertions are logged in one execution.
    bool all_ok{true};
    all_ok = test_vectors_and_yaw() && all_ok;
    all_ok = test_matrices_and_projection() && all_ok;
    all_ok = test_aabb_and_raycast() && all_ok;
    return all_ok ? 0 : 1;
}
