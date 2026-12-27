#include "render_scene_3d.hpp"

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <type_traits>

// Compile-time contract checks ensuring every 3D scene transport type is trivially copyable.
static_assert(
    std::is_trivially_copyable_v<game_core::CameraState3D>,
    "CameraState3D must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::DirectionalLight3D>,
    "DirectionalLight3D must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::DrawMeshCommand>,
    "DrawMeshCommand must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::DebugLineCommand>,
    "DebugLineCommand must be trivially copyable");
static_assert(
    std::is_trivially_copyable_v<game_core::RenderScene3D>,
    "RenderScene3D must be trivially copyable");

namespace {

// 1.0e-5F tolerance accommodates single-precision float comparisons on stored transforms.
constexpr float kTolerance{1.0e-5F};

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
    // Emit a failure line immediately so CTest pinpoints the broken invariant.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies validate_camera_state_3d accepts default camera and rejects invalid cases.
 *
 * @return true if all camera validation tests pass; false otherwise.
 */
[[nodiscard]] bool test_camera_validation() noexcept {
    bool ok{true};
    const float nan_val{std::numeric_limits<float>::quiet_NaN()};

    // Default CameraState3D must pass validation cleanly.
    const game_core::CameraState3D default_cam{};
    ok = check(
             game_core::validate_camera_state_3d(default_cam) == game_core::ErrorCode::Ok,
             "Default CameraState3D validates as ErrorCode::Ok") &&
         ok;

    // Coincident eye == target must be rejected.
    game_core::CameraState3D same_pos{default_cam};
    same_pos.target = same_pos.eye;
    ok = check(
             game_core::validate_camera_state_3d(same_pos) == game_core::ErrorCode::InvalidArgument,
             "Coincident eye == target returns InvalidArgument") &&
         ok;

    // Invalid FOV (0 and >= pi), aspect (<= 0), near >= far, and NaN eye must be rejected.
    game_core::CameraState3D bad_fov_zero{default_cam};
    bad_fov_zero.fov_y_radians = 0.0F;
    game_core::CameraState3D bad_fov_pi{default_cam};
    bad_fov_pi.fov_y_radians = game_core::kPi;
    game_core::CameraState3D bad_aspect{default_cam};
    bad_aspect.aspect_ratio = 0.0F;
    game_core::CameraState3D bad_planes{default_cam};
    bad_planes.near_z = 20.0F;
    bad_planes.far_z = 10.0F;
    game_core::CameraState3D nan_eye{default_cam};
    nan_eye.eye.x = nan_val;

    ok = check(
             game_core::validate_camera_state_3d(bad_fov_zero) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_camera_state_3d(bad_fov_pi) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_camera_state_3d(bad_aspect) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_camera_state_3d(bad_planes) ==
                     game_core::ErrorCode::InvalidArgument &&
                 game_core::validate_camera_state_3d(nan_eye) ==
                     game_core::ErrorCode::InvalidArgument,
             "validate_camera_state_3d rejects bad FOV, aspect, near>=far, and NaN") &&
         ok;

    return ok;
}

/**
 * @brief Verifies mesh/line FIFO ordering, payload preservation, overflow, bounds, and clear().
 *
 * @return true if all RenderScene3D buffer tests pass; false otherwise.
 */
[[nodiscard]] bool test_mesh_and_line_buffers() noexcept {
    bool ok{true};
    game_core::RenderScene3D scene{};

    // Verify empty default state and compile-time capacities.
    ok = check(
             scene.mesh_count() == 0U && scene.line_count() == 0U &&
                 scene.mesh_capacity() == game_core::RenderScene3D::kMaxMeshCommands &&
                 scene.line_capacity() == game_core::RenderScene3D::kMaxDebugLines &&
                 !scene.get_mesh(0U).has_value() && !scene.get_line(0U).has_value(),
             "Default RenderScene3D is empty with expected capacities") &&
         ok;

    // Push distinct mesh commands and confirm FIFO ordering and full payload preservation.
    game_core::DrawMeshCommand ground{};
    ground.mesh_id = game_core::MeshId::GroundGrid;
    ground.transform.scale = game_core::Vec3f{60.0F, 1.0F, 60.0F};
    ground.color = game_core::ColorRgba{70U, 80U, 95U, 255U};

    game_core::DrawMeshCommand hero{};
    hero.mesh_id = game_core::MeshId::CharacterProxy;
    hero.transform.position = game_core::Vec3f{1.5F, 0.9F, -2.5F};
    hero.transform.yaw_radians = game_core::kHalfPi;
    hero.color = game_core::ColorRgba{80U, 200U, 120U, 255U};

    game_core::DrawMeshCommand bolt{};
    bolt.mesh_id = game_core::MeshId::Sphere;
    bolt.transform.position = game_core::Vec3f{0.0F, 1.15F, -5.0F};
    bolt.transform.scale = game_core::Vec3f{0.6F, 0.6F, 0.6F};
    bolt.color = game_core::ColorRgba{255U, 220U, 80U, 255U};

    ok = check(
             scene.push_mesh(ground) == game_core::ErrorCode::Ok &&
                 scene.push_mesh(hero) == game_core::ErrorCode::Ok &&
                 scene.push_mesh(bolt) == game_core::ErrorCode::Ok && scene.mesh_count() == 3U,
             "push_mesh stores GroundGrid, CharacterProxy, and Sphere") &&
         ok;

    const auto got_ground{scene.get_mesh(0U)};
    const auto got_hero{scene.get_mesh(1U)};
    const auto got_bolt{scene.get_mesh(2U)};
    ok = check(
             got_ground.has_value() && got_hero.has_value() && got_bolt.has_value() &&
                 got_ground->mesh_id == game_core::MeshId::GroundGrid &&
                 nearly_equal(got_ground->transform.scale.x, 60.0F, kTolerance) &&
                 got_hero->mesh_id == game_core::MeshId::CharacterProxy &&
                 nearly_equal(got_hero->transform.position.z, -2.5F, kTolerance) &&
                 got_hero->color.g == 200U &&
                 got_bolt->mesh_id == game_core::MeshId::Sphere &&
                 nearly_equal(got_bolt->transform.scale.x, 0.6F, kTolerance) &&
                 !scene.get_mesh(3U).has_value(),
             "get_mesh preserves FIFO order, transform, color, Sphere MeshId, and rejects out-of-bounds") &&
         ok;

    // Fill mesh buffer to exact capacity and confirm next push returns BufferFull without corruption.
    while (scene.mesh_count() < scene.mesh_capacity()) {
        const game_core::ErrorCode push_status{scene.push_mesh(game_core::DrawMeshCommand{})};
        if (push_status != game_core::ErrorCode::Ok) {
            ok = check(false, "Filling mesh buffer up to capacity must succeed") && ok;
            break;
        }
    }
    ok = check(
             scene.push_mesh(hero) == game_core::ErrorCode::BufferFull &&
                 scene.mesh_count() == scene.mesh_capacity() &&
                 scene.get_mesh(0U).has_value() &&
                 scene.get_mesh(0U)->mesh_id == game_core::MeshId::GroundGrid,
             "Mesh overflow returns BufferFull without corrupting slot 0") &&
         ok;

    // Verify custom camera/light round-trip and clear() reset + reuse.
    game_core::CameraState3D custom_cam{};
    custom_cam.eye = game_core::Vec3f{5.0F, 6.0F, 7.0F};
    scene.set_camera(custom_cam);
    game_core::DirectionalLight3D custom_light{};
    custom_light.ambient_strength = 0.5F;
    scene.set_light(custom_light);
    ok = check(
             nearly_equal(scene.camera().eye.x, 5.0F, kTolerance) &&
                 nearly_equal(scene.light().ambient_strength, 0.5F, kTolerance),
             "set_camera and set_light store custom state") &&
         ok;

    scene.clear();
    ok = check(
             scene.mesh_count() == 0U && scene.line_count() == 0U &&
                 nearly_equal(scene.camera().eye.x, 0.0F, kTolerance) &&
                 scene.push_mesh(hero) == game_core::ErrorCode::Ok && scene.mesh_count() == 1U,
             "clear() resets counts and defaults and permits clean refill") &&
         ok;

    return ok;
}

/**
 * @brief Verifies push_aabb_wireframe pushes 12 edges, rejects invalid AABBs, and fails atomically.
 *
 * @return true if all wireframe and line-overflow checks pass; false otherwise.
 */
[[nodiscard]] bool test_aabb_wireframe_and_line_overflow() noexcept {
    bool ok{true};
    game_core::RenderScene3D scene{};

    const game_core::Aabb3D valid_box{
        game_core::Vec3f{-1.0F, 0.0F, -2.0F},
        game_core::Vec3f{1.0F, 3.0F, 2.0F}};
    const game_core::Aabb3D inverted_box{
        game_core::Vec3f{2.0F, 0.0F, 0.0F},
        game_core::Vec3f{1.0F, 3.0F, 2.0F}};
    const game_core::ColorRgba cyan{0U, 220U, 255U, 255U};

    // Invalid AABB must return InvalidArgument without pushing any lines.
    ok = check(
             scene.push_aabb_wireframe(inverted_box, cyan) ==
                     game_core::ErrorCode::InvalidArgument &&
                 scene.line_count() == 0U,
             "push_aabb_wireframe rejects inverted AABB without pushing lines") &&
         ok;

    // Valid AABB must push exactly 12 colored wireframe edges.
    // 12U is the exact edge count of an axis-aligned hexahedron.
    constexpr std::size_t kExpectedEdgeCount{12U};
    ok = check(
             scene.push_aabb_wireframe(valid_box, cyan) == game_core::ErrorCode::Ok &&
                 scene.line_count() == kExpectedEdgeCount,
             "push_aabb_wireframe pushes exactly 12 edges for a valid AABB") &&
         ok;

    // Verify first and last pushed edges retain requested color and finite endpoints.
    const auto first_edge{scene.get_line(0U)};
    const auto last_edge{scene.get_line(kExpectedEdgeCount - 1U)};
    ok = check(
             first_edge.has_value() && last_edge.has_value() && first_edge->color.g == 220U &&
                 last_edge->color.b == 255U && !scene.get_line(kExpectedEdgeCount).has_value(),
             "Pushed wireframe edges preserve color and bounds") &&
         ok;

    // Fill line buffer until only 11 slots remain (< 12 required for an AABB wireframe).
    // 11U tests the exact boundary one slot shy of a full 12-edge wireframe.
    constexpr std::size_t kRemainingSlotsShortOfWireframe{11U};
    const std::size_t target_fill{scene.line_capacity() - kRemainingSlotsShortOfWireframe};
    while (scene.line_count() < target_fill) {
        const game_core::ErrorCode push_status{scene.push_line(game_core::DebugLineCommand{})};
        if (push_status != game_core::ErrorCode::Ok) {
            ok = check(false, "Filling debug line buffer below capacity must succeed") && ok;
            break;
        }
    }

    // Attempting push_aabb_wireframe with only 11 free slots must return BufferFull atomically (0 pushed).
    ok = check(
             scene.push_aabb_wireframe(valid_box, cyan) == game_core::ErrorCode::BufferFull &&
                 scene.line_count() == target_fill,
             "push_aabb_wireframe fails atomically with BufferFull when < 12 slots remain") &&
         ok;

    // Fill the remaining 11 slots individually and verify the next single push_line overflows.
    while (scene.line_count() < scene.line_capacity()) {
        const game_core::ErrorCode push_status{scene.push_line(game_core::DebugLineCommand{})};
        if (push_status != game_core::ErrorCode::Ok) {
            ok = check(false, "Filling remaining debug line slots must succeed") && ok;
            break;
        }
    }
    ok = check(
             scene.push_line(game_core::DebugLineCommand{}) == game_core::ErrorCode::BufferFull &&
                 scene.line_count() == scene.line_capacity(),
             "push_line returns BufferFull once line buffer reaches kMaxDebugLines") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_render_scene_3d CTest suite.
 *
 * @return 0 if all test groups succeed; 1 if any assertion fails.
 */
int main() {
    // Execute every test group unconditionally so all failures print in a single run.
    bool all_ok{true};
    all_ok = test_camera_validation() && all_ok;
    all_ok = test_mesh_and_line_buffers() && all_ok;
    all_ok = test_aabb_wireframe_and_line_overflow() && all_ok;
    return all_ok ? 0 : 1;
}
