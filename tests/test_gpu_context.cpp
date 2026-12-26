#include "gpu_context.hpp"

#include <cstdio>
#include <type_traits>
#include <utility>

// Compile-time ownership checks: GpuContext must be strictly move-only (no accidental double-free).
static_assert(
    !std::is_copy_constructible_v<platform_sdl3::GpuContext>,
    "GpuContext must not be copy constructible");
static_assert(
    !std::is_copy_assignable_v<platform_sdl3::GpuContext>,
    "GpuContext must not be copy assignable");
static_assert(
    std::is_move_constructible_v<platform_sdl3::GpuContext>,
    "GpuContext must be move constructible");
static_assert(
    std::is_move_assignable_v<platform_sdl3::GpuContext>,
    "GpuContext must be move assignable");

namespace {

// 1920 x 1080 verifies runtime resize updates via ensure_depth_texture().
constexpr std::uint32_t kResizedWidth{1920U};
constexpr std::uint32_t kResizedHeight{1080U};

/**
 * @brief Evaluates a test assertion and prints a diagnostic message to stderr when false.
 *
 * @param condition Assertion result to check.
 * @param message Human-readable description logged on failure.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Emit a clear failure line immediately so CTest pinpoints the broken check.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies GpuContext::create rejects invalid configs in both normal and headless modes.
 *
 * @return true if every malformed config returns std::nullopt; false otherwise.
 */
[[nodiscard]] bool test_invalid_configs() noexcept {
    bool ok{true};

    // Test both GPU mode (false) and headless mode (true) against null/empty title and <= 0 size.
    for (const bool headless : {false, true}) {
        platform_sdl3::GpuContextConfig null_title{};
        null_title.title = nullptr;
        null_title.headless = headless;

        platform_sdl3::GpuContextConfig empty_title{};
        empty_title.title = "";
        empty_title.headless = headless;

        platform_sdl3::GpuContextConfig zero_width{};
        zero_width.width = 0;
        zero_width.headless = headless;

        platform_sdl3::GpuContextConfig neg_height{};
        neg_height.height = -720;
        neg_height.headless = headless;

        ok = check(
                 !platform_sdl3::GpuContext::create(null_title).has_value() &&
                     !platform_sdl3::GpuContext::create(empty_title).has_value() &&
                     !platform_sdl3::GpuContext::create(zero_width).has_value() &&
                     !platform_sdl3::GpuContext::create(neg_height).has_value(),
                 "GpuContext::create rejects null/empty title and non-positive dimensions") &&
             ok;
    }

    return ok;
}

/**
 * @brief Verifies headless GpuContext lifecycle, resize updates, zero-size rejection, and moves.
 *
 * @return true if all headless RAII and resize assertions pass; false otherwise.
 */
[[nodiscard]] bool test_headless_lifecycle_and_moves() noexcept {
    bool ok{true};

    // Create a default 1280 x 720 headless context under SDL_VIDEODRIVER=dummy.
    platform_sdl3::GpuContextConfig cfg{};
    cfg.headless = true;
    auto maybe_ctx{platform_sdl3::GpuContext::create(cfg)};
    ok = check(maybe_ctx.has_value(), "Headless GpuContext::create succeeds") && ok;
    if (!maybe_ctx.has_value()) {
        return false;
    }

    // Verify default headless accessors and null GPU/window handles.
    ok = check(
             maybe_ctx->is_valid() && maybe_ctx->is_headless() &&
                 maybe_ctx->window() == nullptr && maybe_ctx->device() == nullptr &&
                 maybe_ctx->depth_texture() == nullptr &&
                 maybe_ctx->swapchain_format() == SDL_GPU_TEXTUREFORMAT_INVALID &&
                 maybe_ctx->drawable_width() == 1280U && maybe_ctx->drawable_height() == 720U,
             "Headless GpuContext reports valid/headless state and 1280x720 dimensions") &&
         ok;

    // Verify ensure_depth_texture updates dimensions cleanly and rejects zero dimensions.
    ok = check(
             maybe_ctx->ensure_depth_texture(kResizedWidth, kResizedHeight) &&
                 maybe_ctx->drawable_width() == kResizedWidth &&
                 maybe_ctx->drawable_height() == kResizedHeight,
             "Headless ensure_depth_texture updates drawable dimensions to 1920x1080") &&
         ok;
    ok = check(
             !maybe_ctx->ensure_depth_texture(0U, kResizedHeight) &&
                 !maybe_ctx->ensure_depth_texture(kResizedWidth, 0U) &&
                 maybe_ctx->drawable_width() == kResizedWidth &&
                 maybe_ctx->drawable_height() == kResizedHeight,
             "ensure_depth_texture rejects zero width/height without corrupting stored size") &&
         ok;

    // Verify move construction transfers ownership and invalidates the moved-from source.
    platform_sdl3::GpuContext moved_ctor{std::move(*maybe_ctx)};
    ok = check(
             moved_ctor.is_valid() && moved_ctor.is_headless() &&
                 moved_ctor.drawable_width() == kResizedWidth &&
                 (!maybe_ctx->is_valid()) && (!maybe_ctx->is_headless()) &&
                 (!maybe_ctx->ensure_depth_texture(1280U, 720U)),
             "Move construction transfers ownership cleanly and invalidates source") &&
         ok;

    // Verify move assignment replaces an existing headless context cleanly without double-free.
    auto maybe_other{platform_sdl3::GpuContext::create(cfg)};
    ok = check(maybe_other.has_value(), "Second headless GpuContext::create succeeds") && ok;
    if (maybe_other.has_value()) {
        *maybe_other = std::move(moved_ctor);
        ok = check(
                 maybe_other->is_valid() && maybe_other->drawable_width() == kResizedWidth &&
                     (!moved_ctor.is_valid()),
                 "Move assignment transfers ownership cleanly and invalidates source") &&
             ok;
    }

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_gpu_context headless CTest suite.
 *
 * @return 0 if all GpuContext validation, headless, and move tests pass; 1 otherwise.
 */
int main() {
    // Run every test group unconditionally so all failures report in a single run.
    bool all_ok{true};
    all_ok = test_invalid_configs() && all_ok;
    all_ok = test_headless_lifecycle_and_moves() && all_ok;
    return all_ok ? 0 : 1;
}
