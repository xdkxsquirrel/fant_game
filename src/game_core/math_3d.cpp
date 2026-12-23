#include "math_3d.hpp"

#include <cmath>
#include <cstddef>
#include <iterator>
#include <tuple>

namespace game_core {

namespace {

// 1.0e-12F corresponds to a vector magnitude of 1.0e-6F, safely above 32-bit float
// machine epsilon (~1.19e-7F) to prevent division blowups on near-zero vectors.
constexpr float kMinSquaredLength{1.0e-12F};

// 1.0e-6F guards perspective divide (clip W) against division by zero or extreme blowups.
constexpr float kMinClipW{1.0e-6F};

// 1.0e-8F classifies ray components as parallel to an AABB slab to avoid 0/0 or Inf NaNs.
constexpr float kParallelEpsilon{1.0e-8F};

// 0.5F computes half-angle tan(fov_y / 2) in single precision without double promotion.
constexpr float kHalfFactor{0.5F};

// 4U is the row/column stride of a 4x4 column-major matrix.
constexpr std::size_t kMatrixDim{4U};

/**
 * @brief Column and row coordinate pair indexing a 4x4 column-major matrix.
 */
struct MatIndex {
    std::size_t col{0U};  ///< Zero-based column index in [0, 3].
    std::size_t row{0U};  ///< Zero-based row index in [0, 3].
};

/**
 * @brief Single-axis ray and AABB slab parameters passed to clip_ray_slab().
 */
struct SlabAxis {
    float origin{0.0F};     ///< Ray origin coordinate along the tested axis.
    float direction{0.0F};  ///< Ray direction component along the tested axis.
    float box_min{0.0F};    ///< Inclusive lower slab bound along the tested axis.
    float box_max{0.0F};    ///< Inclusive upper slab bound along the tested axis.
};

/**
 * @brief Active ray hit interval [t_min, t_max] tightened across axis slabs.
 */
struct RayInterval {
    float t_min{0.0F};  ///< Nearest surviving ray intersection parameter.
    float t_max{0.0F};  ///< Farthest surviving ray intersection parameter.
};

/**
 * @brief Checks whether all three components of a Vec3f are finite numbers.
 *
 * @param vec Vector to inspect.
 * @return true if x, y, and z are all finite; false otherwise.
 */
[[nodiscard]] bool is_finite_vec3(const Vec3f& vec) noexcept {
    return std::isfinite(vec.x) && std::isfinite(vec.y) && std::isfinite(vec.z);
}

/**
 * @brief Reads a verified in-bounds element from a column-major Mat4f via iterator offset.
 *
 * @param matrix Source column-major matrix.
 * @param coord Column and row indices in [0, 3].
 * @return Scalar element at (coord.row, coord.col).
 */
[[nodiscard]] float mat4_get(const Mat4f& matrix, const MatIndex& coord) noexcept {
    const std::size_t index{(coord.col * kMatrixDim) + coord.row};
    // Read via iterator offset so bounds-checked matrix indexing stays exception-free.
    const auto elem{std::next(matrix.m.cbegin(), static_cast<std::ptrdiff_t>(index))};
    return *elem;
}

/**
 * @brief Writes a verified in-bounds element into a column-major Mat4f via iterator offset.
 *
 * @param matrix Destination column-major matrix.
 * @param coord Column and row indices in [0, 3].
 * @param value Scalar element to store at (coord.row, coord.col).
 */
void mat4_set(Mat4f& matrix, const MatIndex& coord, const float value) noexcept {
    const std::size_t index{(coord.col * kMatrixDim) + coord.row};
    // Write via iterator offset to satisfy MISRA/clang-tidy bounds rules under -fno-exceptions.
    const auto elem{std::next(matrix.m.begin(), static_cast<std::ptrdiff_t>(index))};
    *elem = value;
}

/**
 * @brief Clips a ray parameter interval [t_min, t_max] against a single axis slab.
 *
 * @param slab Ray origin/direction and AABB [box_min, box_max] along the tested axis.
 * @param interval In/out active ray parameter interval tightened against slab.
 * @return true if the clipped interval remains non-empty (t_min <= t_max); false on miss.
 */
[[nodiscard]] bool clip_ray_slab(const SlabAxis& slab, RayInterval& interval) noexcept {
    // Handle rays parallel to this axis without dividing by near-zero direction components.
    if (std::fabs(slab.direction) <= kParallelEpsilon) {
        return (slab.origin >= slab.box_min) && (slab.origin <= slab.box_max);
    }

    // Compute entry and exit distances for the two slab planes and order them ascending.
    const float inv_dir{1.0F / slab.direction};
    float t_enter{(slab.box_min - slab.origin) * inv_dir};
    float t_exit{(slab.box_max - slab.origin) * inv_dir};
    if (t_enter > t_exit) {
        const float swap_temp{t_enter};
        t_enter = t_exit;
        t_exit = swap_temp;
    }

    // Tighten the active intersection interval [t_min, t_max] against this slab.
    if (t_enter > interval.t_min) {
        interval.t_min = t_enter;
    }
    if (t_exit < interval.t_max) {
        interval.t_max = t_exit;
    }

    return interval.t_min <= interval.t_max;
}

}  // namespace

/**
 * @brief Adds two 3D vectors component-wise.
 *
 * @param lhs Left-hand operand vector.
 * @param rhs Right-hand operand vector.
 * @return Component-wise sum lhs + rhs.
 */
Vec3f vec3_add(const Vec3f& lhs, const Vec3f& rhs) noexcept {
    return Vec3f{lhs.x + rhs.x, lhs.y + rhs.y, lhs.z + rhs.z};
}

/**
 * @brief Subtracts one 3D vector from another component-wise.
 *
 * @param lhs Minuend vector.
 * @param rhs Subtrahend vector.
 * @return Component-wise difference lhs - rhs.
 */
Vec3f vec3_sub(const Vec3f& lhs, const Vec3f& rhs) noexcept {
    return Vec3f{lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z};
}

/**
 * @brief Scales every component of a 3D vector by a single-precision scalar.
 *
 * @param vec Input 3D vector.
 * @param scalar Multiplicative scale factor.
 * @return Scaled vector vec * scalar.
 */
Vec3f vec3_scale(const Vec3f& vec, const float scalar) noexcept {
    return Vec3f{vec.x * scalar, vec.y * scalar, vec.z * scalar};
}

/**
 * @brief Computes the Euclidean dot product of two 3D vectors.
 *
 * @param lhs First operand vector.
 * @param rhs Second operand vector.
 * @return Scalar inner product lhs.x*rhs.x + lhs.y*rhs.y + lhs.z*rhs.z.
 */
float vec3_dot(const Vec3f& lhs, const Vec3f& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

/**
 * @brief Computes the right-handed cross product lhs x rhs.
 *
 * @param lhs Left-hand operand vector.
 * @param rhs Right-hand operand vector.
 * @return Vector orthogonal to lhs and rhs following the right-hand rule.
 */
Vec3f vec3_cross(const Vec3f& lhs, const Vec3f& rhs) noexcept {
    return Vec3f{
        (lhs.y * rhs.z) - (lhs.z * rhs.y),
        (lhs.z * rhs.x) - (lhs.x * rhs.z),
        (lhs.x * rhs.y) - (lhs.y * rhs.x)};
}

/**
 * @brief Computes the squared Euclidean length of a 3D vector.
 *
 * @param vec Input 3D vector.
 * @return Squared magnitude vec.x^2 + vec.y^2 + vec.z^2.
 */
float vec3_length_sq(const Vec3f& vec) noexcept {
    return vec3_dot(vec, vec);
}

/**
 * @brief Computes the Euclidean length of a 3D vector safely.
 *
 * @param vec Input 3D vector.
 * @return Non-negative length, or 0.0F when components or squared length are non-finite.
 */
float vec3_length(const Vec3f& vec) noexcept {
    // Reject NaN/Inf inputs before squaring to keep length strictly finite.
    if (!is_finite_vec3(vec)) {
        return 0.0F;
    }

    // Reject squared-length overflow before calling std::sqrt.
    const float length_sq{vec3_length_sq(vec)};
    if ((!std::isfinite(length_sq)) || (length_sq <= 0.0F)) {
        return 0.0F;
    }

    return std::sqrt(length_sq);
}

/**
 * @brief Normalizes a 3D vector to unit length without double promotion or division by zero.
 *
 * @param vec Input 3D vector to normalize.
 * @return Unit-length vector in vec's direction, or Vec3f{0, 0, 0} on non-finite input,
 *         squared-length overflow, or squared length <= 1.0e-12F.
 */
Vec3f normalize_vec3(const Vec3f& vec) noexcept {
    // Reject non-finite vector components before squaring.
    if (!is_finite_vec3(vec)) {
        return Vec3f{0.0F, 0.0F, 0.0F};
    }

    // Reject overflowed or near-zero magnitudes that would produce NaN or Inf on division.
    const float length_sq{vec3_length_sq(vec)};
    if ((!std::isfinite(length_sq)) || (length_sq <= kMinSquaredLength)) {
        return Vec3f{0.0F, 0.0F, 0.0F};
    }

    // Verify computed scalar length before scaling every component by its reciprocal.
    const float length{std::sqrt(length_sq)};
    if ((!std::isfinite(length)) || (length <= 0.0F)) {
        return Vec3f{0.0F, 0.0F, 0.0F};
    }

    return Vec3f{vec.x / length, vec.y / length, vec.z / length};
}

/**
 * @brief Computes the horizontal unit forward vector on the XZ plane for a given yaw angle.
 *
 * @param yaw_radians Yaw angle around +Y in radians (0 faces -Z; +pi/2 faces -X).
 * @return Unit XZ forward vector, or {0.0F, 0.0F, -1.0F} if yaw_radians is non-finite.
 */
Vec3f yaw_forward_xz(const float yaw_radians) noexcept {
    // Fall back to canonical forward (-Z) when given a non-finite angle.
    if (!std::isfinite(yaw_radians)) {
        return Vec3f{0.0F, 0.0F, -1.0F};
    }

    // Rotating (0, 0, -1) counter-clockwise around +Y yields (-sin(yaw), 0, -cos(yaw)).
    return Vec3f{-std::sin(yaw_radians), 0.0F, -std::cos(yaw_radians)};
}

/**
 * @brief Computes the horizontal unit right vector on the XZ plane for a given yaw angle.
 *
 * @param yaw_radians Yaw angle around +Y in radians (0 faces +X).
 * @return Unit XZ right vector, or {1.0F, 0.0F, 0.0F} if yaw_radians is non-finite.
 */
Vec3f yaw_right_xz(const float yaw_radians) noexcept {
    // Fall back to canonical right (+X) when given a non-finite angle.
    if (!std::isfinite(yaw_radians)) {
        return Vec3f{1.0F, 0.0F, 0.0F};
    }

    // Rotating (1, 0, 0) counter-clockwise around +Y yields (cos(yaw), 0, -sin(yaw)).
    return Vec3f{std::cos(yaw_radians), 0.0F, -std::sin(yaw_radians)};
}

/**
 * @brief Wraps an arbitrary radian angle into the canonical range [-kPi, kPi] in O(1) time.
 *
 * @param radians Input angle in radians.
 * @return Equivalent angle within [-kPi, kPi], or 0.0F if radians is non-finite.
 */
float wrap_angle_radians(const float radians) noexcept {
    // Guard against NaN or Infinity inputs before calling std::fmod.
    if (!std::isfinite(radians)) {
        return 0.0F;
    }

    // Shift by +pi, reduce modulo 2*pi into [0, 2*pi), then shift back into [-pi, pi).
    float wrapped{std::fmod(radians + kPi, kTwoPi)};
    if (wrapped < 0.0F) {
        wrapped += kTwoPi;
    }
    return wrapped - kPi;
}

/**
 * @brief Constructs a 4x4 column-major identity matrix.
 *
 * @return Identity Mat4f.
 */
Mat4f mat4_identity() noexcept {
    return Mat4f{};
}

/**
 * @brief Multiplies two column-major 4x4 matrices (lhs * rhs).
 *
 * @param lhs Left-hand matrix operand.
 * @param rhs Right-hand matrix operand.
 * @return Matrix product lhs * rhs.
 */
Mat4f mat4_multiply(const Mat4f& lhs, const Mat4f& rhs) noexcept {
    Mat4f result{};

    // Compute every column and row of C = lhs * rhs via standard inner products.
    for (std::size_t col{0U}; col < kMatrixDim; ++col) {
        // Evaluate each row within the active output column.
        for (std::size_t row{0U}; row < kMatrixDim; ++row) {
            float sum{0.0F};
            // Accumulate lhs(row, k) * rhs(k, col) across all 4 inner indices.
            for (std::size_t k{0U}; k < kMatrixDim; ++k) {
                sum += mat4_get(lhs, MatIndex{k, row}) * mat4_get(rhs, MatIndex{col, k});
            }
            mat4_set(result, MatIndex{col, row}, sum);
        }
    }

    return result;
}

/**
 * @brief Transforms a 3D point (x, y, z, 1) by a 4x4 matrix with perspective divide.
 *
 * @param matrix Column-major 4x4 transform or projection matrix.
 * @param point Input 3D point.
 * @return Transformed 3D point, or {0.0F, 0.0F, 0.0F} if clip W is non-finite or near zero.
 */
Vec3f mat4_transform_point(const Mat4f& matrix, const Vec3f& point) noexcept {
    // Reject non-finite point inputs before matrix multiplication.
    if (!is_finite_vec3(point)) {
        return Vec3f{0.0F, 0.0F, 0.0F};
    }

    // Multiply column-major matrix against homogeneous column vector (x, y, z, 1.0F).
    const float out_x{(std::get<0U>(matrix.m) * point.x) + (std::get<4U>(matrix.m) * point.y) +
                      (std::get<8U>(matrix.m) * point.z) + std::get<12U>(matrix.m)};
    const float out_y{(std::get<1U>(matrix.m) * point.x) + (std::get<5U>(matrix.m) * point.y) +
                      (std::get<9U>(matrix.m) * point.z) + std::get<13U>(matrix.m)};
    const float out_z{(std::get<2U>(matrix.m) * point.x) + (std::get<6U>(matrix.m) * point.y) +
                      (std::get<10U>(matrix.m) * point.z) + std::get<14U>(matrix.m)};
    const float out_w{(std::get<3U>(matrix.m) * point.x) + (std::get<7U>(matrix.m) * point.y) +
                      (std::get<11U>(matrix.m) * point.z) + std::get<15U>(matrix.m)};

    // Reject degenerate or non-finite clip W before performing perspective division.
    if ((!std::isfinite(out_w)) || (std::fabs(out_w) <= kMinClipW)) {
        return Vec3f{0.0F, 0.0F, 0.0F};
    }

    return Vec3f{out_x / out_w, out_y / out_w, out_z / out_w};
}

/**
 * @brief Builds a column-major 4x4 translation matrix.
 *
 * @param offset World-space translation vector.
 * @return Translation matrix shifting points by offset.
 */
Mat4f mat4_translation(const Vec3f& offset) noexcept {
    // Place translation components into column 3 (indices 12, 13, 14).
    return Mat4f{{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        offset.x, offset.y, offset.z, 1.0F}};
}

/**
 * @brief Builds a right-handed column-major 4x4 rotation matrix around the +Y axis.
 *
 * @param yaw_radians Counter-clockwise rotation angle around +Y in radians.
 * @return Y-axis rotation matrix, or identity if yaw_radians is non-finite.
 */
Mat4f mat4_rotation_y(const float yaw_radians) noexcept {
    // Fall back to identity if the rotation angle is NaN or Infinity.
    if (!std::isfinite(yaw_radians)) {
        return Mat4f{};
    }

    // Populate right-handed +Y rotation basis in columns 0 and 2.
    const float cos_y{std::cos(yaw_radians)};
    const float sin_y{std::sin(yaw_radians)};
    return Mat4f{{
        cos_y, 0.0F, -sin_y, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        sin_y, 0.0F, cos_y, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F}};
}

/**
 * @brief Builds a right-handed column-major 4x4 rotation matrix around the +X axis.
 *
 * @param pitch_radians Right-handed rotation angle around +X in radians.
 * @return X-axis rotation matrix, or identity if pitch_radians is non-finite.
 */
Mat4f mat4_rotation_x(const float pitch_radians) noexcept {
    // Fall back to identity if the pitch angle is NaN or Infinity.
    if (!std::isfinite(pitch_radians)) {
        return Mat4f{};
    }

    // Populate right-handed +X rotation basis in columns 1 and 2.
    const float cos_x{std::cos(pitch_radians)};
    const float sin_x{std::sin(pitch_radians)};
    return Mat4f{{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, cos_x, sin_x, 0.0F,
        0.0F, -sin_x, cos_x, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F}};
}

/**
 * @brief Builds a column-major 4x4 non-uniform scale matrix.
 *
 * @param scale Scale factors along X, Y, and Z axes.
 * @return Diagonal scale matrix.
 */
Mat4f mat4_scale(const Vec3f& scale) noexcept {
    // Populate main diagonal entries (0,0), (1,1), and (2,2).
    return Mat4f{{
        scale.x, 0.0F, 0.0F, 0.0F,
        0.0F, scale.y, 0.0F, 0.0F,
        0.0F, 0.0F, scale.z, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F}};
}

/**
 * @brief Builds a composite model matrix T * Ry(yaw) * Rx(pitch) * S from a Transform3D.
 *
 * @param transform World-space position, yaw, pitch, and scale.
 * @return Column-major model matrix representing transform.
 */
Mat4f mat4_from_transform(const Transform3D& transform) noexcept {
    // Compose right-to-left: scale first, then pitch, then yaw, then world translation.
    const Mat4f translation{mat4_translation(transform.position)};
    const Mat4f rot_y{mat4_rotation_y(transform.yaw_radians)};
    const Mat4f rot_x{mat4_rotation_x(transform.pitch_radians)};
    const Mat4f scale{mat4_scale(transform.scale)};
    const Mat4f rotation{mat4_multiply(rot_y, rot_x)};
    const Mat4f tr{mat4_multiply(translation, rotation)};
    return mat4_multiply(tr, scale);
}

/**
 * @brief Builds a right-handed view matrix looking from eye toward target with reference up.
 *
 * @param eye World-space camera eye position.
 * @param target World-space focal target position.
 * @param up World-space reference up vector (must not be collinear with target - eye).
 * @return Valid column-major view Mat4f, or std::nullopt on non-finite or degenerate inputs.
 */
std::optional<Mat4f> mat4_look_at_rh(
    const Vec3f& eye,
    const Vec3f& target,
    const Vec3f& up) noexcept {
    // Reject any non-finite camera vectors before building an orthonormal basis.
    if ((!is_finite_vec3(eye)) || (!is_finite_vec3(target)) || (!is_finite_vec3(up))) {
        return std::nullopt;
    }

    // Compute unit forward vector and reject coincident eye/target positions.
    const Vec3f forward{normalize_vec3(vec3_sub(target, eye))};
    if (vec3_length_sq(forward) <= kMinSquaredLength) {
        return std::nullopt;
    }

    // Compute unit right vector and reject up vectors collinear with forward.
    const Vec3f right{normalize_vec3(vec3_cross(forward, up))};
    if (vec3_length_sq(right) <= kMinSquaredLength) {
        return std::nullopt;
    }

    // Recompute exact orthonormal up vector completing the right-handed camera frame.
    const Vec3f cam_up{vec3_cross(right, forward)};

    // Store transposed camera basis (rows = right, cam_up, -forward) in column-major layout.
    return Mat4f{{
        right.x, cam_up.x, -forward.x, 0.0F,
        right.y, cam_up.y, -forward.y, 0.0F,
        right.z, cam_up.z, -forward.z, 0.0F,
        -vec3_dot(right, eye), -vec3_dot(cam_up, eye), vec3_dot(forward, eye), 1.0F}};
}

/**
 * @brief Builds a right-handed perspective projection matrix with [0.0, 1.0] clip depth.
 *
 * @param fov_y_radians Vertical field of view in radians (strictly inside (0, kPi)).
 * @param aspect Viewport width divided by height (strictly > 0).
 * @param near_z Near clipping plane distance in meters (strictly > 0).
 * @param far_z Far clipping plane distance in meters (strictly > near_z).
 * @return Valid column-major projection Mat4f, or std::nullopt on invalid/non-finite parameters.
 */
std::optional<Mat4f> mat4_perspective_rh_zo(
    const float fov_y_radians,
    const float aspect,
    const float near_z,
    const float far_z) noexcept {
    // Reject non-finite projection inputs before evaluating trig or divisions.
    if ((!std::isfinite(fov_y_radians)) || (!std::isfinite(aspect)) ||
        (!std::isfinite(near_z)) || (!std::isfinite(far_z))) {
        return std::nullopt;
    }

    // Require strictly open FOV in (0, pi), positive aspect ratio, and 0 < near_z < far_z.
    if ((fov_y_radians <= 0.0F) || (fov_y_radians >= kPi) ||
        (aspect <= 0.0F) || (near_z <= 0.0F) || (far_z <= near_z)) {
        return std::nullopt;
    }

    // Compute focal scale from tan(fov_y / 2) and guard against degenerate tangent near 0 or pi.
    const float tan_half_fov{std::tan(fov_y_radians * kHalfFactor)};
    if ((!std::isfinite(tan_half_fov)) || (tan_half_fov <= kParallelEpsilon)) {
        return std::nullopt;
    }

    const float focal_y{1.0F / tan_half_fov};
    const float focal_x{focal_y / aspect};
    const float inv_depth{1.0F / (near_z - far_z)};

    // Populate right-handed zero-to-one projection matrix mapping -near_z -> 0 and -far_z -> 1.
    return Mat4f{{
        focal_x, 0.0F, 0.0F, 0.0F,
        0.0F, focal_y, 0.0F, 0.0F,
        0.0F, 0.0F, far_z * inv_depth, -1.0F,
        0.0F, 0.0F, (far_z * near_z) * inv_depth, 0.0F}};
}

/**
 * @brief Checks whether an Aabb3D has finite coordinates with min <= max on every axis.
 *
 * @param box Bounding box to validate.
 * @return true if all components are finite and min.c <= max.c for x, y, z; false otherwise.
 */
bool aabb_is_valid(const Aabb3D& box) noexcept {
    // Reject boxes containing any NaN or Infinity corner component.
    if ((!is_finite_vec3(box.min)) || (!is_finite_vec3(box.max))) {
        return false;
    }

    return (box.min.x <= box.max.x) && (box.min.y <= box.max.y) && (box.min.z <= box.max.z);
}

/**
 * @brief Tests whether two axis-aligned 3D bounding boxes overlap (inclusive boundaries).
 *
 * @param lhs First bounding box.
 * @param rhs Second bounding box.
 * @return true if both boxes are valid and overlap on X, Y, and Z; false otherwise.
 */
bool aabb_intersects(const Aabb3D& lhs, const Aabb3D& rhs) noexcept {
    // Reject invalid or inverted boxes so intersection tests never report spurious hits.
    if ((!aabb_is_valid(lhs)) || (!aabb_is_valid(rhs))) {
        return false;
    }

    // Boxes overlap iff their closed intervals intersect on all three coordinate axes.
    const bool overlap_x{(lhs.min.x <= rhs.max.x) && (lhs.max.x >= rhs.min.x)};
    const bool overlap_y{(lhs.min.y <= rhs.max.y) && (lhs.max.y >= rhs.min.y)};
    const bool overlap_z{(lhs.min.z <= rhs.max.z) && (lhs.max.z >= rhs.min.z)};
    return overlap_x && overlap_y && overlap_z;
}

/**
 * @brief Computes the nearest intersection parameter t of a ray against an Aabb3D via slabs.
 *
 * @param ray Directed 3D ray (must have finite origin and non-zero finite direction).
 * @param box Target axis-aligned bounding box (must satisfy aabb_is_valid).
 * @param max_distance Maximum allowed ray parameter t (must be finite and >= 0.0F).
 * @return Nearest hit parameter t in [0.0F, max_distance] (0.0F if origin lies inside box),
 *         or std::nullopt on miss or invalid inputs.
 */
std::optional<float> ray_intersects_aabb(
    const Ray3D& ray,
    const Aabb3D& box,
    const float max_distance) noexcept {
    // Validate ray, target box, and distance budget before running slab tests.
    if ((!is_finite_vec3(ray.origin)) || (!is_finite_vec3(ray.direction)) ||
        (!aabb_is_valid(box)) || (!std::isfinite(max_distance)) || (max_distance < 0.0F)) {
        return std::nullopt;
    }

    // Reject zero-length ray directions so degenerate rays never produce spurious hits.
    const float dir_len_sq{vec3_length_sq(ray.direction)};
    if ((!std::isfinite(dir_len_sq)) || (dir_len_sq <= kMinSquaredLength)) {
        return std::nullopt;
    }

    // Clip [0.0F, max_distance] sequentially against the X, Y, and Z bounding slabs.
    RayInterval interval{0.0F, max_distance};
    if (!clip_ray_slab(
            SlabAxis{ray.origin.x, ray.direction.x, box.min.x, box.max.x},
            interval)) {
        return std::nullopt;
    }
    if (!clip_ray_slab(
            SlabAxis{ray.origin.y, ray.direction.y, box.min.y, box.max.y},
            interval)) {
        return std::nullopt;
    }
    if (!clip_ray_slab(
            SlabAxis{ray.origin.z, ray.direction.z, box.min.z, box.max.z},
            interval)) {
        return std::nullopt;
    }

    return interval.t_min;
}

}  // namespace game_core
