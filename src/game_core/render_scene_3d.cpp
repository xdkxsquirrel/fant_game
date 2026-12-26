#include "render_scene_3d.hpp"

#include <iterator>

namespace game_core {

namespace {

// A 3D axis-aligned box has exactly 12 edges (4 bottom, 4 top, 4 vertical corners).
constexpr std::size_t kAabbEdgeCount{12U};

/**
 * @brief Constructs all 12 wireframe edge line segments for a validated Aabb3D.
 *
 * @param box Validated axis-aligned 3D bounding box.
 * @param color Unlit RGBA line color assigned to every edge.
 * @return Fixed-size array of 12 DebugLineCommand edges outlining box.
 */
[[nodiscard]] std::array<DebugLineCommand, kAabbEdgeCount> build_aabb_edges(
    const Aabb3D& box,
    const ColorRgba& color) noexcept {
    // Compute the 8 corner points of the AABB grouped into bottom (min.y) and top (max.y) rings.
    const Vec3f b00{box.min.x, box.min.y, box.min.z};
    const Vec3f b10{box.max.x, box.min.y, box.min.z};
    const Vec3f b11{box.max.x, box.min.y, box.max.z};
    const Vec3f b01{box.min.x, box.min.y, box.max.z};

    const Vec3f t00{box.min.x, box.max.y, box.min.z};
    const Vec3f t10{box.max.x, box.max.y, box.min.z};
    const Vec3f t11{box.max.x, box.max.y, box.max.z};
    const Vec3f t01{box.min.x, box.max.y, box.max.z};

    // Assemble 4 bottom edges, 4 top edges, and 4 vertical edges connecting bottom to top.
    return std::array<DebugLineCommand, kAabbEdgeCount>{{
        DebugLineCommand{b00, b10, color},
        DebugLineCommand{b10, b11, color},
        DebugLineCommand{b11, b01, color},
        DebugLineCommand{b01, b00, color},
        DebugLineCommand{t00, t10, color},
        DebugLineCommand{t10, t11, color},
        DebugLineCommand{t11, t01, color},
        DebugLineCommand{t01, t00, color},
        DebugLineCommand{b00, t00, color},
        DebugLineCommand{b10, t10, color},
        DebugLineCommand{b11, t11, color},
        DebugLineCommand{b01, t01, color}}};
}

}  // namespace

/**
 * @brief Validates that a CameraState3D yields valid right-handed view and [0, 1] projection math.
 *
 * @param camera Camera state to validate.
 * @return ErrorCode::Ok if view and projection matrices can be formed cleanly;
 *         ErrorCode::InvalidArgument otherwise.
 */
ErrorCode validate_camera_state_3d(const CameraState3D& camera) noexcept {
    // Verify eye, target, and up are finite and form a non-degenerate right-handed view basis.
    if (!mat4_look_at_rh(camera.eye, camera.target, camera.up).has_value()) {
        return ErrorCode::InvalidArgument;
    }

    // Verify FOV, aspect ratio, and near/far clip bounds form a valid [0, 1] perspective matrix.
    if (!mat4_perspective_rh_zo(
             camera.fov_y_radians,
             camera.aspect_ratio,
             camera.near_z,
             camera.far_z)
             .has_value()) {
        return ErrorCode::InvalidArgument;
    }

    return ErrorCode::Ok;
}

/**
 * @brief Resets active mesh and debug-line counts to zero and restores default camera/light.
 */
void RenderScene3D::clear() noexcept {
    // Restore default camera/lighting and reset counts in O(1) without touching backing arrays.
    camera_ = CameraState3D{};
    light_ = DirectionalLight3D{};
    mesh_count_ = 0U;
    line_count_ = 0U;
}

/**
 * @brief Replaces the active frame's 3D camera parameters.
 *
 * @param camera Camera view and perspective configuration for the current frame.
 */
void RenderScene3D::set_camera(const CameraState3D& camera) noexcept {
    camera_ = camera;
}

/**
 * @brief Returns a read-only reference to the active frame's 3D camera parameters.
 *
 * @return Const reference to the stored CameraState3D.
 */
const CameraState3D& RenderScene3D::camera() const noexcept {
    return camera_;
}

/**
 * @brief Replaces the active frame's directional sun, ambient, and clear color settings.
 *
 * @param light Directional lighting configuration for the current frame.
 */
void RenderScene3D::set_light(const DirectionalLight3D& light) noexcept {
    light_ = light;
}

/**
 * @brief Returns a read-only reference to the active frame's directional lighting settings.
 *
 * @return Const reference to the stored DirectionalLight3D.
 */
const DirectionalLight3D& RenderScene3D::light() const noexcept {
    return light_;
}

/**
 * @brief Appends a solid 3D mesh draw command if capacity remains.
 *
 * @param command Mesh draw command to copy into the next available slot.
 * @return ErrorCode::Ok on success, or ErrorCode::BufferFull when mesh storage is full.
 */
ErrorCode RenderScene3D::push_mesh(const DrawMeshCommand& command) noexcept {
    // Reject writes once fixed capacity is reached so memory usage remains strictly bounded.
    if (mesh_count_ >= kMaxMeshCommands) {
        return ErrorCode::BufferFull;
    }

    // Store via iterator offset to satisfy MISRA/clang-tidy bounds checks under -fno-exceptions.
    const auto slot{std::next(meshes_.begin(), static_cast<std::ptrdiff_t>(mesh_count_))};
    *slot = command;
    ++mesh_count_;
    return ErrorCode::Ok;
}

/**
 * @brief Appends a 3D debug line segment if capacity remains.
 *
 * @param command Debug line segment to copy into the next available slot.
 * @return ErrorCode::Ok on success, or ErrorCode::BufferFull when debug-line storage is full.
 */
ErrorCode RenderScene3D::push_line(const DebugLineCommand& command) noexcept {
    // Reject writes once fixed debug-line capacity is exhausted.
    if (line_count_ >= kMaxDebugLines) {
        return ErrorCode::BufferFull;
    }

    // Store via iterator offset to avoid unchecked operator[] container indexing.
    const auto slot{std::next(lines_.begin(), static_cast<std::ptrdiff_t>(line_count_))};
    *slot = command;
    ++line_count_;
    return ErrorCode::Ok;
}

/**
 * @brief Atomically appends all 12 wireframe edges of a valid Aabb3D in a single color.
 *
 * @param box Axis-aligned 3D bounding box to outline.
 * @param color Unlit RGBA line color applied to all 12 edges.
 * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument if !aabb_is_valid(box), or
 *         ErrorCode::BufferFull if fewer than 12 line slots remain.
 */
ErrorCode RenderScene3D::push_aabb_wireframe(
    const Aabb3D& box,
    const ColorRgba& color) noexcept {
    // Reject non-finite or inverted bounding boxes before consuming any buffer slots.
    if (!aabb_is_valid(box)) {
        return ErrorCode::InvalidArgument;
    }

    // Verify all 12 edges fit upfront using overflow-safe subtraction so overflow stays atomic.
    if ((line_count_ > kMaxDebugLines) || ((kMaxDebugLines - line_count_) < kAabbEdgeCount)) {
        return ErrorCode::BufferFull;
    }

    // Push all 12 verified edges sequentially into the debug line buffer.
    const std::array<DebugLineCommand, kAabbEdgeCount> edges{build_aabb_edges(box, color)};
    for (const DebugLineCommand& edge : edges) {
        const ErrorCode status{push_line(edge)};
        // Defensively propagate any unexpected push failure immediately.
        if (status != ErrorCode::Ok) {
            return status;
        }
    }

    return ErrorCode::Ok;
}

/**
 * @brief Returns the number of active solid mesh draw commands stored in this scene.
 *
 * @return Active mesh count in [0, kMaxMeshCommands].
 */
std::size_t RenderScene3D::mesh_count() const noexcept {
    return mesh_count_;
}

/**
 * @brief Returns the number of active 3D debug line segments stored in this scene.
 *
 * @return Active debug line count in [0, kMaxDebugLines].
 */
std::size_t RenderScene3D::line_count() const noexcept {
    return line_count_;
}

/**
 * @brief Retrieves a copy of the mesh draw command at index with full bounds checking.
 *
 * @param index Zero-based index into active mesh commands.
 * @return Copy of DrawMeshCommand if index < mesh_count(); std::nullopt otherwise.
 */
std::optional<DrawMeshCommand> RenderScene3D::get_mesh(const std::size_t index) const noexcept {
    // Reject indices at or past active count (and defensively past fixed capacity).
    if ((index >= mesh_count_) || (index >= kMaxMeshCommands)) {
        return std::nullopt;
    }

    // Read verified in-bounds slot via iterator offset without throwing exceptions.
    const auto slot{std::next(meshes_.cbegin(), static_cast<std::ptrdiff_t>(index))};
    return *slot;
}

/**
 * @brief Retrieves a copy of the debug line segment at index with full bounds checking.
 *
 * @param index Zero-based index into active debug line commands.
 * @return Copy of DebugLineCommand if index < line_count(); std::nullopt otherwise.
 */
std::optional<DebugLineCommand> RenderScene3D::get_line(const std::size_t index) const noexcept {
    // Reject indices at or past active count (and defensively past fixed capacity).
    if ((index >= line_count_) || (index >= kMaxDebugLines)) {
        return std::nullopt;
    }

    // Read verified in-bounds slot via iterator offset without throwing exceptions.
    const auto slot{std::next(lines_.cbegin(), static_cast<std::ptrdiff_t>(index))};
    return *slot;
}

}  // namespace game_core
