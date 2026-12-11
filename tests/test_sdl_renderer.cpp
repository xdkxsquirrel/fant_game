#include "renderer.hpp"

#include "sdl_context.hpp"

#include <cstdint>
#include <cstdio>

namespace {

// 640 x 480 is a standard 4:3 window resolution used for headless SDL_VIDEODRIVER=dummy tests.
constexpr int kTestWindowWidth{640};
constexpr int kTestWindowHeight{480};

// 255U represents 100% opaque alpha so test draw colors are fully visible when inspected.
constexpr std::uint8_t kOpaqueAlpha{255U};

// Dark slate RGB values (18, 22, 32) mirror a typical dark arena clear color.
constexpr game_core::ColorRgba kClearColor{18U, 22U, 32U, kOpaqueAlpha};

// Muted steel RGB values (120, 140, 170) provide high contrast against kClearColor for outlines.
constexpr game_core::ColorRgba kOutlineColor{120U, 140U, 170U, kOpaqueAlpha};

// Bright amber RGB values (240, 180, 60) distinguish filled entity geometry from the background.
constexpr game_core::ColorRgba kFillColor{240U, 180U, 60U, kOpaqueAlpha};

// Alternate cyan RGB values (64, 210, 220) verify consecutive frames render fresh command batches.
constexpr game_core::ColorRgba kAlternateFillColor{64U, 210U, 220U, kOpaqueAlpha};

// Arena border inset by 16 px inside the 640 x 480 headless viewport (608 x 448 interior).
constexpr game_core::RectF kArenaOutlineRect{16.0F, 16.0F, 608.0F, 448.0F};

// 32 x 32 px filled entity rectangle placed near the center of the 640 x 480 test viewport.
constexpr game_core::RectF kPlayerFillRect{304.0F, 224.0F, 32.0F, 32.0F};

/**
 * @brief Evaluates a test assertion and prints a failure diagnostic to stderr when false.
 *
 * @param condition Assertion result to verify.
 * @param message Human-readable diagnostic logged if condition is false.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Print failures immediately so CTest logs identify the exact broken assertion.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies render_commands rejects a nullptr SDL_Renderer handle cleanly.
 *
 * @return true if nullptr renderer checks return false for both empty and populated buffers.
 */
[[nodiscard]] bool test_null_renderer_rejected() noexcept {
    bool ok{true};

    // An empty command buffer paired with nullptr must return false without touching SDL3.
    const game_core::RenderCommandBuffer empty_buffer{};
    ok = check(
             !platform_sdl3::render_commands(nullptr, empty_buffer),
             "render_commands returns false for nullptr renderer with empty buffer") &&
         ok;

    // A populated command buffer paired with nullptr must also return false cleanly.
    game_core::RenderCommandBuffer populated_buffer{};
    const game_core::ErrorCode push_status{
        populated_buffer.push(game_core::make_clear_command(kClearColor))};
    ok = check(
             push_status == game_core::ErrorCode::Ok,
             "Populating test buffer with Clear command succeeds") &&
         ok;
    ok = check(
             !platform_sdl3::render_commands(nullptr, populated_buffer),
             "render_commands returns false for nullptr renderer with populated buffer") &&
         ok;

    return ok;
}

/**
 * @brief Verifies rendering an empty RenderCommandBuffer against a headless SdlContext succeeds.
 *
 * @return true if SdlContext creation succeeds and rendering an empty buffer returns true.
 */
[[nodiscard]] bool test_empty_buffer_renders() noexcept {
    bool ok{true};

    // Create a headless SDL3 context without VSync under SDL_VIDEODRIVER=dummy.
    const platform_sdl3::WindowConfig config{
        "Renderer Empty Buffer Test",
        kTestWindowWidth,
        kTestWindowHeight,
        false};
    const auto ctx{platform_sdl3::SdlContext::create(config)};
    ok = check(ctx.has_value(), "SdlContext::create succeeds for empty buffer render test") && ok;
    // Bail out early if headless SDL3 context creation failed so we never dereference nullopt.
    if (!ctx.has_value()) {
        return false;
    }

    // Presenting an empty command buffer must still succeed cleanly.
    const game_core::RenderCommandBuffer empty_buffer{};
    ok = check(
             platform_sdl3::render_commands(ctx->renderer(), empty_buffer),
             "render_commands returns true for empty RenderCommandBuffer") &&
         ok;

    return ok;
}

/**
 * @brief Verifies Clear, OutlineRect, and FillRect commands execute and present headlessly.
 *
 * @return true if all command types and consecutive frame submissions return true.
 */
[[nodiscard]] bool test_all_command_types_render() noexcept {
    bool ok{true};

    // Create a headless SDL3 context for exercising every RenderCommandType path.
    const platform_sdl3::WindowConfig config{
        "Renderer Command Types Test",
        kTestWindowWidth,
        kTestWindowHeight,
        false};
    const auto ctx{platform_sdl3::SdlContext::create(config)};
    ok = check(ctx.has_value(), "SdlContext::create succeeds for command types render test") && ok;
    // Return immediately when context creation fails to avoid dereferencing an empty optional.
    if (!ctx.has_value()) {
        return false;
    }

    // Queue Clear, OutlineRect, and FillRect in standard back-to-front draw order.
    game_core::RenderCommandBuffer buffer{};
    ok = check(
             buffer.push(game_core::make_clear_command(kClearColor)) == game_core::ErrorCode::Ok,
             "Pushing Clear command succeeds") &&
         ok;
    ok = check(
             buffer.push(game_core::make_outline_rect_command(kArenaOutlineRect, kOutlineColor)) ==
                 game_core::ErrorCode::Ok,
             "Pushing OutlineRect command succeeds") &&
         ok;
    ok = check(
             buffer.push(game_core::make_fill_rect_command(kPlayerFillRect, kFillColor)) ==
                 game_core::ErrorCode::Ok,
             "Pushing FillRect command succeeds") &&
         ok;

    // Verify all three command types execute and present without SDL3 errors.
    ok = check(
             platform_sdl3::render_commands(ctx->renderer(), buffer),
             "render_commands returns true for Clear, OutlineRect, and FillRect batch") &&
         ok;

    // Clear and submit a second frame with updated colors to confirm stateless reuse across frames.
    buffer.clear();
    ok = check(
             buffer.push(game_core::make_clear_command(kClearColor)) == game_core::ErrorCode::Ok,
             "Pushing second-frame Clear command succeeds") &&
         ok;
    ok = check(
             buffer.push(game_core::make_fill_rect_command(kPlayerFillRect, kAlternateFillColor)) ==
                 game_core::ErrorCode::Ok,
             "Pushing second-frame FillRect command succeeds") &&
         ok;
    ok = check(
             platform_sdl3::render_commands(ctx->renderer(), buffer),
             "render_commands returns true on consecutive frame submission") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_sdl_renderer headless CTest suite.
 *
 * @return 0 if all SDL3 renderer tests pass; 1 if any assertion fails.
 */
int main() {
    // Execute every test group so all assertion diagnostics are reported in a single run.
    bool all_ok{true};
    all_ok = test_null_renderer_rejected() && all_ok;
    all_ok = test_empty_buffer_renders() && all_ok;
    all_ok = test_all_command_types_render() && all_ok;
    return all_ok ? 0 : 1;
}
