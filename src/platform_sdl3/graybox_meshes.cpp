#include "graybox_meshes.hpp"

#include "math_3d.hpp"

#include <cmath>
#include <cstddef>

namespace platform_sdl3 {

namespace {

// 0.5F defines the half-extent of canonical unit primitives spanning [-0.5, +0.5].
constexpr float kUnitHalf{0.5F};

// 12 radial segments balance clean cylinder readability against tiny vertex count for CharacterProxy.
constexpr std::uint32_t kCylinderSegments{12U};

// 0.42F cylinder radius leaves slight silhouette margin inside the [-0.5, +0.5] unit footprint.
constexpr float kCharacterBodyRadius{0.42F};

// Forward-facing visor box bounds on CharacterProxy extending to -0.58F along canonical forward (-Z)
// near head height (+0.22F to +0.38F) so facing direction is unambiguous from any orbit angle.
constexpr game_core::Vec3f kVisorMin{-0.24F, 0.22F, -0.58F};
constexpr game_core::Vec3f kVisorMax{0.24F, 0.38F, -0.20F};

// 512 maximum grid steps per half-axis guards against pathological tiny spacing blowing up RAM.
constexpr std::int32_t kMaxGridHalfSteps{512};

// Subtle slate tint for minor 1 m lines, brighter cool tint for major 5 m lines, and clear axis tint.
constexpr float kMinorGridColor[4]{0.23F, 0.28F, 0.35F, 1.0F};
constexpr float kMajorGridColor[4]{0.36F, 0.43F, 0.53F, 1.0F};
constexpr float kOriginGridColor[4]{0.48F, 0.58F, 0.72F, 1.0F};

/**
 * @brief Appends a flat-shaded CCW quad (4 vertices, 6 indices) sharing one outward unit normal.
 *
 * @param geom Target MeshGeometry3D populated in place.
 * @param v0 Bottom-left corner viewed from outside the face.
 * @param v1 Bottom-right corner viewed from outside the face.
 * @param v2 Top-right corner viewed from outside the face.
 * @param v3 Top-left corner viewed from outside the face.
 * @param normal Outward unit normal shared by all 4 corners.
 */
void append_quad(
    MeshGeometry3D& geom,
    const game_core::Vec3f& v0,
    const game_core::Vec3f& v1,
    const game_core::Vec3f& v2,
    const game_core::Vec3f& v3,
    const game_core::Vec3f& normal) {
    const auto base{static_cast<std::uint16_t>(geom.vertices.size())};
    geom.vertices.push_back(LitVertex3D{v0.x, v0.y, v0.z, normal.x, normal.y, normal.z});
    geom.vertices.push_back(LitVertex3D{v1.x, v1.y, v1.z, normal.x, normal.y, normal.z});
    geom.vertices.push_back(LitVertex3D{v2.x, v2.y, v2.z, normal.x, normal.y, normal.z});
    geom.vertices.push_back(LitVertex3D{v3.x, v3.y, v3.z, normal.x, normal.y, normal.z});

    // Split quad into two counter-clockwise front-facing triangles: (0, 1, 2) and (0, 2, 3).
    geom.indices.push_back(base);
    geom.indices.push_back(static_cast<std::uint16_t>(base + 1U));
    geom.indices.push_back(static_cast<std::uint16_t>(base + 2U));
    geom.indices.push_back(base);
    geom.indices.push_back(static_cast<std::uint16_t>(base + 2U));
    geom.indices.push_back(static_cast<std::uint16_t>(base + 3U));
}

/**
 * @brief Appends an axis-aligned 6-face flat-shaded CCW box spanning [min_pt, max_pt].
 *
 * @param geom Target MeshGeometry3D populated in place.
 * @param min_pt Minimum (x, y, z) corner of the box.
 * @param max_pt Maximum (x, y, z) corner of the box.
 */
void append_box(
    MeshGeometry3D& geom,
    const game_core::Vec3f& min_pt,
    const game_core::Vec3f& max_pt) {
    // Emit +Z (back) and -Z (front) faces with outward unit normals.
    append_quad(
        geom,
        game_core::Vec3f{min_pt.x, min_pt.y, max_pt.z},
        game_core::Vec3f{max_pt.x, min_pt.y, max_pt.z},
        game_core::Vec3f{max_pt.x, max_pt.y, max_pt.z},
        game_core::Vec3f{min_pt.x, max_pt.y, max_pt.z},
        game_core::Vec3f{0.0F, 0.0F, 1.0F});
    append_quad(
        geom,
        game_core::Vec3f{max_pt.x, min_pt.y, min_pt.z},
        game_core::Vec3f{min_pt.x, min_pt.y, min_pt.z},
        game_core::Vec3f{min_pt.x, max_pt.y, min_pt.z},
        game_core::Vec3f{max_pt.x, max_pt.y, min_pt.z},
        game_core::Vec3f{0.0F, 0.0F, -1.0F});

    // Emit +X (right) and -X (left) faces with outward unit normals.
    append_quad(
        geom,
        game_core::Vec3f{max_pt.x, min_pt.y, max_pt.z},
        game_core::Vec3f{max_pt.x, min_pt.y, min_pt.z},
        game_core::Vec3f{max_pt.x, max_pt.y, min_pt.z},
        game_core::Vec3f{max_pt.x, max_pt.y, max_pt.z},
        game_core::Vec3f{1.0F, 0.0F, 0.0F});
    append_quad(
        geom,
        game_core::Vec3f{min_pt.x, min_pt.y, min_pt.z},
        game_core::Vec3f{min_pt.x, min_pt.y, max_pt.z},
        game_core::Vec3f{min_pt.x, max_pt.y, max_pt.z},
        game_core::Vec3f{min_pt.x, max_pt.y, min_pt.z},
        game_core::Vec3f{-1.0F, 0.0F, 0.0F});

    // Emit +Y (top) and -Y (bottom) faces with outward unit normals.
    append_quad(
        geom,
        game_core::Vec3f{min_pt.x, max_pt.y, max_pt.z},
        game_core::Vec3f{max_pt.x, max_pt.y, max_pt.z},
        game_core::Vec3f{max_pt.x, max_pt.y, min_pt.z},
        game_core::Vec3f{min_pt.x, max_pt.y, min_pt.z},
        game_core::Vec3f{0.0F, 1.0F, 0.0F});
    append_quad(
        geom,
        game_core::Vec3f{min_pt.x, min_pt.y, min_pt.z},
        game_core::Vec3f{max_pt.x, min_pt.y, min_pt.z},
        game_core::Vec3f{max_pt.x, min_pt.y, max_pt.z},
        game_core::Vec3f{min_pt.x, min_pt.y, max_pt.z},
        game_core::Vec3f{0.0F, -1.0F, 0.0F});
}

/**
 * @brief Appends a 12-sided upright capped cylinder spanning [-0.5, +0.5] on Y with outward normals.
 *
 * @param geom Target MeshGeometry3D populated in place.
 * @param radius Horizontal radius of the cylinder body.
 */
void append_upright_cylinder(MeshGeometry3D& geom, const float radius) {
    const float angle_step{game_core::kTwoPi / static_cast<float>(kCylinderSegments)};

    // Emit flat-shaded side quads and top/bottom fan triangles around all radial segments.
    for (std::uint32_t i{0U}; i < kCylinderSegments; ++i) {
        const float a0{static_cast<float>(i) * angle_step};
        const float a1{static_cast<float>(i + 1U) * angle_step};
        const float a_mid{a0 + (angle_step * kUnitHalf)};

        const float x0{radius * std::cos(a0)};
        const float z0{radius * std::sin(a0)};
        const float x1{radius * std::cos(a1)};
        const float z1{radius * std::sin(a1)};

        // Outward radial unit normal at the midpoint of this side facet.
        const game_core::Vec3f side_normal{std::cos(a_mid), 0.0F, std::sin(a_mid)};
        append_quad(
            geom,
            game_core::Vec3f{x1, -kUnitHalf, z1},
            game_core::Vec3f{x0, -kUnitHalf, z0},
            game_core::Vec3f{x0, kUnitHalf, z0},
            game_core::Vec3f{x1, kUnitHalf, z1},
            side_normal);

        // Emit CCW top cap triangle (+Y normal): center -> (x1, z1) -> (x0, z0).
        const auto top_base{static_cast<std::uint16_t>(geom.vertices.size())};
        geom.vertices.push_back(LitVertex3D{0.0F, kUnitHalf, 0.0F, 0.0F, 1.0F, 0.0F});
        geom.vertices.push_back(LitVertex3D{x1, kUnitHalf, z1, 0.0F, 1.0F, 0.0F});
        geom.vertices.push_back(LitVertex3D{x0, kUnitHalf, z0, 0.0F, 1.0F, 0.0F});
        geom.indices.push_back(top_base);
        geom.indices.push_back(static_cast<std::uint16_t>(top_base + 1U));
        geom.indices.push_back(static_cast<std::uint16_t>(top_base + 2U));

        // Emit CCW bottom cap triangle (-Y normal): center -> (x0, z0) -> (x1, z1).
        const auto bot_base{static_cast<std::uint16_t>(geom.vertices.size())};
        geom.vertices.push_back(LitVertex3D{0.0F, -kUnitHalf, 0.0F, 0.0F, -1.0F, 0.0F});
        geom.vertices.push_back(LitVertex3D{x0, -kUnitHalf, z0, 0.0F, -1.0F, 0.0F});
        geom.vertices.push_back(LitVertex3D{x1, -kUnitHalf, z1, 0.0F, -1.0F, 0.0F});
        geom.indices.push_back(bot_base);
        geom.indices.push_back(static_cast<std::uint16_t>(bot_base + 1U));
        geom.indices.push_back(static_cast<std::uint16_t>(bot_base + 2U));
    }
}

/**
 * @brief Selects RGBA grid line color according to whether index is origin, major, or minor.
 *
 * @param line_index Signed grid step index relative to world origin.
 * @param major_every Major line interval (0 disables major highlighting).
 * @return Pointer to a 4-float RGBA color array.
 */
[[nodiscard]] const float* select_grid_color(
    const std::int32_t line_index,
    const std::uint32_t major_every) noexcept {
    // Highlight the X=0 and Z=0 world origin axes brightest for immediate spatial orientation.
    if (line_index == 0) {
        return kOriginGridColor;
    }

    // Highlight every Nth grid line brighter so 5 m distance increments read effortlessly.
    if (major_every > 0U) {
        const std::uint32_t abs_index{
            static_cast<std::uint32_t>((line_index < 0) ? -line_index : line_index)};
        if ((abs_index % major_every) == 0U) {
            return kMajorGridColor;
        }
    }

    return kMinorGridColor;
}

}  // namespace

/**
 * @brief Procedurally builds indexed CCW 3D geometry for any game_core::MeshId enumerator.
 *
 * @param mesh_id Procedural mesh identifier (Box, CharacterProxy, or GroundGrid).
 * @return Populated MeshGeometry3D with outward unit normals and valid CCW triangle indices.
 */
MeshGeometry3D build_mesh_geometry(const game_core::MeshId mesh_id) {
    MeshGeometry3D geom{};

    // Dispatch exhaustively across MeshId without a default branch so unhandled IDs fail compile.
    switch (mesh_id) {
        case game_core::MeshId::Box:
            // Unit cube spanning [-0.5, +0.5]^3 (24 flat-shaded vertices, 36 CCW indices).
            append_box(
                geom,
                game_core::Vec3f{-kUnitHalf, -kUnitHalf, -kUnitHalf},
                game_core::Vec3f{kUnitHalf, kUnitHalf, kUnitHalf});
            break;

        case game_core::MeshId::CharacterProxy:
            // Upright 12-sided body cylinder plus protruding -Z forward visor for clear facing.
            append_upright_cylinder(geom, kCharacterBodyRadius);
            append_box(geom, kVisorMin, kVisorMax);
            break;

        case game_core::MeshId::GroundGrid:
            // Unit horizontal ground quad at y = 0 facing +Y (4 vertices, 6 CCW indices).
            append_quad(
                geom,
                game_core::Vec3f{-kUnitHalf, 0.0F, kUnitHalf},
                game_core::Vec3f{kUnitHalf, 0.0F, kUnitHalf},
                game_core::Vec3f{kUnitHalf, 0.0F, -kUnitHalf},
                game_core::Vec3f{-kUnitHalf, 0.0F, -kUnitHalf},
                game_core::Vec3f{0.0F, 1.0F, 0.0F});
            break;
    }

    return geom;
}

/**
 * @brief Appends meter-scale ground grid line segments (LINELIST pairs) to out_vertices.
 *
 * @param half_extent_x Half-width of the grid along X in meters (> 0).
 * @param half_extent_z Half-length of the grid along Z in meters (> 0).
 * @param y World-space elevation of the grid lines in meters (e.g., ground_y + 0.01 m).
 * @param minor_spacing_meters Distance between adjacent grid lines in meters (> 0).
 * @param major_every Highlight every Nth line brighter (0 disables major highlighting).
 * @param out_vertices Destination vertex buffer receiving paired LINELIST endpoints.
 */
void append_ground_grid_lines(
    const float half_extent_x,
    const float half_extent_z,
    const float y,
    const float minor_spacing_meters,
    const std::uint32_t major_every,
    std::vector<DebugLineVertex3D>& out_vertices) {
    // Reject non-finite or non-positive extents/spacing without mutating out_vertices.
    if ((!std::isfinite(half_extent_x)) || (!std::isfinite(half_extent_z)) || (!std::isfinite(y)) ||
        (!std::isfinite(minor_spacing_meters)) || (half_extent_x <= 0.0F) ||
        (half_extent_z <= 0.0F) || (minor_spacing_meters <= 0.0F)) {
        return;
    }

    // Clamp line step counts to prevent memory exhaustion on tiny spacing inputs.
    const float raw_steps_x{std::floor(half_extent_x / minor_spacing_meters)};
    const float raw_steps_z{std::floor(half_extent_z / minor_spacing_meters)};
    if ((!std::isfinite(raw_steps_x)) || (!std::isfinite(raw_steps_z))) {
        return;
    }
    const std::int32_t steps_x{
        (raw_steps_x > static_cast<float>(kMaxGridHalfSteps))
            ? kMaxGridHalfSteps
            : static_cast<std::int32_t>(raw_steps_x)};
    const std::int32_t steps_z{
        (raw_steps_z > static_cast<float>(kMaxGridHalfSteps))
            ? kMaxGridHalfSteps
            : static_cast<std::int32_t>(raw_steps_z)};

    // Emit lines parallel to the Z axis across [-steps_x, +steps_x].
    for (std::int32_t ix{-steps_x}; ix <= steps_x; ++ix) {
        const float x{static_cast<float>(ix) * minor_spacing_meters};
        const float* const c{select_grid_color(ix, major_every)};
        out_vertices.push_back(DebugLineVertex3D{x, y, -half_extent_z, c[0], c[1], c[2], c[3]});
        out_vertices.push_back(DebugLineVertex3D{x, y, half_extent_z, c[0], c[1], c[2], c[3]});
    }

    // Emit lines parallel to the X axis across [-steps_z, +steps_z].
    for (std::int32_t iz{-steps_z}; iz <= steps_z; ++iz) {
        const float z{static_cast<float>(iz) * minor_spacing_meters};
        const float* const c{select_grid_color(iz, major_every)};
        out_vertices.push_back(DebugLineVertex3D{-half_extent_x, y, z, c[0], c[1], c[2], c[3]});
        out_vertices.push_back(DebugLineVertex3D{half_extent_x, y, z, c[0], c[1], c[2], c[3]});
    }
}

}  // namespace platform_sdl3
