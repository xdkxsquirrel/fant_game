#ifndef FANT_GAME_GAME_CORE_MATH_3D_HPP
#define FANT_GAME_GAME_CORE_MATH_3D_HPP

#include <array>
#include <cstddef>
#include <optional>

namespace game_core {

// Single-precision mathematical constant pi (half-turn in radians) used for 3D angles and FOV.
inline constexpr float kPi{3.14159265358979323846F};

// Full circle (2 * pi radians) used to wrap yaw angles cleanly into [-kPi, kPi].
inline constexpr float kTwoPi{2.0F * kPi};

// Quarter turn (pi / 2 radians) used for cardinal yaw/pitch clamping and basis rotations.
inline constexpr float kHalfPi{0.5F * kPi};

// Conversion factor from degrees to radians (pi / 180) without double-precision promotion.
inline constexpr float kDegToRad{kPi / 180.0F};

/**
 * @brief Three-dimensional floating-point vector in right-handed Y-up world space (meters).
 *
 * Canonical coordinate convention across game_core: +X right, +Y up, -Z forward, 1.0F = 1 meter.
 */
struct Vec3f {
    float x{0.0F};  ///< Right-axis component in meters; defaults to 0.0.
    float y{0.0F};  ///< Up-axis component in meters; defaults to 0.0.
    float z{0.0F};  ///< Back-axis component in meters (-Z is forward); defaults to 0.0.
};

/**
 * @brief Column-major 4x4 single-precision matrix stored in fixed-size contiguous memory.
 *
 * Element at (row, col) resides at m[col * 4U + row], matching HLSL column-major float4x4 layout
 * when transforming column vectors via mul(matrix, vector). Defaults to the identity matrix.
 */
struct Mat4f {
    // 16 elements store a 4x4 matrix in column-major order initialized to the identity transform.
    std::array<float, 16U> m{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F};
};

/**
 * @brief World-space 3D transform composed in T * Ry(yaw) * Rx(pitch) * S order.
 */
struct Transform3D {
    Vec3f position{0.0F, 0.0F, 0.0F};  ///< World-space translation in meters; defaults to origin.
    float yaw_radians{0.0F};           ///< Counter-clockwise rotation around +Y (0 faces -Z).
    float pitch_radians{0.0F};         ///< Right-handed rotation around local +X in radians.
    // Unit scale (1, 1, 1) preserves authored primitive dimensions by default.
    Vec3f scale{1.0F, 1.0F, 1.0F};     ///< Non-uniform scale along local X, Y, Z axes.
};

/**
 * @brief Axis-aligned 3D bounding box defined by inclusive min and max corners in world meters.
 */
struct Aabb3D {
    Vec3f min{0.0F, 0.0F, 0.0F};  ///< Minimum X, Y, Z corner coordinates.
    Vec3f max{0.0F, 0.0F, 0.0F};  ///< Maximum X, Y, Z corner coordinates.
};

/**
 * @brief Directed 3D ray defined by an origin point and a forward direction vector.
 */
struct Ray3D {
    Vec3f origin{0.0F, 0.0F, 0.0F};      ///< Starting point of the ray in world space.
    // Default -Z direction matches the canonical forward axis in right-handed Y-up space.
    Vec3f direction{0.0F, 0.0F, -1.0F};  ///< Ray direction (unit-length yields t in meters).
};

/**
 * @brief Adds two 3D vectors component-wise.
 *
 * @param lhs Left-hand operand vector.
 * @param rhs Right-hand operand vector.
 * @return Component-wise sum lhs + rhs.
 */
[[nodiscard]] Vec3f vec3_add(const Vec3f& lhs, const Vec3f& rhs) noexcept;

/**
 * @brief Subtracts one 3D vector from another component-wise.
 *
 * @param lhs Minuend vector.
 * @param rhs Subtrahend vector.
 * @return Component-wise difference lhs - rhs.
 */
[[nodiscard]] Vec3f vec3_sub(const Vec3f& lhs, const Vec3f& rhs) noexcept;

/**
 * @brief Scales every component of a 3D vector by a single-precision scalar.
 *
 * @param vec Input 3D vector.
 * @param scalar Multiplicative scale factor.
 * @return Scaled vector vec * scalar.
 */
[[nodiscard]] Vec3f vec3_scale(const Vec3f& vec, float scalar) noexcept;

/**
 * @brief Computes the Euclidean dot product of two 3D vectors.
 *
 * @param lhs First operand vector.
 * @param rhs Second operand vector.
 * @return Scalar inner product lhs.x*rhs.x + lhs.y*rhs.y + lhs.z*rhs.z.
 */
[[nodiscard]] float vec3_dot(const Vec3f& lhs, const Vec3f& rhs) noexcept;

/**
 * @brief Computes the right-handed cross product lhs x rhs.
 *
 * @param lhs Left-hand operand vector.
 * @param rhs Right-hand operand vector.
 * @return Vector orthogonal to lhs and rhs following the right-hand rule.
 */
[[nodiscard]] Vec3f vec3_cross(const Vec3f& lhs, const Vec3f& rhs) noexcept;

/**
 * @brief Computes the squared Euclidean length of a 3D vector.
 *
 * @param vec Input 3D vector.
 * @return Squared magnitude vec.x^2 + vec.y^2 + vec.z^2.
 */
[[nodiscard]] float vec3_length_sq(const Vec3f& vec) noexcept;

/**
 * @brief Computes the Euclidean length of a 3D vector safely.
 *
 * @param vec Input 3D vector.
 * @return Non-negative length, or 0.0F when components or squared length are non-finite.
 */
[[nodiscard]] float vec3_length(const Vec3f& vec) noexcept;

/**
 * @brief Normalizes a 3D vector to unit length without double promotion or division by zero.
 *
 * @param vec Input 3D vector to normalize.
 * @return Unit-length vector in vec's direction, or Vec3f{0, 0, 0} on non-finite input,
 *         squared-length overflow, or squared length <= 1.0e-12F.
 */
[[nodiscard]] Vec3f normalize_vec3(const Vec3f& vec) noexcept;

/**
 * @brief Computes the horizontal unit forward vector on the XZ plane for a given yaw angle.
 *
 * Yaw 0.0F points along -Z; positive yaw rotates counter-clockwise around +Y (+pi/2 -> -X).
 *
 * @param yaw_radians Yaw angle around +Y in radians.
 * @return Unit XZ forward vector, or {0.0F, 0.0F, -1.0F} if yaw_radians is non-finite.
 */
[[nodiscard]] Vec3f yaw_forward_xz(float yaw_radians) noexcept;

/**
 * @brief Computes the horizontal unit right vector on the XZ plane for a given yaw angle.
 *
 * Yaw 0.0F points along +X; satisfies cross(yaw_forward_xz(y), +Y) == yaw_right_xz(y).
 *
 * @param yaw_radians Yaw angle around +Y in radians.
 * @return Unit XZ right vector, or {1.0F, 0.0F, 0.0F} if yaw_radians is non-finite.
 */
[[nodiscard]] Vec3f yaw_right_xz(float yaw_radians) noexcept;

/**
 * @brief Wraps an arbitrary radian angle into the canonical range [-kPi, kPi] in O(1) time.
 *
 * @param radians Input angle in radians.
 * @return Equivalent angle within [-kPi, kPi], or 0.0F if radians is non-finite.
 */
[[nodiscard]] float wrap_angle_radians(float radians) noexcept;

/**
 * @brief Constructs a 4x4 column-major identity matrix.
 *
 * @return Identity Mat4f.
 */
[[nodiscard]] Mat4f mat4_identity() noexcept;

/**
 * @brief Multiplies two column-major 4x4 matrices (lhs * rhs).
 *
 * @param lhs Left-hand matrix operand.
 * @param rhs Right-hand matrix operand.
 * @return Matrix product lhs * rhs.
 */
[[nodiscard]] Mat4f mat4_multiply(const Mat4f& lhs, const Mat4f& rhs) noexcept;

/**
 * @brief Transforms a 3D point (x, y, z, 1) by a 4x4 matrix with perspective divide.
 *
 * Performs division by clip W so the helper supports both affine and projection matrices.
 *
 * @param matrix Column-major 4x4 transform or projection matrix.
 * @param point Input 3D point.
 * @return Transformed 3D point, or {0.0F, 0.0F, 0.0F} if clip W is non-finite or near zero.
 */
[[nodiscard]] Vec3f mat4_transform_point(const Mat4f& matrix, const Vec3f& point) noexcept;

/**
 * @brief Builds a column-major 4x4 translation matrix.
 *
 * @param offset World-space translation vector.
 * @return Translation matrix shifting points by offset.
 */
[[nodiscard]] Mat4f mat4_translation(const Vec3f& offset) noexcept;

/**
 * @brief Builds a right-handed column-major 4x4 rotation matrix around the +Y axis.
 *
 * @param yaw_radians Counter-clockwise rotation angle around +Y in radians.
 * @return Y-axis rotation matrix, or identity if yaw_radians is non-finite.
 */
[[nodiscard]] Mat4f mat4_rotation_y(float yaw_radians) noexcept;

/**
 * @brief Builds a right-handed column-major 4x4 rotation matrix around the +X axis.
 *
 * @param pitch_radians Right-handed rotation angle around +X in radians.
 * @return X-axis rotation matrix, or identity if pitch_radians is non-finite.
 */
[[nodiscard]] Mat4f mat4_rotation_x(float pitch_radians) noexcept;

/**
 * @brief Builds a column-major 4x4 non-uniform scale matrix.
 *
 * @param scale Scale factors along X, Y, and Z axes.
 * @return Diagonal scale matrix.
 */
[[nodiscard]] Mat4f mat4_scale(const Vec3f& scale) noexcept;

/**
 * @brief Builds a composite model matrix T * Ry(yaw) * Rx(pitch) * S from a Transform3D.
 *
 * @param transform World-space position, yaw, pitch, and scale.
 * @return Column-major model matrix representing transform.
 */
[[nodiscard]] Mat4f mat4_from_transform(const Transform3D& transform) noexcept;

/**
 * @brief Builds a right-handed view matrix looking from eye toward target with reference up.
 *
 * Maps the viewing direction onto camera-space -Z matching SDL_GPU right-handed conventions.
 *
 * @param eye World-space camera eye position.
 * @param target World-space focal target position.
 * @param up World-space reference up vector (must not be collinear with target - eye).
 * @return Valid column-major view Mat4f, or std::nullopt on non-finite or degenerate inputs.
 */
[[nodiscard]] std::optional<Mat4f> mat4_look_at_rh(
    const Vec3f& eye,
    const Vec3f& target,
    const Vec3f& up) noexcept;

/**
 * @brief Builds a right-handed perspective projection matrix with [0.0, 1.0] clip depth.
 *
 * Maps camera-space z = -near_z to NDC z = 0.0F and z = -far_z to NDC z = 1.0F for SDL_GPU
 * (D3D12, Vulkan, and Metal).
 *
 * @param fov_y_radians Vertical field of view in radians (strictly inside (0, kPi)).
 * @param aspect Viewport width divided by height (strictly > 0).
 * @param near_z Near clipping plane distance in meters (strictly > 0).
 * @param far_z Far clipping plane distance in meters (strictly > near_z).
 * @return Valid column-major projection Mat4f, or std::nullopt on invalid/non-finite parameters.
 */
[[nodiscard]] std::optional<Mat4f> mat4_perspective_rh_zo(
    float fov_y_radians,
    float aspect,
    float near_z,
    float far_z) noexcept;

/**
 * @brief Checks whether an Aabb3D has finite coordinates with min <= max on every axis.
 *
 * @param box Bounding box to validate.
 * @return true if all components are finite and min.c <= max.c for x, y, z; false otherwise.
 */
[[nodiscard]] bool aabb_is_valid(const Aabb3D& box) noexcept;

/**
 * @brief Tests whether two axis-aligned 3D bounding boxes overlap (inclusive boundaries).
 *
 * @param lhs First bounding box.
 * @param rhs Second bounding box.
 * @return true if both boxes are valid and overlap on X, Y, and Z; false otherwise.
 */
[[nodiscard]] bool aabb_intersects(const Aabb3D& lhs, const Aabb3D& rhs) noexcept;

/**
 * @brief Computes the nearest intersection parameter t of a ray against an Aabb3D via slabs.
 *
 * Safely handles rays parallel to one or more box axes without division by zero. When ray.direction
 * is unit-length, the returned parameter t equals hit distance in meters.
 *
 * @param ray Directed 3D ray (must have finite origin and non-zero finite direction).
 * @param box Target axis-aligned bounding box (must satisfy aabb_is_valid).
 * @param max_distance Maximum allowed ray parameter t (must be finite and >= 0.0F).
 * @return Nearest hit parameter t in [0.0F, max_distance] (0.0F if origin lies inside box),
 *         or std::nullopt on miss or invalid inputs.
 */
[[nodiscard]] std::optional<float> ray_intersects_aabb(
    const Ray3D& ray,
    const Aabb3D& box,
    float max_distance) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_MATH_3D_HPP
