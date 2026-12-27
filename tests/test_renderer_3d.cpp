#include "renderer_3d.hpp"

#include "simulation_3d.hpp"

#include <cstdio>
#include <type_traits>
#include <utility>

// Compile-time ownership checks: Renderer3D must be strictly move-only to prevent double-release.
static_assert(
    !std::is_copy_constructible_v<platform_sdl3::Renderer3D>,
    "Renderer3D must not be copy constructible");
static_assert(
    !std::is_copy_assignable_v<platform_sdl3::Renderer3D>,
    "Renderer3D must not be copy assignable");
static_assert(
    std::is_move_constructible_v<platform_sdl3::Renderer3D>,
    "Renderer3D must be move constructible");
static_assert(
    std::is_move_assignable_v<platform_sdl3::Renderer3D>,
    "Renderer3D must be move assignable");

namespace {

/**
 * @brief Evaluates a test assertion and prints a diagnostic message to stderr when false.
 *
 * @param condition Assertion result to check.
 * @param message Human-readable label describing the check.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Print failure immediately so CTest output identifies the broken assertion.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies Renderer3D rejects invalid/moved-from GpuContext and supports headless frames.
 *
 * @return true if all creation, rendering, camera validation, and move assertions pass.
 */
[[nodiscard]] bool test_headless_renderer_lifecycle() noexcept {
    bool ok{true};

    // Create a headless GpuContext and verify moving out produces an invalid source context.
    platform_sdl3::GpuContextConfig cfg{};
    cfg.headless = true;
    auto maybe_ctx{platform_sdl3::GpuContext::create(cfg)};
    ok = check(maybe_ctx.has_value(), "Headless GpuContext::create succeeds") && ok;
    if (!maybe_ctx.has_value()) {
        return false;
    }

    platform_sdl3::GpuContext live_ctx{std::move(*maybe_ctx)};
    ok = check(
             !platform_sdl3::Renderer3D::create(*maybe_ctx).has_value(),
             "Renderer3D::create rejects moved-from/invalid GpuContext") &&
         ok;

    // Creating Renderer3D against the valid headless GpuContext must succeed.
    auto maybe_renderer{platform_sdl3::Renderer3D::create(live_ctx)};
    ok = check(
             maybe_renderer.has_value() && maybe_renderer->is_valid() &&
                 maybe_renderer->is_headless(),
             "Renderer3D::create succeeds in headless mode") &&
         ok;
    if (!maybe_renderer.has_value()) {
        return false;
    }

    // Empty default RenderScene3D (valid default camera) must render cleanly.
    const game_core::RenderScene3D empty_scene{};
    ok = check(
             maybe_renderer->render(live_ctx, empty_scene),
             "Headless Renderer3D renders empty default RenderScene3D") &&
         ok;

    // Populated RenderScene3D from real game_core::tick_3d (plus a Sphere orb) must render cleanly.
    game_core::WorldState3D world{};
    game_core::RenderScene3D populated_scene{};
    game_core::DrawMeshCommand sphere_cmd{};
    sphere_cmd.mesh_id = game_core::MeshId::Sphere;
    sphere_cmd.transform.position = game_core::Vec3f{0.0F, 1.2F, -4.0F};
    sphere_cmd.transform.scale = game_core::Vec3f{0.6F, 0.6F, 0.6F};
    sphere_cmd.color = game_core::ColorRgba{255U, 210U, 80U, 255U};
    ok = check(
             game_core::init_world_3d(world) == game_core::ErrorCode::Ok &&
                 game_core::tick_3d(world, game_core::InputFrame{}, populated_scene) ==
                     game_core::ErrorCode::Ok &&
                 populated_scene.push_mesh(sphere_cmd) == game_core::ErrorCode::Ok &&
                 maybe_renderer->render(live_ctx, populated_scene),
             "Headless Renderer3D renders populated 3D simulation scene with MeshId::Sphere") &&
         ok;

    // Invalid CameraState3D (eye == target) must cause render() to return false cleanly.
    game_core::RenderScene3D invalid_cam_scene{};
    game_core::CameraState3D bad_cam{};
    bad_cam.target = bad_cam.eye;
    invalid_cam_scene.set_camera(bad_cam);
    ok = check(
             !maybe_renderer->render(live_ctx, invalid_cam_scene),
             "Renderer3D::render rejects invalid CameraState3D") &&
         ok;

    // Move construction and move assignment transfer ownership and invalidate moved-from source.
    platform_sdl3::Renderer3D moved_ctor{std::move(*maybe_renderer)};
    ok = check(
             moved_ctor.is_valid() && moved_ctor.is_headless() && (!maybe_renderer->is_valid()) &&
                 (!maybe_renderer->render(live_ctx, empty_scene)) &&
                 moved_ctor.render(live_ctx, populated_scene),
             "Renderer3D move construction transfers ownership and invalidates source") &&
         ok;

    auto maybe_other{platform_sdl3::Renderer3D::create(live_ctx)};
    ok = check(maybe_other.has_value(), "Second headless Renderer3D::create succeeds") && ok;
    if (maybe_other.has_value()) {
        *maybe_other = std::move(moved_ctor);
        ok = check(
                 maybe_other->is_valid() && (!moved_ctor.is_valid()) &&
                     maybe_other->render(live_ctx, populated_scene),
                 "Renderer3D move assignment transfers ownership cleanly") &&
             ok;
    }

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_renderer_3d headless CTest suite.
 *
 * @return 0 if all Renderer3D tests succeed; 1 otherwise.
 */
int main() {
    // Execute headless Renderer3D lifecycle, rendering, and move verification suite.
    return test_headless_renderer_lifecycle() ? 0 : 1;
}
