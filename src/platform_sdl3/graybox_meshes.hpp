#ifndef FANT_GAME_PLATFORM_SDL3_GRAYBOX_MESHES_HPP
#define FANT_GAME_PLATFORM_SDL3_GRAYBOX_MESHES_HPP

#include "render_scene_3d.hpp"

#include <cstdint>
#include <vector>

namespace platform_sdl3 {

/**
 * @brief Interleaved vertex format for directional + hemisphere lit 3D graybox meshes.
 *
 * Matches the built-in graybox HLSL vertex shader inputs: TEXCOORD0 (float3 position at offset 0)
 * and TEXCOORD1 (float3 unit normal at offset 12), totaling 24 tightly packed bytes.
 */
struct LitVertex3D {
    float px{0.0F};  ///< Local-space X position.
    float py{0.0F};  ///< Local-space Y position.
    float pz{0.0F};  ///< Local-space Z position.
    float nx{0.0F};  ///< Outward unit normal X component.
    float ny{1.0F};  ///< Outward unit normal Y component; defaults to +Y up.
    float nz{0.0F};  ///< Outward unit normal Z component.
};

/**
 * @brief Interleaved vertex format for unlit 3D debug lines and meter-scale ground grid lines.
 *
 * Matches the built-in debug-line HLSL vertex shader inputs: TEXCOORD0 (float3 world position at
 * offset 0) and TEXCOORD1 (float4 RGBA color at offset 12), totaling 28 tightly packed bytes.
 */
struct DebugLineVertex3D {
    float px{0.0F};  ///< World-space X coordinate in meters.
    float py{0.0F};  ///< World-space Y coordinate in meters.
    float pz{0.0F};  ///< World-space Z coordinate in meters.
    float r{1.0F};   ///< Red channel in [0.0, 1.0].
    float g{1.0F};   ///< Green channel in [0.0, 1.0].
    float b{1.0F};   ///< Blue channel in [0.0, 1.0].
    float a{1.0F};   ///< Alpha channel in [0.0, 1.0].
};

// Verify tight vertex struct layouts match SDL_GPU vertex attribute offsets (0/12 bytes).
static_assert(sizeof(LitVertex3D) == 24U, "LitVertex3D must be 24 tightly packed bytes");
static_assert(sizeof(DebugLineVertex3D) == 28U, "DebugLineVertex3D must be 28 tightly packed bytes");

/**
 * @brief Indexed triangle-list CPU mesh geometry ready for upload to SDL_GPU vertex/index buffers.
 */
struct MeshGeometry3D {
    std::vector<LitVertex3D> vertices{};     ///< Interleaved position + outward unit normal data.
    std::vector<std::uint16_t> indices{};    ///< Counter-clockwise front-facing triangle indices.
};

/**
 * @brief Procedurally builds indexed CCW 3D geometry for any game_core::MeshId enumerator.
 *
 * Dispatches exhaustively over MeshId without a default branch so newly added mesh types trigger
 * compile-time diagnostics.
 *
 * @param mesh_id Procedural mesh identifier (Box, CharacterProxy, GroundGrid, or Sphere).
 * @return Populated MeshGeometry3D with outward unit normals and valid CCW triangle indices.
 */
[[nodiscard]] MeshGeometry3D build_mesh_geometry(game_core::MeshId mesh_id);

/**
 * @brief Appends meter-scale ground grid line segments (LINELIST pairs) to out_vertices.
 *
 * Emits lines spanning [-half_extent_x, +half_extent_x] and [-half_extent_z, +half_extent_z] at
 * elevation y, shading major lines (multiples of major_every) brighter than minor lines. Safely
 * no-ops when any dimension or spacing is non-finite or non-positive.
 *
 * @param half_extent_x Half-width of the grid along X in meters (> 0).
 * @param half_extent_z Half-length of the grid along Z in meters (> 0).
 * @param y World-space elevation of the grid lines in meters (e.g., ground_y + 0.01 m).
 * @param minor_spacing_meters Distance between adjacent grid lines in meters (> 0).
 * @param major_every Highlight every Nth line brighter (0 disables major highlighting).
 * @param out_vertices Destination vertex buffer receiving paired LINELIST endpoints.
 */
void append_ground_grid_lines(
    float half_extent_x,
    float half_extent_z,
    float y,
    float minor_spacing_meters,
    std::uint32_t major_every,
    std::vector<DebugLineVertex3D>& out_vertices);

}  // namespace platform_sdl3

#endif  // FANT_GAME_PLATFORM_SDL3_GRAYBOX_MESHES_HPP
