#ifndef FANT_GAME_PLATFORM_SDL3_INPUT_MAPPER_HPP
#define FANT_GAME_PLATFORM_SDL3_INPUT_MAPPER_HPP

#include "input_frame.hpp"

#include <SDL3/SDL.h>

#include <cstdint>

namespace platform_sdl3 {

/**
 * @brief Translates a single SDL3 event into platform-agnostic InputFrame flags.
 *
 * Sets frame.quit_requested on SDL_EVENT_QUIT and on SDL_EVENT_KEY_DOWN for
 * SDL_SCANCODE_ESCAPE; all other events leave frame unchanged.
 *
 * @param event Polled SDL3 event to inspect.
 * @param frame Target InputFrame updated in place.
 */
void apply_sdl_event(const SDL_Event& event, game_core::InputFrame& frame) noexcept;

/**
 * @brief Maps an SDL3 scancode boolean table onto InputFrame movement and action flags.
 *
 * Safely ignores nullptr or non-positive num_keys and bounds-checks every scancode index.
 * Maps WASD and arrow keys to directional movement and Space to action_primary.
 *
 * @param key_state Pointer to SDL3 boolean scancode array (e.g., from SDL_GetKeyboardState).
 * @param num_keys Number of elements accessible in key_state.
 * @param frame Target InputFrame whose movement and action flags are populated.
 */
void apply_keyboard_state(
    const bool* key_state,
    int num_keys,
    game_core::InputFrame& frame) noexcept;

/**
 * @brief Drains pending SDL3 events, samples live keyboard state, and builds an InputFrame.
 *
 * @param tick_index Monotonic simulation tick index stamped onto the returned InputFrame.
 * @param dt_seconds Fixed simulation timestep in seconds stamped onto the returned InputFrame.
 * @return Populated game_core::InputFrame ready to pass into game_core::tick().
 */
[[nodiscard]] game_core::InputFrame poll_input_frame(
    std::uint64_t tick_index,
    float dt_seconds) noexcept;

}  // namespace platform_sdl3

#endif  // FANT_GAME_PLATFORM_SDL3_INPUT_MAPPER_HPP
