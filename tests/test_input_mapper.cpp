#include "input_mapper.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace {

// 1.0e-6F tolerance verifies analog mouse/wheel/dt floats pass through without drift.
constexpr float kTolerance{1.0e-6F};

// 640 x 480 window dimensions used when initializing a headless SdlContext for event-queue tests.
constexpr int kTestWindowWidth{640};
constexpr int kTestWindowHeight{480};

/**
 * @brief Checks whether two single-precision floats agree within an absolute tolerance.
 *
 * @param lhs First value to compare.
 * @param rhs Second value to compare.
 * @param tolerance Maximum allowed absolute difference.
 * @return true if |lhs - rhs| <= tolerance; false otherwise.
 */
[[nodiscard]] bool nearly_equal(const float lhs, const float rhs, const float tolerance) noexcept {
    return std::fabs(lhs - rhs) <= tolerance;
}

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
 * @brief Verifies SDL_EVENT_QUIT and Escape key-down set quit_requested while other events do not.
 *
 * @return true if all quit event translation assertions pass; false otherwise.
 */
[[nodiscard]] bool test_sdl_quit_event_translation() noexcept {
    bool ok{true};

    // SDL_EVENT_QUIT must set quit_requested to true.
    SDL_Event quit_event{};
    quit_event.type = SDL_EVENT_QUIT;
    game_core::InputFrame quit_frame{};
    platform_sdl3::apply_sdl_event(quit_event, quit_frame);
    ok = check(quit_frame.quit_requested, "SDL_EVENT_QUIT sets quit_requested = true") && ok;

    // Escape key-down must set quit_requested to true.
    SDL_Event esc_down{};
    esc_down.type = SDL_EVENT_KEY_DOWN;
    esc_down.key.scancode = SDL_SCANCODE_ESCAPE;
    game_core::InputFrame esc_frame{};
    platform_sdl3::apply_sdl_event(esc_down, esc_frame);
    ok = check(
             esc_frame.quit_requested,
             "SDL_EVENT_KEY_DOWN with SDL_SCANCODE_ESCAPE sets quit_requested = true") &&
         ok;

    // Non-Escape key-down (e.g., W) and Escape key-up must NOT trigger quit_requested.
    SDL_Event w_down{};
    w_down.type = SDL_EVENT_KEY_DOWN;
    w_down.key.scancode = SDL_SCANCODE_W;
    game_core::InputFrame non_esc_frame{};
    platform_sdl3::apply_sdl_event(w_down, non_esc_frame);
    ok = check(
             !non_esc_frame.quit_requested,
             "Non-Escape SDL_EVENT_KEY_DOWN leaves quit_requested = false") &&
         ok;

    SDL_Event esc_up{};
    esc_up.type = SDL_EVENT_KEY_UP;
    esc_up.key.scancode = SDL_SCANCODE_ESCAPE;
    game_core::InputFrame esc_up_frame{};
    platform_sdl3::apply_sdl_event(esc_up, esc_up_frame);
    ok = check(
             !esc_up_frame.quit_requested,
             "SDL_EVENT_KEY_UP with SDL_SCANCODE_ESCAPE leaves quit_requested = false") &&
         ok;

    return ok;
}

/**
 * @brief Verifies Hybrid MMO mouse motion gating, button transitions, wheel zoom, and resize events.
 *
 * @return true if all 3D mouse and window event assertions pass; false otherwise.
 */
[[nodiscard]] bool test_mouse_and_window_events() noexcept {
    bool ok{true};
    game_core::InputFrame frame{};

    // Free-cursor motion without LMB or RMB held must NOT accumulate look deltas.
    SDL_Event free_motion{};
    free_motion.type = SDL_EVENT_MOUSE_MOTION;
    free_motion.motion.state = 0U;
    free_motion.motion.xrel = 25.0F;
    free_motion.motion.yrel = -10.0F;
    platform_sdl3::apply_sdl_event(free_motion, frame);
    ok = check(
             frame.look_delta_x == 0.0F && frame.look_delta_y == 0.0F,
             "Free-cursor mouse motion without LMB/RMB held ignores look deltas") &&
         ok;

    // Holding RMB and moving mouse twice accumulates deltas cleanly.
    SDL_Event rmb_down{};
    rmb_down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    rmb_down.button.button = SDL_BUTTON_RIGHT;
    platform_sdl3::apply_sdl_event(rmb_down, frame);

    SDL_Event rmb_motion_1{};
    rmb_motion_1.type = SDL_EVENT_MOUSE_MOTION;
    rmb_motion_1.motion.state = SDL_BUTTON_RMASK;
    rmb_motion_1.motion.xrel = 12.5F;
    rmb_motion_1.motion.yrel = -4.25F;
    platform_sdl3::apply_sdl_event(rmb_motion_1, frame);

    SDL_Event rmb_motion_2{};
    rmb_motion_2.type = SDL_EVENT_MOUSE_MOTION;
    rmb_motion_2.motion.state = 0U;
    rmb_motion_2.motion.xrel = 3.5F;
    rmb_motion_2.motion.yrel = 1.25F;
    platform_sdl3::apply_sdl_event(rmb_motion_2, frame);

    ok = check(
             frame.mouse_right_held && (!frame.mouse_left_held) &&
                 nearly_equal(frame.look_delta_x, 16.0F, kTolerance) &&
                 nearly_equal(frame.look_delta_y, -3.0F, kTolerance),
             "RMB drag accumulates look_delta_x and look_delta_y across events") &&
         ok;

    // LMB press and RMB release update flags cleanly.
    SDL_Event lmb_down{};
    lmb_down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    lmb_down.button.button = SDL_BUTTON_LEFT;
    platform_sdl3::apply_sdl_event(lmb_down, frame);

    SDL_Event rmb_up{};
    rmb_up.type = SDL_EVENT_MOUSE_BUTTON_UP;
    rmb_up.button.button = SDL_BUTTON_RIGHT;
    platform_sdl3::apply_sdl_event(rmb_up, frame);
    ok = check(
             frame.mouse_left_held && (!frame.mouse_right_held),
             "LMB down and RMB up update mouse_left_held / mouse_right_held") &&
         ok;

    // Multiple mouse wheel events accumulate zoom_delta.
    SDL_Event wheel_in{};
    wheel_in.type = SDL_EVENT_MOUSE_WHEEL;
    wheel_in.wheel.y = 2.0F;
    platform_sdl3::apply_sdl_event(wheel_in, frame);

    SDL_Event wheel_out{};
    wheel_out.type = SDL_EVENT_MOUSE_WHEEL;
    wheel_out.wheel.y = -0.5F;
    platform_sdl3::apply_sdl_event(wheel_out, frame);
    ok = check(
             nearly_equal(frame.zoom_delta, 1.5F, kTolerance),
             "SDL_EVENT_MOUSE_WHEEL accumulates zoom_delta") &&
         ok;

    // Positive window resize updates viewport dimensions; zero/negative sizes are ignored.
    SDL_Event valid_resize{};
    valid_resize.type = SDL_EVENT_WINDOW_RESIZED;
    valid_resize.window.data1 = 1920;
    valid_resize.window.data2 = 1080;
    platform_sdl3::apply_sdl_event(valid_resize, frame);
    ok = check(
             frame.viewport_width == 1920U && frame.viewport_height == 1080U,
             "SDL_EVENT_WINDOW_RESIZED updates viewport dimensions") &&
         ok;

    SDL_Event zero_resize{};
    zero_resize.type = SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED;
    zero_resize.window.data1 = 0;
    zero_resize.window.data2 = 720;
    platform_sdl3::apply_sdl_event(zero_resize, frame);
    ok = check(
             frame.viewport_width == 1920U && frame.viewport_height == 1080U,
             "Zero-dimension resize event leaves previous valid viewport intact") &&
         ok;

    // Crosshair mouse-look mode must accumulate mouse motion even without LMB/RMB held.
    game_core::InputFrame crosshair_frame{};
    crosshair_frame.crosshair_cam_active = true;
    SDL_Event crosshair_motion{};
    crosshair_motion.type = SDL_EVENT_MOUSE_MOTION;
    crosshair_motion.motion.state = 0U;
    crosshair_motion.motion.xrel = -14.0F;
    crosshair_motion.motion.yrel = 7.5F;
    platform_sdl3::apply_sdl_event(crosshair_motion, crosshair_frame);
    ok = check(
             nearly_equal(crosshair_frame.look_delta_x, -14.0F, kTolerance) &&
                 nearly_equal(crosshair_frame.look_delta_y, 7.5F, kTolerance),
             "Crosshair mouse-look mode accumulates mouse motion without LMB/RMB held") &&
         ok;

    return ok;
}

/**
 * @brief Verifies synthetic scancode tables map WASD, arrows, Space (jump), Shift (sprint), and edges.
 *
 * @return true if all keyboard and rising-edge jump assertions pass; false otherwise.
 */
[[nodiscard]] bool test_keyboard_state_and_jump_edge() noexcept {
    bool ok{true};

    // Allocate a full-size synthetic SDL3 boolean scancode table matching SDL_SCANCODE_COUNT.
    constexpr int kKeyCount{static_cast<int>(SDL_SCANCODE_COUNT)};
    std::array<bool, static_cast<std::size_t>(SDL_SCANCODE_COUNT)> keys{};

    // Verify WASD + Left Shift activate movement and sprint_held without jump.
    keys.fill(false);
    keys[static_cast<std::size_t>(SDL_SCANCODE_W)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_S)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_A)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_D)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_LSHIFT)] = true;
    game_core::InputFrame wasd_frame{};
    platform_sdl3::apply_keyboard_state(keys.data(), kKeyCount, wasd_frame);
    ok = check(
             wasd_frame.move_up && wasd_frame.move_down && wasd_frame.move_left &&
                 wasd_frame.move_right && wasd_frame.sprint_held &&
                 (!wasd_frame.action_primary) && (!wasd_frame.jump_held),
             "WASD + LSHIFT map to movement and sprint_held") &&
         ok;

    // Verify arrow keys + Space + Right Shift map to movement, action_primary, jump_held, sprint.
    keys.fill(false);
    keys[static_cast<std::size_t>(SDL_SCANCODE_UP)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_DOWN)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_LEFT)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_RIGHT)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_SPACE)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_RSHIFT)] = true;
    game_core::InputFrame arrows_frame{};
    platform_sdl3::apply_keyboard_state(keys.data(), kKeyCount, arrows_frame);
    ok = check(
             arrows_frame.move_up && arrows_frame.move_down && arrows_frame.move_left &&
                 arrows_frame.move_right && arrows_frame.action_primary &&
                 arrows_frame.jump_held && arrows_frame.sprint_held,
             "Arrows, Space, and RSHIFT map to movement, jump_held, and sprint_held") &&
         ok;

    // Verify jump_pressed triggers strictly on the false -> true rising edge across frames.
    platform_sdl3::InputPollState edge_state{};
    game_core::InputFrame jump_frame_1{};
    jump_frame_1.jump_held = true;
    platform_sdl3::update_jump_pressed_edge(edge_state, jump_frame_1);
    ok = check(jump_frame_1.jump_pressed, "jump_pressed is true on initial Space press") && ok;

    game_core::InputFrame jump_frame_2{};
    jump_frame_2.jump_held = true;
    platform_sdl3::update_jump_pressed_edge(edge_state, jump_frame_2);
    ok = check(!jump_frame_2.jump_pressed, "jump_pressed is false while Space remains held") && ok;

    game_core::InputFrame jump_frame_3{};
    jump_frame_3.jump_held = false;
    platform_sdl3::update_jump_pressed_edge(edge_state, jump_frame_3);
    game_core::InputFrame jump_frame_4{};
    jump_frame_4.jump_held = true;
    platform_sdl3::update_jump_pressed_edge(edge_state, jump_frame_4);
    ok = check(
             (!jump_frame_3.jump_pressed) && jump_frame_4.jump_pressed,
             "jump_pressed re-triggers after Space release and re-press") &&
         ok;

    // Verify top-row keys 1-4 map cleanly to skill_held[0..3] with rising-edge skill_pressed.
    keys.fill(false);
    keys[static_cast<std::size_t>(SDL_SCANCODE_1)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_2)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_3)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_4)] = true;
    game_core::InputFrame skill_frame_1{};
    platform_sdl3::apply_keyboard_state(keys.data(), kKeyCount, skill_frame_1);
    platform_sdl3::InputPollState skill_state{};
    platform_sdl3::update_skill_and_camera_edges(skill_state, false, skill_frame_1);
    ok = check(
             skill_frame_1.skill_held[0U] && skill_frame_1.skill_held[1U] &&
                 skill_frame_1.skill_held[2U] && skill_frame_1.skill_held[3U] &&
                 skill_frame_1.skill_pressed[0U] && skill_frame_1.skill_pressed[1U] &&
                 skill_frame_1.skill_pressed[2U] && skill_frame_1.skill_pressed[3U] &&
                 (!skill_frame_1.crosshair_cam_active),
             "Keys 1-4 map to skill_held[0..3] and fire rising-edge skill_pressed[0..3]") &&
         ok;

    // Holding keys 1-4 across a second frame keeps skill_held true and clears skill_pressed.
    game_core::InputFrame skill_frame_2{};
    platform_sdl3::apply_keyboard_state(keys.data(), kKeyCount, skill_frame_2);
    platform_sdl3::update_skill_and_camera_edges(skill_state, true, skill_frame_2);
    ok = check(
             skill_frame_2.skill_held[0U] && skill_frame_2.skill_held[1U] &&
                 (!skill_frame_2.skill_pressed[0U]) && (!skill_frame_2.skill_pressed[1U]) &&
                 (!skill_frame_2.skill_pressed[2U]) && (!skill_frame_2.skill_pressed[3U]) &&
                 skill_frame_2.crosshair_cam_active,
             "Held keys 1-4 clear skill_pressed and Tab rising edge enables crosshair_cam_active") &&
         ok;

    // Holding Tab across another frame must NOT oscillate crosshair_cam_active; release + press toggles off.
    game_core::InputFrame tab_hold_frame{};
    platform_sdl3::update_skill_and_camera_edges(skill_state, true, tab_hold_frame);
    ok = check(
             tab_hold_frame.crosshair_cam_active,
             "Holding Tab across consecutive frames does not oscillate crosshair_cam_active") &&
         ok;

    game_core::InputFrame tab_release_frame{};
    platform_sdl3::update_skill_and_camera_edges(skill_state, false, tab_release_frame);
    game_core::InputFrame tab_toggle_off_frame{};
    platform_sdl3::update_skill_and_camera_edges(skill_state, true, tab_toggle_off_frame);
    ok = check(
             tab_release_frame.crosshair_cam_active && (!tab_toggle_off_frame.crosshair_cam_active),
             "Releasing and re-pressing Tab toggles crosshair_cam_active back off") &&
         ok;

    return ok;
}

/**
 * @brief Verifies nullptr, zero/negative num_keys, and short scancode tables are handled safely.
 *
 * @return true if all defensive guard assertions pass; false otherwise.
 */
[[nodiscard]] bool test_keyboard_state_safety_guards() noexcept {
    bool ok{true};

    // -1 tests explicit rejection of negative key-table lengths.
    constexpr int kNegativeKeyCount{-1};
    // 10 is smaller than SDL_SCANCODE_W (26), Space (44), Shift (225), and arrows (79-82).
    constexpr std::size_t kShortTableSize{10U};

    game_core::InputFrame null_frame{};
    null_frame.move_up = true;
    platform_sdl3::apply_keyboard_state(nullptr, static_cast<int>(SDL_SCANCODE_COUNT), null_frame);
    ok = check(null_frame.move_up, "nullptr key_state is ignored without modifying frame") && ok;

    std::array<bool, kShortTableSize> short_keys{};
    short_keys.fill(true);

    game_core::InputFrame zero_frame{};
    zero_frame.move_right = true;
    platform_sdl3::apply_keyboard_state(short_keys.data(), 0, zero_frame);
    ok = check(zero_frame.move_right, "num_keys == 0 is ignored without modifying frame") && ok;

    game_core::InputFrame neg_frame{};
    neg_frame.action_primary = true;
    platform_sdl3::apply_keyboard_state(short_keys.data(), kNegativeKeyCount, neg_frame);
    ok = check(neg_frame.action_primary, "num_keys < 0 is ignored without modifying frame") && ok;

    game_core::InputFrame short_frame{};
    platform_sdl3::apply_keyboard_state(
        short_keys.data(),
        static_cast<int>(kShortTableSize),
        short_frame);
    ok = check(
             short_frame.move_left && short_frame.move_right && (!short_frame.move_up) &&
                 (!short_frame.move_down) && (!short_frame.action_primary) &&
                 (!short_frame.jump_held) && (!short_frame.sprint_held) &&
                 (!short_frame.skill_held[0U]) && (!short_frame.skill_held[1U]) &&
                 (!short_frame.skill_held[2U]) && (!short_frame.skill_held[3U]),
             "Short key table safely bounds-checks scancodes >= num_keys including keys 1-4") &&
         ok;

    return ok;
}

/**
 * @brief Minimal RAII SDL3 dummy-window guard for headless event-queue unit tests.
 */
struct DummySdlWindowGuard {
    SDL_Window* window{nullptr};   ///< Owned headless SDL3 window handle.
    bool sdl_initialized{false};   ///< Tracks whether SDL_Quit() must run on exit.

    /**
     * @brief Tears down the dummy SDL3 window and video subsystem in reverse creation order.
     */
    ~DummySdlWindowGuard() noexcept {
        // Destroy window before shutting down SDL3 video.
        if (window != nullptr) {
            SDL_DestroyWindow(window);
            window = nullptr;
        }
        if (sdl_initialized) {
            SDL_Quit();
            sdl_initialized = false;
        }
    }

    /**
     * @brief Initializes SDL_INIT_VIDEO and creates a dummy window for event polling tests.
     *
     * @return true if SDL video and window creation both succeeded; false otherwise.
     */
    [[nodiscard]] bool init() noexcept {
        // Start SDL video under SDL_VIDEODRIVER=dummy.
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            return false;
        }
        sdl_initialized = true;
        window = SDL_CreateWindow("Input Mapper Headless Test", kTestWindowWidth, kTestWindowHeight, 0ULL);
        return window != nullptr;
    }
};

/**
 * @brief Verifies live 4-arg and backward-compatible 2-arg poll_input_frame under dummy video.
 *
 * @return true if live SDL3 event polling propagates quit, mouse drag, wheel, and resize state.
 */
[[nodiscard]] bool test_live_sdl_event_polling() noexcept {
    bool ok{true};

    // 42ULL is a distinct non-zero tick index confirming metadata passes through poll_input_frame.
    constexpr std::uint64_t kTestTickIndex{42ULL};

    DummySdlWindowGuard guard{};
    ok = check(guard.init(), "Dummy SDL3 window initializes under SDL_VIDEODRIVER=dummy") && ok;
    if (guard.window == nullptr) {
        return false;
    }

    // Queue synthetic resize, wheel, and RMB drag events and poll with stateful 4-arg overload.
    platform_sdl3::InputPollState poll_state{};
    SDL_Event resize_ev{};
    resize_ev.type = SDL_EVENT_WINDOW_RESIZED;
    resize_ev.window.data1 = 1600;
    resize_ev.window.data2 = 900;
    SDL_Event wheel_ev{};
    wheel_ev.type = SDL_EVENT_MOUSE_WHEEL;
    wheel_ev.wheel.y = -1.0F;
    SDL_Event rmb_down_ev{};
    rmb_down_ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    rmb_down_ev.button.button = SDL_BUTTON_RIGHT;
    SDL_Event motion_ev{};
    motion_ev.type = SDL_EVENT_MOUSE_MOTION;
    motion_ev.motion.state = SDL_BUTTON_RMASK;
    motion_ev.motion.xrel = 9.0F;
    motion_ev.motion.yrel = -3.0F;

    ok = check(
             SDL_PushEvent(&resize_ev) && SDL_PushEvent(&wheel_ev) &&
                 SDL_PushEvent(&rmb_down_ev) && SDL_PushEvent(&motion_ev),
             "SDL_PushEvent queues synthetic 3D input events") &&
         ok;

    const game_core::InputFrame polled_3d{platform_sdl3::poll_input_frame(
        guard.window,
        poll_state,
        kTestTickIndex,
        game_core::kFixedTimestepSeconds)};
    ok = check(
             polled_3d.viewport_width == 1600U && polled_3d.viewport_height == 900U &&
                 poll_state.viewport_width == 1600U && poll_state.viewport_height == 900U &&
                 nearly_equal(polled_3d.zoom_delta, -1.0F, kTolerance) &&
                 polled_3d.mouse_right_held &&
                 nearly_equal(polled_3d.look_delta_x, 9.0F, kTolerance) &&
                 nearly_equal(polled_3d.look_delta_y, -3.0F, kTolerance) &&
                 polled_3d.tick_index == kTestTickIndex &&
                 nearly_equal(polled_3d.dt_seconds, game_core::kFixedTimestepSeconds, kTolerance),
             "Stateful 4-arg poll_input_frame propagates resize, wheel, RMB drag, and metadata") &&
         ok;

    // Verify next tick persists the resized viewport in InputPollState even with no new events.
    const game_core::InputFrame persisted_frame{platform_sdl3::poll_input_frame(
        guard.window,
        poll_state,
        kTestTickIndex + 1ULL,
        game_core::kFixedTimestepSeconds)};
    ok = check(
             persisted_frame.viewport_width == 1600U && persisted_frame.viewport_height == 900U &&
                 persisted_frame.look_delta_x == 0.0F && persisted_frame.zoom_delta == 0.0F,
             "InputPollState persists viewport size while resetting per-frame deltas") &&
         ok;

    // Verify active crosshair_cam_active in InputPollState captures free mouse motion without LMB/RMB.
    poll_state.crosshair_cam_active = true;
    SDL_Event crosshair_motion_ev{};
    crosshair_motion_ev.type = SDL_EVENT_MOUSE_MOTION;
    crosshair_motion_ev.motion.state = 0U;
    crosshair_motion_ev.motion.xrel = 11.0F;
    crosshair_motion_ev.motion.yrel = -5.5F;
    ok = check(
             SDL_PushEvent(&crosshair_motion_ev),
             "SDL_PushEvent queues free mouse motion for crosshair mode test") &&
         ok;
    const game_core::InputFrame polled_crosshair{platform_sdl3::poll_input_frame(
        guard.window,
        poll_state,
        kTestTickIndex + 2ULL,
        game_core::kFixedTimestepSeconds)};
    ok = check(
             polled_crosshair.crosshair_cam_active &&
                 nearly_equal(polled_crosshair.look_delta_x, 11.0F, kTolerance) &&
                 nearly_equal(polled_crosshair.look_delta_y, -5.5F, kTolerance),
             "Live poll_input_frame accumulates free mouse motion while crosshair_cam_active is true") &&
         ok;

    // Verify backward-compatible 2-arg overload still detects pushed SDL_EVENT_QUIT cleanly.
    SDL_Event synthetic_quit{};
    synthetic_quit.type = SDL_EVENT_QUIT;
    ok = check(SDL_PushEvent(&synthetic_quit), "SDL_PushEvent queues synthetic SDL_EVENT_QUIT") &&
         ok;
    const game_core::InputFrame quit_polled{
        platform_sdl3::poll_input_frame(kTestTickIndex + 3ULL, game_core::kFixedTimestepSeconds)};
    ok = check(
             quit_polled.quit_requested && quit_polled.tick_index == (kTestTickIndex + 3ULL),
             "Backward-compatible 2-arg poll_input_frame observes pushed SDL_EVENT_QUIT") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_input_mapper headless CTest suite.
 *
 * @return 0 if all input mapper tests succeed; 1 if any assertion fails.
 */
int main() {
    // Run every test group unconditionally so all assertion failures print in one pass.
    bool all_ok{true};
    all_ok = test_sdl_quit_event_translation() && all_ok;
    all_ok = test_mouse_and_window_events() && all_ok;
    all_ok = test_keyboard_state_and_jump_edge() && all_ok;
    all_ok = test_keyboard_state_safety_guards() && all_ok;
    all_ok = test_live_sdl_event_polling() && all_ok;
    return all_ok ? 0 : 1;
}
