#include "input_mapper.hpp"

#include <cmath>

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

/**
 * @brief Applies an SDL3 mouse motion event to InputFrame look deltas when orbit or crosshair mode is active.
 *
 * @param motion SDL3 mouse motion payload containing relative deltas and button mask.
 * @param frame Target InputFrame updated in place.
 */
void apply_mouse_motion_event(
    const SDL_MouseMotionEvent& motion,
    game_core::InputFrame& frame) noexcept {
    // Accumulate look deltas while dragging LMB/RMB or while crosshair mouse-look mode is toggled on.
    const SDL_MouseButtonFlags orbit_mask{SDL_BUTTON_LMASK | SDL_BUTTON_RMASK};
    const bool orbit_dragging{
        frame.mouse_left_held || frame.mouse_right_held || frame.crosshair_cam_active ||
        ((motion.state & orbit_mask) != 0U)};
    if (!orbit_dragging) {
        return;
    }

    // Accumulate finite relative horizontal and vertical deltas across all motion events this tick.
    if (std::isfinite(motion.xrel)) {
        frame.look_delta_x += motion.xrel;
    }
    if (std::isfinite(motion.yrel)) {
        frame.look_delta_y += motion.yrel;
    }
}

/**
 * @brief Applies an SDL3 mouse button press or release event for LMB and RMB.
 *
 * @param button SDL3 mouse button payload identifying the button index.
 * @param is_pressed True on SDL_EVENT_MOUSE_BUTTON_DOWN; false on SDL_EVENT_MOUSE_BUTTON_UP.
 * @param frame Target InputFrame updated in place.
 */
void apply_mouse_button_event(
    const SDL_MouseButtonEvent& button,
    const bool is_pressed,
    game_core::InputFrame& frame) noexcept {
    // Update left mouse button state for free-orbit and LMB+RMB forward movement.
    if (button.button == SDL_BUTTON_LEFT) {
        frame.mouse_left_held = is_pressed;
        return;
    }

    // Update right mouse button state for steer-orbit and character facing lock.
    if (button.button == SDL_BUTTON_RIGHT) {
        frame.mouse_right_held = is_pressed;
    }
}

/**
 * @brief Applies an SDL3 window resize or pixel-size-change event to InputFrame viewport bounds.
 *
 * @param window_event SDL3 window event carrying width in data1 and height in data2.
 * @param frame Target InputFrame updated in place when both dimensions are strictly positive.
 */
void apply_window_resize_event(
    const SDL_WindowEvent& window_event,
    game_core::InputFrame& frame) noexcept {
    // Ignore minimized or malformed zero/negative sizes so viewport dimensions stay valid (> 0).
    if ((window_event.data1 <= 0) || (window_event.data2 <= 0)) {
        return;
    }

    frame.viewport_width = static_cast<std::uint32_t>(window_event.data1);
    frame.viewport_height = static_cast<std::uint32_t>(window_event.data2);
}

}  // namespace

/**
 * @brief Translates a single SDL3 event into platform-agnostic InputFrame fields.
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

    // Treat pressing Escape as an immediate quit request.
    if ((event.type == SDL_EVENT_KEY_DOWN) && (event.key.scancode == SDL_SCANCODE_ESCAPE)) {
        frame.quit_requested = true;
        return;
    }

    // Accumulate finite vertical scroll wheel ticks for Hybrid MMO camera zoom.
    if (event.type == SDL_EVENT_MOUSE_WHEEL) {
        if (std::isfinite(event.wheel.y)) {
            frame.zoom_delta += event.wheel.y;
        }
        return;
    }

    // Accumulate relative mouse motion only when LMB or RMB orbit dragging is active.
    if (event.type == SDL_EVENT_MOUSE_MOTION) {
        apply_mouse_motion_event(event.motion, frame);
        return;
    }

    // Track LMB and RMB press/release transitions for Hybrid MMO camera controls.
    if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) || (event.type == SDL_EVENT_MOUSE_BUTTON_UP)) {
        apply_mouse_button_event(
            event.button,
            event.type == SDL_EVENT_MOUSE_BUTTON_DOWN,
            frame);
        return;
    }

    // Update viewport dimensions when the resizable window or drawable pixel size changes.
    if ((event.type == SDL_EVENT_WINDOW_RESIZED) ||
        (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)) {
        apply_window_resize_event(event.window, frame);
    }
}

/**
 * @brief Maps an SDL3 scancode boolean table onto InputFrame movement, jump, and sprint flags.
 *
 * @param key_state Pointer to SDL3 boolean scancode array (e.g., from SDL_GetKeyboardState).
 * @param num_keys Number of elements accessible in key_state.
 * @param frame Target InputFrame whose keyboard flags are populated.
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

    // Map Space to both legacy action_primary and 3D jump_held.
    const bool space_pressed{is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_SPACE)};
    frame.action_primary = space_pressed;
    frame.jump_held = space_pressed;

    // Map either Left or Right Shift to sprint_held.
    frame.sprint_held = is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_LSHIFT) ||
                        is_scancode_pressed(key_state, num_keys, SDL_SCANCODE_RSHIFT);

    // Map top-row number keys 1-4 to the four starter skill-shot hotbar slots (indices 0..3).
    constexpr std::array<SDL_Scancode, game_core::kSkillSlotCount> kSkillScancodes{{
        SDL_SCANCODE_1,
        SDL_SCANCODE_2,
        SDL_SCANCODE_3,
        SDL_SCANCODE_4}};
    for (std::size_t slot{0U}; slot < game_core::kSkillSlotCount; ++slot) {
        frame.skill_held[slot] = is_scancode_pressed(key_state, num_keys, kSkillScancodes[slot]);
    }
}

/**
 * @brief Computes frame.jump_pressed from frame.jump_held and updates state.prev_jump_held.
 *
 * @param state Persistent cross-frame input state storing previous jump held status.
 * @param frame Target InputFrame whose jump_pressed rising edge is written.
 */
void update_jump_pressed_edge(InputPollState& state, game_core::InputFrame& frame) noexcept {
    // Rising edge fires strictly on false -> true transitions for deterministic jump buffering.
    frame.jump_pressed = frame.jump_held && (!state.prev_jump_held);
    state.prev_jump_held = frame.jump_held;
}

/**
 * @brief Computes rising edges for skill keys 1-4 and toggles crosshair camera mode on Tab press.
 *
 * @param state Persistent cross-frame input state storing previous skill/toggle flags and mode.
 * @param toggle_key_held Live held state of the crosshair camera toggle key (Tab).
 * @param frame Target InputFrame whose skill_pressed and crosshair_cam_active fields are updated.
 */
void update_skill_and_camera_edges(
    InputPollState& state,
    const bool toggle_key_held,
    game_core::InputFrame& frame) noexcept {
    // Fire each skill slot's rising edge strictly on false -> true key transitions.
    for (std::size_t slot{0U}; slot < game_core::kSkillSlotCount; ++slot) {
        frame.skill_pressed[slot] = frame.skill_held[slot] && (!state.prev_skill_held[slot]);
        state.prev_skill_held[slot] = frame.skill_held[slot];
    }

    // Toggle crosshair mouse-look mode strictly on Tab rising edge so holding Tab never oscillates.
    if (toggle_key_held && (!state.prev_crosshair_toggle_held)) {
        state.crosshair_cam_active = !state.crosshair_cam_active;
    }
    state.prev_crosshair_toggle_held = toggle_key_held;
    frame.crosshair_cam_active = state.crosshair_cam_active;
}

/**
 * @brief Drains SDL3 events, samples mouse/keyboard state, manages relative mouse orbit capture,
 *        and builds a validated 3D Hybrid MMO InputFrame.
 *
 * @param window Optional SDL_Window used to toggle relative mouse mode during orbit/crosshair look.
 * @param state Caller-owned cross-frame state tracking jump/skill edges, crosshair mode, and viewport.
 * @param tick_index Monotonic simulation tick index stamped onto the returned InputFrame.
 * @param dt_seconds Fixed simulation timestep in seconds stamped onto the returned InputFrame.
 * @return Populated game_core::InputFrame ready for simulation.
 */
game_core::InputFrame poll_input_frame(
    SDL_Window* const window,
    InputPollState& state,
    const std::uint64_t tick_index,
    const float dt_seconds) noexcept {
    // Seed frame metadata, active crosshair mode, and last known viewport bounds from poll state.
    game_core::InputFrame frame{};
    frame.tick_index = tick_index;
    frame.dt_seconds = dt_seconds;
    frame.crosshair_cam_active = state.crosshair_cam_active;
    frame.viewport_width =
        (state.viewport_width > 0U) ? state.viewport_width : game_core::kDefaultViewportWidth;
    frame.viewport_height =
        (state.viewport_height > 0U) ? state.viewport_height : game_core::kDefaultViewportHeight;

    // Sample live mouse button masks before draining events so held buttons carry across frames
    // while newly queued press/release/motion events override cleanly in chronological order.
    const SDL_MouseButtonFlags mouse_mask{SDL_GetMouseState(nullptr, nullptr)};
    frame.mouse_left_held = (mouse_mask & SDL_BUTTON_LMASK) != 0U;
    frame.mouse_right_held = (mouse_mask & SDL_BUTTON_RMASK) != 0U;

    // Drain every queued SDL3 event so quit, mouse drag/wheel, and resize events are never missed.
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        apply_sdl_event(event, frame);
    }

    // Persist any valid viewport resize back into caller state for subsequent ticks.
    if ((frame.viewport_width > 0U) && (frame.viewport_height > 0U)) {
        state.viewport_width = frame.viewport_width;
        state.viewport_height = frame.viewport_height;
    }

    // Sample live keyboard snapshot and derive rising-edge jump, skill, and Tab crosshair toggle state.
    int num_keys{0};
    const bool* const keys{SDL_GetKeyboardState(&num_keys)};
    apply_keyboard_state(keys, num_keys, frame);
    update_jump_pressed_edge(state, frame);
    const bool tab_held{
        (keys != nullptr) && (num_keys > 0) && is_scancode_pressed(keys, num_keys, SDL_SCANCODE_TAB)};
    update_skill_and_camera_edges(state, tab_held, frame);

    // Best-effort toggle of relative mouse capture during LMB/RMB drags or crosshair mouse-look mode.
    const bool wants_orbit_capture{
        frame.mouse_left_held || frame.mouse_right_held || frame.crosshair_cam_active};
    if ((window != nullptr) && (wants_orbit_capture != state.relative_mouse_active)) {
        if (SDL_SetWindowRelativeMouseMode(window, wants_orbit_capture)) {
            state.relative_mouse_active = wants_orbit_capture;
        }
    }

    return frame;
}

/**
 * @brief Backward-compatible 2-argument poll overload kept until the 3D main.cpp cutover.
 *
 * @param tick_index Monotonic simulation tick index stamped onto the returned InputFrame.
 * @param dt_seconds Fixed simulation timestep in seconds stamped onto the returned InputFrame.
 * @return Populated game_core::InputFrame ready to pass into game_core::tick().
 */
game_core::InputFrame poll_input_frame(
    const std::uint64_t tick_index,
    const float dt_seconds) noexcept {
    // Delegate to the stateful 3D poller using a transient local state with no window capture.
    InputPollState transient_state{};
    return poll_input_frame(nullptr, transient_state, tick_index, dt_seconds);
}

}  // namespace platform_sdl3
