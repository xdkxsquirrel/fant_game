#include "sdl_context.hpp"

#include <cstdio>
#include <type_traits>
#include <utility>

// Compile-time ownership contract checks: SdlContext must be move-only and noexcept-movable.
static_assert(
    !std::is_copy_constructible<platform_sdl3::SdlContext>::value,
    "SdlContext must not be copy constructible");
static_assert(
    !std::is_copy_assignable<platform_sdl3::SdlContext>::value,
    "SdlContext must not be copy assignable");
static_assert(
    std::is_nothrow_move_constructible<platform_sdl3::SdlContext>::value,
    "SdlContext must be nothrow move constructible");
static_assert(
    std::is_nothrow_move_assignable<platform_sdl3::SdlContext>::value,
    "SdlContext must be nothrow move assignable");

namespace {

// 640 x 480 is a standard non-default 4:3 window resolution used to verify explicit dimensions.
constexpr int kTestWindowWidth{640};
constexpr int kTestWindowHeight{480};

/**
 * @brief Evaluates a test assertion and prints a failure diagnostic to stderr when false.
 *
 * @param condition Assertion result to verify.
 * @param message Human-readable diagnostic logged if condition is false.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Print failures immediately so CTest logs pinpoint the exact failing assertion.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies SdlContext::create rejects invalid width, height, and null title configs.
 *
 * @return true if all invalid-configuration checks return std::nullopt; false otherwise.
 */
[[nodiscard]] bool test_invalid_configs() noexcept {
    bool ok{true};

    // -1 exercises negative dimension rejection alongside zero.
    constexpr int kNegativeDimension{-1};

    // Reject zero width.
    const platform_sdl3::WindowConfig zero_width{"Test", 0, kTestWindowHeight, true};
    ok = check(
             !platform_sdl3::SdlContext::create(zero_width).has_value(),
             "SdlContext::create rejects width == 0") &&
         ok;

    // Reject negative width.
    const platform_sdl3::WindowConfig neg_width{"Test", kNegativeDimension, kTestWindowHeight, true};
    ok = check(
             !platform_sdl3::SdlContext::create(neg_width).has_value(),
             "SdlContext::create rejects width < 0") &&
         ok;

    // Reject zero height.
    const platform_sdl3::WindowConfig zero_height{"Test", kTestWindowWidth, 0, true};
    ok = check(
             !platform_sdl3::SdlContext::create(zero_height).has_value(),
             "SdlContext::create rejects height == 0") &&
         ok;

    // Reject negative height.
    const platform_sdl3::WindowConfig neg_height{"Test", kTestWindowWidth, kNegativeDimension, true};
    ok = check(
             !platform_sdl3::SdlContext::create(neg_height).has_value(),
             "SdlContext::create rejects height < 0") &&
         ok;

    // Reject nullptr window title.
    const platform_sdl3::WindowConfig null_title{nullptr, kTestWindowWidth, kTestWindowHeight, true};
    ok = check(
             !platform_sdl3::SdlContext::create(null_title).has_value(),
             "SdlContext::create rejects title == nullptr") &&
         ok;

    return ok;
}

/**
 * @brief Verifies headless SdlContext creation under SDL_VIDEODRIVER=dummy and clean teardown.
 *
 * @return true if creation yields valid non-null handles and tears down cleanly; false otherwise.
 */
[[nodiscard]] bool test_headless_creation() noexcept {
    bool ok{true};

    // Create a context with VSync enabled to confirm best-effort VSync does not fail under dummy.
    const platform_sdl3::WindowConfig config{
        "Headless Context Test",
        kTestWindowWidth,
        kTestWindowHeight,
        true};
    {
        const auto ctx{platform_sdl3::SdlContext::create(config)};
        ok = check(ctx.has_value(), "SdlContext::create succeeds under SDL_VIDEODRIVER=dummy") &&
             ok;
        // Validate handles only when creation succeeded to avoid dereferencing an empty optional.
        if (ctx.has_value()) {
            ok = check(ctx->is_valid(), "Created SdlContext reports is_valid() == true") && ok;
            ok = check(ctx->window() != nullptr, "Created SdlContext has non-null window()") && ok;
            ok = check(ctx->renderer() != nullptr, "Created SdlContext has non-null renderer()") &&
                 ok;
        }
    }

    return ok;
}

/**
 * @brief Verifies move construction and move assignment transfer ownership cleanly without double-free.
 *
 * @return true if moved-to instances receive original handles and moved-from instances become invalid.
 */
[[nodiscard]] bool test_move_semantics() noexcept {
    bool ok{true};

    // Create an initial live context inside a nested scope so teardown runs before returning.
    const platform_sdl3::WindowConfig config{
        "Move Semantics Test",
        kTestWindowWidth,
        kTestWindowHeight,
        false};
    auto original_opt{platform_sdl3::SdlContext::create(config)};
    ok = check(original_opt.has_value(), "SdlContext::create succeeds for move test") && ok;
    if (!original_opt.has_value()) {
        return false;
    }

    SDL_Window* const expected_window{original_opt->window()};
    SDL_Renderer* const expected_renderer{original_opt->renderer()};

    // Verify move construction transfers handles and leaves the source invalid and null.
    platform_sdl3::SdlContext moved_constructed{std::move(*original_opt)};
    ok = check(
             moved_constructed.is_valid() && (moved_constructed.window() == expected_window) &&
                 (moved_constructed.renderer() == expected_renderer),
             "Move-constructed SdlContext owns original window and renderer handles") &&
         ok;
    ok = check(
             (!original_opt->is_valid()) && (original_opt->window() == nullptr) &&
                 (original_opt->renderer() == nullptr),
             "Moved-from source after move construction is invalid with null handles") &&
         ok;

    // Verify move assignment transfers ownership back into the empty source without double-free.
    *original_opt = std::move(moved_constructed);
    ok = check(
             original_opt->is_valid() && (original_opt->window() == expected_window) &&
                 (original_opt->renderer() == expected_renderer),
             "Move-assigned SdlContext owns original window and renderer handles") &&
         ok;
    ok = check(
             (!moved_constructed.is_valid()) && (moved_constructed.window() == nullptr) &&
                 (moved_constructed.renderer() == nullptr),
             "Moved-from source after move assignment is invalid with null handles") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_sdl_context headless CTest suite.
 *
 * @return 0 if all SDL context lifecycle tests pass; 1 if any assertion fails.
 */
int main() {
    // Run every test group in order so all assertion failures appear together in CTest output.
    bool all_ok{true};
    all_ok = test_invalid_configs() && all_ok;
    all_ok = test_headless_creation() && all_ok;
    all_ok = test_move_semantics() && all_ok;
    return all_ok ? 0 : 1;
}
