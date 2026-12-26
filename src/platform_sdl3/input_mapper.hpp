#ifndef FANT_GAME_PLATFORM_SDL3_INPUT_MAPPER_HPP
#define FANT_GAME_PLATFORM_SDL3_INPUT_MAPPER_HPP

#include "input_frame.hpp"

#include <SDL3/SDL.h>

#include <cstdint>

namespace platform_sdl3 {

/**
 * @brief Caller-owned persistent input state carried across frames without hidden globals.
 *
 * Tracks rising-edge jump transitions, relative mouse capture mode for Hybrid MMO camera drags,
 * and the latest known drawable viewport dimensions.
 */
struct InputPollState {
    bool prev_jump_held{false};                                          ///< Previous frame jump state.
    bool relative_mouse_active{false};                                   ///< Active relative-mouse grab.
    std::uint32_t viewport_width{game_core::kDefaultViewportWidth};      ///< Latest viewport width (px).
    std::uint32_t viewport_height{game_core::kDefaultViewportHeight};    ///< Latest viewport height (px).
};

/**
 * @brief Translates a single SDL3 event into platform-agnostic InputFrame fields.
 *
 * Handles quit/Escape, mouse wheel zoom accumulation, LMB/RMB button state, LMB/RMB-gated
 * mouse motion delta accumulation, and positive window resize updates.
 *
 * @param event Polled SDL3 event to inspect.
 * @param frame Target InputFrame updated in place.
 */
void apply_sdl_event(const SDL_Event& event, game_core::InputFrame& frame) noexcept;

/**
 * @brief Maps an SDL3 scancode boolean table onto InputFrame movement, jump, and sprint flags.
 *
 * Safely ignores nullptr or non-positive num_keys and bounds-checks every scancode index.
 * Maps WASD and arrows to movement, Space to action_primary + jump_held, and Shift to sprint_held.
 *
 * @param key_state Pointer to SDL3 boolean scancode array (e.g., from SDL_GetKeyboardState).
 * @param num_keys Number of elements accessible in key_state.
 * @param frame Target InputFrame whose keyboard flags are populated.
 */
void apply_keyboard_state(
    const bool* key_state,
    int num_keys,
    game_core::InputFrame& frame) noexcept;

/**
 * @brief Computes frame.jump_pressed from frame.jump_held and updates state.prev_jump_held.
 *
 * @param state Persistent cross-frame input state storing previous jump held status.
 * @param frame Target InputFrame whose jump_pressed rising edge is written.
 */
void update_jump_pressed_edge(InputPollState& state, game_core::InputFrame& frame) noexcept;

/**
 * @brief Drains SDL3 events, samples mouse/keyboard state, manages relative mouse orbit capture,
 *        and builds a validated 3D Hybrid MMO InputFrame.
 *
 * @param window Optional SDL_Window used to toggle relative mouse mode during LMB/RMB drags.
 * @param state Caller-owned cross-frame state tracking jump edges, mouse grab, and viewport size.
 * @param tick_index Monotonic simulation tick index stamped onto the returned InputFrame.
 * @param dt_seconds Fixed simulation timestep in seconds stamped onto the returned InputFrame.
 * @return Populated game_core::InputFrame ready for simulation.
 */
[[nodiscard]] game_core::InputFrame poll_input_frame(
    SDL_Window* window,
    InputPollState& state,
    std::uint64_t tick_index,
    float dt_seconds) noexcept;

/**
 * @brief Backward-compatible 2-argument poll overload kept until the 3D main.cpp cutover.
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
