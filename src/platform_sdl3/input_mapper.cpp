#include "input_mapper.hpp"

namespace platform_sdl3 {

namespace {

/**
 * @brief Safely queries a single SDL scancode from a caller-provided keyboard state table.
 *
 * @param key_state Non-null pointer to an SDL3 boolean scancode array.
 * @param num_keys Total number of elements in key_state.
 * @param scancode SDL scancode enumerator to check.
 * @return true if scancode is in bounds [0, num_keys) and pressed; false otherwise.
 */
[[nodiscard]] bool is_scancode_pressed(
    const bool* const key_state,
    const int num_keys,
    const SDL_Scancode scancode) noexcept {
    const int index{static_cast<int>(scancode)};
    // Reject negative or out-of-range scancodes before indexing key_state.
    if ((index < 0) || (index >= num_keys)) {
        return false;
    }
    return key_state[index];
}

}  // namespace

/**
 * @brief Translates a single SDL3 event into platform-agnostic InputFrame flags.
 *
 * @param event Polled SDL3 event to inspect.
 * @param frame Target InputFrame updated in place.
 */
void apply_sdl_event(const SDL_Event& event, game_core::InputFrame& frame) noexcept {
    // Request a clean exit when the OS or user closes the application window.
    if (event.type == SDL_EVENT_QUIT) {
        frame.quit_requested = true;
        return;
    }

    // Also treat pressing Escape as an immediate quit request.
    if ((event.type == SDL_EVENT_KEY_DOWN) && (event.key.scancode == SDL_SCANCODE_ESCAPE)) {
        frame.quit_requested = true;
    }
}

/**
 * @brief Maps an SDL3 scancode boolean table onto InputFrame movement and action flags.
 *
 * @param key_state Pointer to SDL3 boolean scancode array (e.g., from SDL_GetKeyboardState).
 * @param num_keys Number of elements accessible in key_state.
 * @param frame Target InputFrame whose movement and action flags are populated.
 */
void apply_keyboard_state(
    const bool* const key_state,
    const int num_keys,
    game_core::InputFrame& frame) noexcept {
    // Guard against null pointers or empty/negative table lengths without altering frame.
    if ((key_state == nullptr) || (num_keys <= 0)) {
        return;
    }

    // Map both WASD and arrow keys so either ergonomic control scheme drives movement.
    frame.move_up = is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_W) ||
                    is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_UP);
    frame.move_down = is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_S) ||
                      is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_DOWN);
    frame.move_left = is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_A) ||
                      is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_LEFT);
    frame.move_right = is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_D) ||
                       is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_RIGHT);

    // Map Space to the primary simulation action trigger.
    frame.action_primary = is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_SPACE);
}

/**
 * @brief Drains pending SDL3 events, samples live keyboard state, and builds an InputFrame.
 *
 * @param tick_index Monotonic simulation tick index stamped onto the returned InputFrame.
 * @param dt_seconds Fixed simulation timestep in seconds stamped onto the returned InputFrame.
 * @return Populated game_core::InputFrame ready to pass into game_core::tick().
 */
game_core::InputFrame poll_input_frame(
    const std::uint64_t tick_index,
    const float dt_seconds) noexcept {
    // Initialize a fresh frame carrying the caller's tick counter and fixed timestep.
    game_core::InputFrame frame{};
    frame.tick_index = tick_index;
    frame.dt_seconds = dt_seconds;

    // Drain every queued SDL3 event so window-close and Escape events are never missed.
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        apply_sdl_event(event, frame);
    }

    // Sample the current keyboard snapshot after event pumping updates SDL3's internal table.
    int num_keys{0};
    const bool* const keys{SDL_GetKeyboardState(&num_keys)};
    apply_keyboard_state(keys, num_keys, frame);

    return frame;
}

}  // namespace platform_sdl3
