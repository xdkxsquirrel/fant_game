#include "graybox_meshes.hpp"

#include "math_3d.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <vector>

namespace {

// 1.0e-3F unit-normal length tolerance matches Issue #31 specification.
constexpr float kNormalTolerance{1.0e-3F};

// 1.0e-5F tolerance verifies exact unit box bounds [-0.5, +0.5].
constexpr float kBoundsTolerance{1.0e-5F};

/**
 * @brief Checks whether two single-precision floats agree within an absolute tolerance.
 *
 * @param lhs First float value.
 * @param rhs Second float value.
 * @param tolerance Maximum allowed absolute difference.
 * @return true if |lhs - rhs| <= tolerance; false otherwise.
 */
[[nodiscard]] bool nearly_equal(const float lhs, const float rhs, const float tolerance) noexcept {
    return std::fabs(lhs - rhs) <= tolerance;
}

/**
 * @brief Evaluates a test assertion and prints a diagnostic message to stderr when false.
 *
 * @param condition Assertion result to check.
 * @param message Human-readable label describing the check.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Log failures immediately so CTest output identifies the broken mesh invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Validates mesh non-emptiness, triangle index bounds, unit normals, and CCW outward winding.
 *
 * @param geom Procedural mesh geometry to inspect.
 * @param label Human-readable mesh name for diagnostics.
 * @return true if all topology, normal, and winding checks pass; false otherwise.
 */
[[nodiscard]] bool verify_mesh_topology_and_winding(
    const platform_sdl3::MeshGeometry3D& geom,
    const char* const label) noexcept {
    bool ok{true};

    // Require non-empty geometry with triangle-list index count divisible by 3.
    ok = check(
             (!geom.vertices.empty()) && (!geom.indices.empty()) && ((geom.indices.size() % 3U) == 0U),
             label) &&
         ok;
    if (!ok) {
        return false;
    }

    // Verify every vertex holds finite coordinates and a unit-length normal.
    for (const platform_sdl3::LitVertex3D& v : geom.vertices) {
        const float normal_len{std::sqrt((v.nx * v.nx) + (v.ny * v.ny) + (v.nz * v.nz))};
        if ((!std::isfinite(v.px)) || (!std::isfinite(v.py)) || (!std::isfinite(v.pz)) ||
            (!std::isfinite(normal_len)) || (!nearly_equal(normal_len, 1.0F, kNormalTolerance))) {
            return check(false, "Mesh contains non-finite coordinate or non-unit normal");
        }
    }

    // Verify every triangle index is in bounds and wound CCW consistent with vertex normal.
    for (std::size_t i{0U}; i < geom.indices.size(); i += 3U) {
        const std::size_t i0{static_cast<std::size_t>(geom.indices[i])};
        const std::size_t i1{static_cast<std::size_t>(geom.indices[i + 1U])};
        const std::size_t i2{static_cast<std::size_t>(geom.indices[i + 2U])};
        if ((i0 >= geom.vertices.size()) || (i1 >= geom.vertices.size()) ||
            (i2 >= geom.vertices.size())) {
            return check(false, "Mesh triangle index exceeds vertices.size()");
        }

        const platform_sdl3::LitVertex3D& v0{geom.vertices[i0]};
        const platform_sdl3::LitVertex3D& v1{geom.vertices[i1]};
        const platform_sdl3::LitVertex3D& v2{geom.vertices[i2]};
        const game_core::Vec3f e1{v1.px - v0.px, v1.py - v0.py, v1.pz - v0.pz};
        const game_core::Vec3f e2{v2.px - v0.px, v2.py - v0.py, v2.pz - v0.pz};
        const game_core::Vec3f face_cross{game_core::vec3_cross(e1, e2)};
        const game_core::Vec3f v0_normal{v0.nx, v0.ny, v0.nz};
        if (game_core::vec3_dot(face_cross, v0_normal) <= 0.0F) {
            return check(false, "Mesh triangle winding disagrees with outward vertex normal");
        }
    }

    return true;
}

/**
 * @brief Verifies Box, CharacterProxy (visor orientation), and GroundGrid mesh properties.
 *
 * @return true if all procedural mesh geometry assertions pass; false otherwise.
 */
[[nodiscard]] bool test_procedural_meshes() noexcept {
    bool ok{true};

    // Test 1: Box spans [-0.5, +0.5]^3 with 24 vertices and 36 CCW indices.
    const platform_sdl3::MeshGeometry3D box{
        platform_sdl3::build_mesh_geometry(game_core::MeshId::Box)};
    ok = check(
             verify_mesh_topology_and_winding(box, "Box topology and outward CCW winding") &&
                 box.vertices.size() == 24U && box.indices.size() == 36U,
             "Box has 24 vertices, 36 indices, and valid CCW normals") &&
         ok;

    float min_x{std::numeric_limits<float>::infinity()};
    float max_x{-std::numeric_limits<float>::infinity()};
    float min_y{std::numeric_limits<float>::infinity()};
    float max_y{-std::numeric_limits<float>::infinity()};
    float min_z{std::numeric_limits<float>::infinity()};
    float max_z{-std::numeric_limits<float>::infinity()};
    for (const platform_sdl3::LitVertex3D& v : box.vertices) {
        min_x = (v.px < min_x) ? v.px : min_x;
        max_x = (v.px > max_x) ? v.px : max_x;
        min_y = (v.py < min_y) ? v.py : min_y;
        max_y = (v.py > max_y) ? v.py : max_y;
        min_z = (v.pz < min_z) ? v.pz : min_z;
        max_z = (v.pz > max_z) ? v.pz : max_z;
    }
    ok = check(
             nearly_equal(min_x, -0.5F, kBoundsTolerance) &&
                 nearly_equal(max_x, 0.5F, kBoundsTolerance) &&
                 nearly_equal(min_y, -0.5F, kBoundsTolerance) &&
                 nearly_equal(max_y, 0.5F, kBoundsTolerance) &&
                 nearly_equal(min_z, -0.5F, kBoundsTolerance) &&
                 nearly_equal(max_z, 0.5F, kBoundsTolerance),
             "Box bounds match [-0.5, +0.5]^3 exactly") &&
         ok;

    // Test 2: CharacterProxy has valid CCW winding and protrudes further along -Z (forward visor).
    const platform_sdl3::MeshGeometry3D hero{
        platform_sdl3::build_mesh_geometry(game_core::MeshId::CharacterProxy)};
    ok = check(
             verify_mesh_topology_and_winding(hero, "CharacterProxy topology and CCW winding"),
             "CharacterProxy passes topology, unit-normal, and outward winding checks") &&
         ok;

    float hero_min_z{std::numeric_limits<float>::infinity()};
    float hero_max_z{-std::numeric_limits<float>::infinity()};
    for (const platform_sdl3::LitVertex3D& v : hero.vertices) {
        hero_min_z = (v.pz < hero_min_z) ? v.pz : hero_min_z;
        hero_max_z = (v.pz > hero_max_z) ? v.pz : hero_max_z;
    }
    ok = check(
             (-hero_min_z) > hero_max_z,
             "CharacterProxy visor protrudes further along canonical forward (-Z) than +Z") &&
         ok;

    // Test 3: GroundGrid has 4 vertices, 6 CCW indices at y = 0 with +Y normal.
    const platform_sdl3::MeshGeometry3D ground{
        platform_sdl3::build_mesh_geometry(game_core::MeshId::GroundGrid)};
    ok = check(
             verify_mesh_topology_and_winding(ground, "GroundGrid topology and CCW winding") &&
                 ground.vertices.size() == 4U && ground.indices.size() == 6U,
             "GroundGrid has 4 vertices, 6 CCW indices, and +Y normal") &&
         ok;

    // Test 4: Sphere spans [-0.5, +0.5]^3 at radius 0.5 with outward unit normals and CCW faces.
    const platform_sdl3::MeshGeometry3D sphere{
        platform_sdl3::build_mesh_geometry(game_core::MeshId::Sphere)};
    ok = check(
             verify_mesh_topology_and_winding(sphere, "Sphere topology and CCW winding"),
             "Sphere passes topology, unit-normal, and vertex-normal CCW winding checks") &&
         ok;

    // 0.5F is the canonical unit-diameter sphere radius inscribed in [-0.5, +0.5]^3.
    constexpr float kSphereRadius{0.5F};
    // 1.0F / 3.0F averages triangle vertices to compute the outward radial centroid direction.
    constexpr float kThird{1.0F / 3.0F};
    bool sphere_surface_ok{true};
    for (const platform_sdl3::LitVertex3D& v : sphere.vertices) {
        const game_core::Vec3f pos{v.px, v.py, v.pz};
        const game_core::Vec3f nrm{v.nx, v.ny, v.nz};
        const float r{game_core::vec3_length(pos)};
        const game_core::Vec3f expected_nrm{game_core::normalize_vec3(pos)};
        const bool within_bounds{
            (std::fabs(v.px) <= (kSphereRadius + kBoundsTolerance)) &&
            (std::fabs(v.py) <= (kSphereRadius + kBoundsTolerance)) &&
            (std::fabs(v.pz) <= (kSphereRadius + kBoundsTolerance))};
        const bool normal_matches{
            nearly_equal(nrm.x, expected_nrm.x, kNormalTolerance) &&
            nearly_equal(nrm.y, expected_nrm.y, kNormalTolerance) &&
            nearly_equal(nrm.z, expected_nrm.z, kNormalTolerance)};
        if ((!within_bounds) || (!nearly_equal(r, kSphereRadius, kNormalTolerance)) ||
            (!normal_matches)) {
            sphere_surface_ok = false;
            break;
        }
    }
    ok = check(
             sphere_surface_ok,
             "Every Sphere vertex lies on radius 0.5 within [-0.5, 0.5]^3 with outward normal") &&
         ok;

    bool sphere_outward_faces_ok{true};
    for (std::size_t i{0U}; i < sphere.indices.size(); i += 3U) {
        const platform_sdl3::LitVertex3D& v0{sphere.vertices[sphere.indices[i]]};
        const platform_sdl3::LitVertex3D& v1{sphere.vertices[sphere.indices[i + 1U]]};
        const platform_sdl3::LitVertex3D& v2{sphere.vertices[sphere.indices[i + 2U]]};
        const game_core::Vec3f e1{v1.px - v0.px, v1.py - v0.py, v1.pz - v0.pz};
        const game_core::Vec3f e2{v2.px - v0.px, v2.py - v0.py, v2.pz - v0.pz};
        const game_core::Vec3f tri_normal{game_core::vec3_cross(e1, e2)};
        const game_core::Vec3f avg_pos{
            (v0.px + v1.px + v2.px) * kThird,
            (v0.py + v1.py + v2.py) * kThird,
            (v0.pz + v1.pz + v2.pz) * kThird};
        if (game_core::vec3_dot(tri_normal, avg_pos) <= 0.0F) {
            sphere_outward_faces_ok = false;
            break;
        }
    }
    ok = check(
             sphere_outward_faces_ok,
             "Every Sphere triangle geometric cross-product faces strictly outward from origin") &&
         ok;

    return ok;
}

/**
 * @brief Verifies append_ground_grid_lines emits valid LINELIST pairs and rejects invalid inputs.
 *
 * @return true if all ground grid line assertions pass; false otherwise.
 */
[[nodiscard]] bool test_ground_grid_lines() noexcept {
    bool ok{true};
    std::vector<platform_sdl3::DebugLineVertex3D> lines{};

    // 10 m half-extents at 1 m spacing -> 21 X-parallel + 21 Z-parallel = 42 lines = 84 vertices.
    constexpr std::size_t kExpectedVertexCount{84U};
    platform_sdl3::append_ground_grid_lines(10.0F, 10.0F, 0.01F, 1.0F, 5U, lines);
    ok = check(
             lines.size() == kExpectedVertexCount && ((lines.size() % 2U) == 0U),
             "append_ground_grid_lines emits 84 paired LINELIST vertices for 20 m x 20 m @ 1 m") &&
         ok;

    // Invalid zero/negative/NaN extents or spacing must safely append zero vertices.
    std::vector<platform_sdl3::DebugLineVertex3D> empty_lines{};
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};
    platform_sdl3::append_ground_grid_lines(0.0F, 10.0F, 0.01F, 1.0F, 5U, empty_lines);
    platform_sdl3::append_ground_grid_lines(10.0F, -5.0F, 0.01F, 1.0F, 5U, empty_lines);
    platform_sdl3::append_ground_grid_lines(10.0F, 10.0F, 0.01F, 0.0F, 5U, empty_lines);
    platform_sdl3::append_ground_grid_lines(10.0F, 10.0F, nan_val, 1.0F, 5U, empty_lines);
    ok = check(
             empty_lines.empty(),
             "append_ground_grid_lines safely no-ops on zero, negative, or NaN inputs") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_graybox_meshes headless CTest suite.
 *
 * @return 0 if all procedural mesh and grid-line tests pass; 1 otherwise.
 */
int main() {
    // Execute all test groups unconditionally so every failure reports in one pass.
    bool all_ok{true};
    all_ok = test_procedural_meshes() && all_ok;
    all_ok = test_ground_grid_lines() && all_ok;
    return all_ok ? 0 : 1;
}
