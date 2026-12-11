#include "input_mapper.hpp"

#include "sdl_context.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace {

// 1.0e-6F tolerance verifies dt_seconds passes through poll_input_frame without drift.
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
 * @return true if all SDL event translation assertions pass; false otherwise.
 */
[[nodiscard]] bool test_sdl_event_translation() noexcept {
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

    // Non-Escape key-down (e.g., W) must NOT trigger quit_requested.
    SDL_Event w_down{};
    w_down.type = SDL_EVENT_KEY_DOWN;
    w_down.key.scancode = SDL_SCANCODE_W;
    game_core::InputFrame non_esc_frame{};
    platform_sdl3::apply_sdl_event(w_down, non_esc_frame);
    ok = check(
             !non_esc_frame.quit_requested,
             "Non-Escape SDL_EVENT_KEY_DOWN leaves quit_requested = false") &&
         ok;

    // Escape key-up must NOT trigger quit_requested.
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
 * @brief Verifies synthetic scancode tables map WASD, arrow keys, and Space accurately.
 *
 * @return true if all keyboard-to-InputFrame mapping assertions pass; false otherwise.
 */
[[nodiscard]] bool test_keyboard_state_mapping() noexcept {
    bool ok{true};

    // Allocate a full-size synthetic SDL3 boolean scancode table matching SDL_SCANCODE_COUNT.
    constexpr int kKeyCount{static_cast<int>(SDL_SCANCODE_COUNT)};
    std::array<bool, static_cast<std::size_t>(SDL_SCANCODE_COUNT)> keys{};

    // Verify WASD keys activate all four movement flags and leave action_primary false.
    keys.fill(false);
    keys[static_cast<std::size_t>(SDL_SCANCODE_W)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_S)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_A)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_D)] = true;
    game_core::InputFrame wasd_frame{};
    platform_sdl3::apply_keyboard_state(keys.data(), kKeyCount, wasd_frame);
    ok = check(
             wasd_frame.move_up && wasd_frame.move_down && wasd_frame.move_left &&
                 wasd_frame.move_right && (!wasd_frame.action_primary),
             "WASD scancodes map to move_up/down/left/right without action_primary") &&
         ok;

    // Verify arrow keys plus Space map to all four movement flags and action_primary.
    keys.fill(false);
    keys[static_cast<std::size_t>(SDL_SCANCODE_UP)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_DOWN)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_LEFT)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_RIGHT)] = true;
    keys[static_cast<std::size_t>(SDL_SCANCODE_SPACE)] = true;
    game_core::InputFrame arrows_frame{};
    platform_sdl3::apply_keyboard_state(keys.data(), kKeyCount, arrows_frame);
    ok = check(
             arrows_frame.move_up && arrows_frame.move_down && arrows_frame.move_left &&
                 arrows_frame.move_right && arrows_frame.action_primary,
             "Arrow scancodes and Space map to movement flags and action_primary") &&
         ok;

    // Verify an unmapped key (Q) does not activate any movement or action flag.
    keys.fill(false);
    keys[static_cast<std::size_t>(SDL_SCANCODE_Q)] = true;
    game_core::InputFrame unmapped_frame{};
    platform_sdl3::apply_keyboard_state(keys.data(), kKeyCount, unmapped_frame);
    ok = check(
             (!unmapped_frame.move_up) && (!unmapped_frame.move_down) &&
                 (!unmapped_frame.move_left) && (!unmapped_frame.move_right) &&
                 (!unmapped_frame.action_primary),
             "Unmapped scancode leaves all movement and action flags false") &&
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
    // 10 is smaller than SDL_SCANCODE_W (26), Space (44), and arrows (79-82) to test bounds guards.
    constexpr std::size_t kShortTableSize{10U};

    // Pre-set move_up = true so we can verify invalid calls leave existing flags untouched.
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

    // A short table where W (26) / Space (44) / Arrows (> 78) are out of range must read false safely.
    // Note: SDL_SCANCODE_A (4), SDL_SCANCODE_D (7) are < 10 and true in short_keys.
    game_core::InputFrame short_frame{};
    platform_sdl3::apply_keyboard_state(
        short_keys.data(),
        static_cast<int>(kShortTableSize),
        short_frame);
    ok = check(
             short_frame.move_left && short_frame.move_right && (!short_frame.move_up) &&
                 (!short_frame.move_down) && (!short_frame.action_primary),
             "Short key table safely bounds-checks scancodes >= num_keys") &&
         ok;

    return ok;
}

/**
 * @brief Verifies live poll_input_frame drains synthetic SDL_EVENT_QUIT under SDL_VIDEODRIVER=dummy.
 *
 * @return true if live SDL3 event-queue polling detects pushed quit event; false otherwise.
 */
[[nodiscard]] bool test_live_sdl_event_polling() noexcept {
    bool ok{true};

    // 42ULL is a distinct non-zero tick index confirming metadata passes through poll_input_frame.
    constexpr std::uint64_t kTestTickIndex{42ULL};

    const platform_sdl3::WindowConfig config{
        "Input Mapper Headless Test",
        kTestWindowWidth,
        kTestWindowHeight,
        false};
    const auto ctx{platform_sdl3::SdlContext::create(config)};
    ok = check(ctx.has_value(), "SdlContext::create succeeds under SDL_VIDEODRIVER=dummy") && ok;
    if (!ctx.has_value()) {
        return false;
    }

    // Push a synthetic SDL_EVENT_QUIT onto SDL3's event queue and verify poll_input_frame reads it.
    SDL_Event synthetic_quit{};
    synthetic_quit.type = SDL_EVENT_QUIT;
    ok = check(SDL_PushEvent(&synthetic_quit), "SDL_PushEvent queues synthetic SDL_EVENT_QUIT") &&
         ok;

    const game_core::InputFrame polled{
        platform_sdl3::poll_input_frame(kTestTickIndex, game_core::kFixedTimestepSeconds)};
    ok = check(polled.quit_requested, "poll_input_frame observes pushed SDL_EVENT_QUIT") && ok;
    ok = check(polled.tick_index == kTestTickIndex, "poll_input_frame preserves tick_index") && ok;
    ok = check(
             nearly_equal(polled.dt_seconds, game_core::kFixedTimestepSeconds, kTolerance),
             "poll_input_frame preserves dt_seconds") &&
         ok;

    // A follow-up poll with an empty queue must report quit_requested == false.
    const game_core::InputFrame next_polled{
        platform_sdl3::poll_input_frame(kTestTickIndex + 1ULL, game_core::kFixedTimestepSeconds)};
    ok = check(
             !next_polled.quit_requested,
             "poll_input_frame returns quit_requested == false once queue is drained") &&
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
    all_ok = test_sdl_event_translation() && all_ok;
    all_ok = test_keyboard_state_mapping() && all_ok;
    all_ok = test_keyboard_state_safety_guards() && all_ok;
    all_ok = test_live_sdl_event_polling() && all_ok;
    return all_ok ? 0 : 1;
}
