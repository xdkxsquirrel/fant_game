#ifndef FANT_GAME_GAME_CORE_RENDER_SCENE_3D_HPP
#define FANT_GAME_GAME_CORE_RENDER_SCENE_3D_HPP

#include "math_3d.hpp"
#include "types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace game_core {

/**
 * @brief Built-in procedural graybox mesh identifiers emitted by game_core for 3D rendering.
 *
 * Uses std::uint8_t for compact fixed-width storage across the game_core/platform_sdl3 boundary.
 */
enum class MeshId : std::uint8_t {
    Box = 0U,            ///< Unit cube [-0.5, 0.5]^3 scaled via Transform3D::scale.
    CharacterProxy = 1U, ///< Upright character body with forward-facing visor along -Z.
    GroundGrid = 2U,     ///< Unit horizontal ground quad rendered with meter-scale grid lines.
    Sphere = 3U          ///< Unit-diameter UV sphere (radius 0.5) inscribed in [-0.5, 0.5]^3.
};

/**
 * @brief Platform-agnostic 3D camera parameters for view and [0, 1] perspective projection.
 */
struct CameraState3D {
    // (0, 4, 8) places the default camera behind (+Z) and elevated above (+Y) the origin.
    Vec3f eye{0.0F, 4.0F, 8.0F};
    // (0, 1, 0) aims the default camera at torso height above the ground plane.
    Vec3f target{0.0F, 1.0F, 0.0F};
    // (0, 1, 0) matches the canonical right-handed Y-up world orientation.
    Vec3f up{0.0F, 1.0F, 0.0F};
    // 60 degrees is a standard third-person 3D MMO vertical field of view.
    float fov_y_radians{60.0F * kDegToRad};
    // 16:9 matches the default 1280x720 HD viewport aspect ratio.
    float aspect_ratio{16.0F / 9.0F};
    // 0.1 m near clip prevents close-object clipping without hurting D32_FLOAT depth precision.
    float near_z{0.1F};
    // 250 m draw distance covers the 60 m x 60 m graybox arena with generous sightline margin.
    float far_z{250.0F};
};

/**
 * @brief Directional sunlight, ambient fill, and viewport clear parameters for graybox 3D shading.
 */
struct DirectionalLight3D {
    // Angled overhead sun vector (-0.45, -0.80, -0.39) lights top and two side faces distinctly.
    Vec3f direction{-0.45F, -0.80F, -0.39F};
    // Warm sunlit white (255, 248, 235, 255) provides natural contrast on graybox geometry.
    ColorRgba sun_color{255U, 248U, 235U, 255U};
    // Cool slate-blue sky fill (64, 78, 102, 255) keeps shadowed faces readable.
    ColorRgba ambient_color{64U, 78U, 102U, 255U};
    // Deep twilight slate (28, 36, 52, 255) separates foreground silhouettes cleanly from sky.
    ColorRgba clear_color{28U, 36U, 52U, 255U};
    // 0.35F ambient weight balances shadow readability against directional face contrast.
    float ambient_strength{0.35F};
};

/**
 * @brief Flat, trivially copyable 3D solid mesh draw command emitted by game_core.
 */
struct DrawMeshCommand {
    MeshId mesh_id{MeshId::Box};               ///< Procedural mesh primitive to draw.
    Transform3D transform{};                   ///< World-space T * Ry * Rx * S transform.
    // Neutral light gray (200, 200, 200, 255) provides an immediately visible default tint.
    ColorRgba color{200U, 200U, 200U, 255U};   ///< Solid RGBA tint applied during shading.
};

/**
 * @brief Flat, trivially copyable 3D debug line segment emitted for wireframes, rays, and hitboxes.
 */
struct DebugLineCommand {
    Vec3f start{0.0F, 0.0F, 0.0F};             ///< World-space line start point in meters.
    Vec3f end{0.0F, 0.0F, 0.0F};               ///< World-space line end point in meters.
    // Bright yellow (255, 255, 0, 255) stands out crisply against dark slate graybox surfaces.
    ColorRgba color{255U, 255U, 0U, 255U};     ///< Unlit RGBA color of the debug segment.
};

/**
 * @brief Validates that a CameraState3D yields valid right-handed view and [0, 1] projection math.
 *
 * @param camera Camera state to validate.
 * @return ErrorCode::Ok if eye/target/up are finite and non-degenerate and FOV/aspect/near/far
 *         satisfy projection bounds; ErrorCode::InvalidArgument otherwise.
 */
[[nodiscard]] ErrorCode validate_camera_state_3d(const CameraState3D& camera) noexcept;

/**
 * @brief Caller-owned, fixed-capacity 3D render scene buffer with zero heap allocation.
 *
 * Stores camera/lighting state plus bounded std::array streams of solid mesh commands and
 * 3D debug line segments so game_core stays trivially copyable and strictly isolated from SDL_GPU.
 */
class RenderScene3D {
public:
    // 256U solid mesh commands comfortably cover the ground, static arena blocks, player proxy,
    // and future combat entities/projectiles without requiring dynamic memory allocation.
    static constexpr std::size_t kMaxMeshCommands{256U};

    // 512U debug line segments support arena perimeters, facing rays, AABB wireframes (12 lines
    // each), and future combat hitbox/AoE telegraph overlays in fixed stack storage.
    static constexpr std::size_t kMaxDebugLines{512U};

    /**
     * @brief Resets active mesh and debug-line counts to zero and restores default camera/light.
     */
    void clear() noexcept;

    /**
     * @brief Replaces the active frame's 3D camera parameters.
     *
     * @param camera Camera view and perspective configuration for the current frame.
     */
    void set_camera(const CameraState3D& camera) noexcept;

    /**
     * @brief Returns a read-only reference to the active frame's 3D camera parameters.
     *
     * @return Const reference to the stored CameraState3D.
     */
    [[nodiscard]] const CameraState3D& camera() const noexcept;

    /**
     * @brief Replaces the active frame's directional sun, ambient, and clear color settings.
     *
     * @param light Directional lighting configuration for the current frame.
     */
    void set_light(const DirectionalLight3D& light) noexcept;

    /**
     * @brief Returns a read-only reference to the active frame's directional lighting settings.
     *
     * @return Const reference to the stored DirectionalLight3D.
     */
    [[nodiscard]] const DirectionalLight3D& light() const noexcept;

    /**
     * @brief Appends a solid 3D mesh draw command if capacity remains.
     *
     * @param command Mesh draw command to copy into the next available slot.
     * @return ErrorCode::Ok on success, or ErrorCode::BufferFull when mesh_count() == mesh_capacity().
     */
    [[nodiscard]] ErrorCode push_mesh(const DrawMeshCommand& command) noexcept;

    /**
     * @brief Appends a 3D debug line segment if capacity remains.
     *
     * @param command Debug line segment to copy into the next available slot.
     * @return ErrorCode::Ok on success, or ErrorCode::BufferFull when line_count() == line_capacity().
     */
    [[nodiscard]] ErrorCode push_line(const DebugLineCommand& command) noexcept;

    /**
     * @brief Atomically appends all 12 wireframe edges of a valid Aabb3D in a single color.
     *
     * Checks both AABB validity and remaining capacity (>= 12 slots) before writing any edges
     * so overflow never leaves partial wireframe geometry in the buffer.
     *
     * @param box Axis-aligned 3D bounding box to outline.
     * @param color Unlit RGBA line color applied to all 12 edges.
     * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument if !aabb_is_valid(box), or
     *         ErrorCode::BufferFull if fewer than 12 line slots remain.
     */
    [[nodiscard]] ErrorCode push_aabb_wireframe(
        const Aabb3D& box,
        const ColorRgba& color) noexcept;

    /**
     * @brief Returns the number of active solid mesh draw commands stored in this scene.
     *
     * @return Active mesh count in [0, kMaxMeshCommands].
     */
    [[nodiscard]] std::size_t mesh_count() const noexcept;

    /**
     * @brief Returns the compile-time maximum number of solid mesh commands supported.
     *
     * @return Fixed mesh buffer capacity (kMaxMeshCommands).
     */
    [[nodiscard]] constexpr std::size_t mesh_capacity() const noexcept { return kMaxMeshCommands; }

    /**
     * @brief Returns the number of active 3D debug line segments stored in this scene.
     *
     * @return Active debug line count in [0, kMaxDebugLines].
     */
    [[nodiscard]] std::size_t line_count() const noexcept;

    /**
     * @brief Returns the compile-time maximum number of 3D debug line segments supported.
     *
     * @return Fixed debug line buffer capacity (kMaxDebugLines).
     */
    [[nodiscard]] constexpr std::size_t line_capacity() const noexcept { return kMaxDebugLines; }

    /**
     * @brief Retrieves a copy of the mesh draw command at index with full bounds checking.
     *
     * @param index Zero-based index into active mesh commands.
     * @return Copy of DrawMeshCommand if index < mesh_count(); std::nullopt otherwise.
     */
    [[nodiscard]] std::optional<DrawMeshCommand> get_mesh(std::size_t index) const noexcept;

    /**
     * @brief Retrieves a copy of the debug line segment at index with full bounds checking.
     *
     * @param index Zero-based index into active debug line commands.
     * @return Copy of DebugLineCommand if index < line_count(); std::nullopt otherwise.
     */
    [[nodiscard]] std::optional<DebugLineCommand> get_line(std::size_t index) const noexcept;

private:
    CameraState3D camera_{};                                       ///< Active frame camera state.
    DirectionalLight3D light_{};                                   ///< Active frame light state.
    std::array<DrawMeshCommand, kMaxMeshCommands> meshes_{};       ///< Fixed-size mesh buffer.
    std::size_t mesh_count_{0U};                                   ///< Active mesh count.
    std::array<DebugLineCommand, kMaxDebugLines> lines_{};         ///< Fixed-size debug line buffer.
    std::size_t line_count_{0U};                                   ///< Active debug line count.
};

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_RENDER_SCENE_3D_HPP
