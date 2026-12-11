#ifndef FANT_GAME_PLATFORM_SDL3_RENDERER_HPP
#define FANT_GAME_PLATFORM_SDL3_RENDERER_HPP

#include "render_command.hpp"

#include <SDL3/SDL.h>

namespace platform_sdl3 {

/**
 * @brief Executes every draw command in a game_core::RenderCommandBuffer and presents the frame.
 *
 * Translates platform-agnostic RenderCommand entries into SDL3 floating-point draw calls without
 * holding or mutating any game simulation state. Fails fast and logs SDL_GetError() on any
 * null renderer handle or SDL3 error.
 *
 * @param renderer Non-owning SDL3 renderer handle targeting the active window surface.
 * @param buffer Read-only ordered draw command buffer emitted by game_core.
 * @return true if every command executed and SDL_RenderPresent succeeded; false otherwise.
 */
[[nodiscard]] bool render_commands(
    SDL_Renderer* renderer,
    const game_core::RenderCommandBuffer& buffer) noexcept;

}  // namespace platform_sdl3

#endif  // FANT_GAME_PLATFORM_SDL3_RENDERER_HPP
