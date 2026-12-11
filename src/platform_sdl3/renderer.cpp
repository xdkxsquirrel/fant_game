#include "renderer.hpp"

#include <cstddef>
#include <cstdio>

namespace platform_sdl3 {

namespace {

/**
 * @brief Executes a single game_core::RenderCommand on the supplied SDL3 renderer.
 *
 * Applies the command's RGBA color and dispatches exhaustively over game_core::RenderCommandType
 * so any newly added command type is caught at compile time.
 *
 * @param renderer Valid non-null SDL3 renderer handle.
 * @param cmd Single draw command containing operation type, screen-space rect, and RGBA color.
 * @return true if all underlying SDL3 calls succeeded; false after logging SDL_GetError().
 */
[[nodiscard]] bool execute_render_command(
    SDL_Renderer* const renderer,
    const game_core::RenderCommand& cmd) noexcept {
    // Configure the active 8-bit RGBA draw color before executing the SDL3 draw operation.
    if (!SDL_SetRenderDrawColor(renderer, cmd.color.r, cmd.color.g, cmd.color.b, cmd.color.a)) {
        std::fprintf(stderr, "SDL_SetRenderDrawColor failed: %s\n", SDL_GetError());
        return false;
    }

    // Convert platform-agnostic RectF coordinates into SDL3's floating-point rectangle struct.
    const SDL_FRect frect{cmd.rect.x, cmd.rect.y, cmd.rect.width, cmd.rect.height};

    // Dispatch exhaustively across RenderCommandType without a default branch so unhandled
    // enumerators trigger a compiler diagnostic under -Wall -Werror.
    bool draw_ok{false};
    switch (cmd.type) {
        case game_core::RenderCommandType::Clear:
            // Clear the entire render target with the configured RGBA draw color.
            draw_ok = SDL_RenderClear(renderer);
            // Log SDL3 diagnostics if clearing the render target fails.
            if (!draw_ok) {
                std::fprintf(stderr, "SDL_RenderClear failed: %s\n", SDL_GetError());
            }
            break;

        case game_core::RenderCommandType::FillRect:
            // Fill an axis-aligned floating-point rectangle using the configured RGBA draw color.
            draw_ok = SDL_RenderFillRect(renderer, &frect);
            // Log SDL3 diagnostics if filling the rectangle fails.
            if (!draw_ok) {
                std::fprintf(stderr, "SDL_RenderFillRect failed: %s\n", SDL_GetError());
            }
            break;

        case game_core::RenderCommandType::OutlineRect:
            // Stroke the border of an axis-aligned floating-point rectangle with the active color.
            draw_ok = SDL_RenderRect(renderer, &frect);
            // Log SDL3 diagnostics if drawing the rectangle outline fails.
            if (!draw_ok) {
                std::fprintf(stderr, "SDL_RenderRect failed: %s\n", SDL_GetError());
            }
            break;
    }

    return draw_ok;
}

}  // namespace

/**
 * @brief Executes every draw command in a game_core::RenderCommandBuffer and presents the frame.
 *
 * @param renderer Non-owning SDL3 renderer handle targeting the active window surface.
 * @param buffer Read-only ordered draw command buffer emitted by game_core.
 * @return true if every command executed and SDL_RenderPresent succeeded; false otherwise.
 */
bool render_commands(
    SDL_Renderer* const renderer,
    const game_core::RenderCommandBuffer& buffer) noexcept {
    // Reject null renderer pointers immediately before invoking any SDL3 API.
    if (renderer == nullptr) {
        return false;
    }

    // Execute each queued draw command in strict FIFO order so layering matches game_core output.
    for (std::size_t i{0U}; i < buffer.size(); ++i) {
        const auto maybe_cmd{buffer.get(i)};
        // Guard against an unexpectedly empty optional returned by bounds-checked buffer lookup.
        if (!maybe_cmd.has_value()) {
            std::fprintf(
                stderr,
                "RenderCommandBuffer::get(%zu) unexpectedly returned empty\n",
                i);
            return false;
        }

        // Abort the frame immediately if executing any individual SDL3 draw command fails.
        if (!execute_render_command(renderer, *maybe_cmd)) {
            return false;
        }
    }

    // Present the finished backbuffer to the window and verify SDL3 presentation succeeded.
    if (!SDL_RenderPresent(renderer)) {
        std::fprintf(stderr, "SDL_RenderPresent failed: %s\n", SDL_GetError());
        return false;
    }

    return true;
}

}  // namespace platform_sdl3
