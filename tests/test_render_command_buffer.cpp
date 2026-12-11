#include "render_command.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <type_traits>

// Compile-time checks verifying the flat command value contract and fixed buffer capacity.
static_assert(
    std::is_trivially_copyable<game_core::RenderCommand>::value,
    "RenderCommand must be trivially copyable");
static_assert(
    game_core::RenderCommandBuffer::kCapacity == 256U,
    "RenderCommandBuffer::kCapacity must match specification (256)");

namespace {

// 1.0e-5F tolerance provides safe float comparison headroom for rectangle coordinates.
constexpr float kTolerance{1.0e-5F};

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
 * @brief Evaluates a test assertion and prints a failure line to stderr when false.
 *
 * @param condition Assertion result to validate.
 * @param message Human-readable diagnostic logged if condition is false.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* message) noexcept {
    // Log failures immediately so CTest output pinpoints the exact assertion that failed.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Compares two RectF values component-by-component within kTolerance.
 *
 * @param lhs First rectangle to compare.
 * @param rhs Second rectangle to compare.
 * @return true if all four rectangle fields match within kTolerance; false otherwise.
 */
[[nodiscard]] bool rect_equals(const game_core::RectF& lhs, const game_core::RectF& rhs) noexcept {
    return nearly_equal(lhs.x, rhs.x, kTolerance) && nearly_equal(lhs.y, rhs.y, kTolerance) &&
           nearly_equal(lhs.width, rhs.width, kTolerance) &&
           nearly_equal(lhs.height, rhs.height, kTolerance);
}

/**
 * @brief Compares two ColorRgba values for exact byte-for-byte channel equality.
 *
 * @param lhs First color to compare.
 * @param rhs Second color to compare.
 * @return true if r, g, b, and a are identical; false otherwise.
 */
[[nodiscard]] bool color_equals(
    const game_core::ColorRgba& lhs,
    const game_core::ColorRgba& rhs) noexcept {
    return (lhs.r == rhs.r) && (lhs.g == rhs.g) && (lhs.b == rhs.b) && (lhs.a == rhs.a);
}

/**
 * @brief Verifies a newly constructed RenderCommandBuffer starts empty and rejects out-of-range reads.
 *
 * @return true if all initial-state assertions pass; false otherwise.
 */
[[nodiscard]] bool test_empty_buffer() noexcept {
    bool ok{true};

    // Verify initial size is 0, capacity matches kCapacity, and get() returns std::nullopt.
    const game_core::RenderCommandBuffer buffer{};
    ok = check(buffer.size() == 0U, "New RenderCommandBuffer starts with size 0") && ok;
    ok = check(
             buffer.capacity() == game_core::RenderCommandBuffer::kCapacity,
             "capacity() equals kCapacity") &&
         ok;
    ok = check(!buffer.get(0U).has_value(), "get(0) on empty buffer returns std::nullopt") && ok;
    ok = check(
             !buffer.get(game_core::RenderCommandBuffer::kCapacity).has_value(),
             "get(kCapacity) on empty buffer returns std::nullopt") &&
         ok;

    return ok;
}

/**
 * @brief Verifies Clear, OutlineRect, and FillRect commands preserve insertion order and payloads.
 *
 * @return true if all order and payload assertions pass; false otherwise.
 */
[[nodiscard]] bool test_insertion_order_and_payloads() noexcept {
    bool ok{true};

    // Distinct non-zero RGBA and geometry payloads chosen to catch any field swaps or truncation.
    constexpr game_core::ColorRgba kClearColor{24U, 28U, 38U, 255U};
    constexpr game_core::RectF kArenaRect{0.0F, 0.0F, 800.0F, 600.0F};
    constexpr game_core::ColorRgba kOutlineColor{200U, 210U, 220U, 255U};
    constexpr game_core::RectF kPlayerRect{120.5F, 240.25F, 32.0F, 48.0F};
    constexpr game_core::ColorRgba kPlayerColor{80U, 200U, 120U, 255U};

    // Push Clear, OutlineRect, and FillRect in canonical rendering order.
    game_core::RenderCommandBuffer buffer{};
    ok = check(
             buffer.push(game_core::make_clear_command(kClearColor)) == game_core::ErrorCode::Ok,
             "Push Clear command succeeds") &&
         ok;
    ok = check(
             buffer.push(game_core::make_outline_rect_command(kArenaRect, kOutlineColor)) ==
                 game_core::ErrorCode::Ok,
             "Push OutlineRect command succeeds") &&
         ok;
    ok = check(
             buffer.push(game_core::make_fill_rect_command(kPlayerRect, kPlayerColor)) ==
                 game_core::ErrorCode::Ok,
             "Push FillRect command succeeds") &&
         ok;

    // 3U reflects the three commands pushed above; index 3U must be out of range.
    constexpr std::size_t kExpectedCount{3U};
    ok = check(buffer.size() == kExpectedCount, "Buffer size equals 3 after three pushes") && ok;

    // Verify slot 0 contains the exact Clear command payload.
    const auto cmd0{buffer.get(0U)};
    ok = check(
             cmd0.has_value() && cmd0->type == game_core::RenderCommandType::Clear &&
                 rect_equals(cmd0->rect, game_core::RectF{}) &&
                 color_equals(cmd0->color, kClearColor),
             "Slot 0 preserves Clear command and color") &&
         ok;

    // Verify slot 1 contains the exact OutlineRect command payload.
    const auto cmd1{buffer.get(1U)};
    ok = check(
             cmd1.has_value() && cmd1->type == game_core::RenderCommandType::OutlineRect &&
                 rect_equals(cmd1->rect, kArenaRect) && color_equals(cmd1->color, kOutlineColor),
             "Slot 1 preserves OutlineRect command, rect, and color") &&
         ok;

    // Verify slot 2 contains the exact FillRect command payload.
    const auto cmd2{buffer.get(2U)};
    ok = check(
             cmd2.has_value() && cmd2->type == game_core::RenderCommandType::FillRect &&
                 rect_equals(cmd2->rect, kPlayerRect) && color_equals(cmd2->color, kPlayerColor),
             "Slot 2 preserves FillRect command, rect, and color") &&
         ok;

    // Verify reading one past the active count returns std::nullopt.
    ok = check(!buffer.get(kExpectedCount).has_value(), "get(size()) returns std::nullopt") && ok;

    return ok;
}

/**
 * @brief Verifies filling to kCapacity succeeds and pushing one extra returns BufferFull safely.
 *
 * @return true if all capacity and overflow boundary assertions pass; false otherwise.
 */
[[nodiscard]] bool test_capacity_and_overflow() noexcept {
    bool ok{true};

    // 255U masks the loop index into a valid std::uint8_t channel range [0, 255].
    constexpr std::size_t kByteMask{255U};
    // 10.0F and 20.0F are distinct non-zero rectangle dimensions for synthetic test entries.
    constexpr float kTestWidth{10.0F};
    constexpr float kTestHeight{20.0F};

    game_core::RenderCommandBuffer buffer{};

    // Fill every slot up to kCapacity with a uniquely identifiable FillRect command.
    for (std::size_t i{0U}; i < game_core::RenderCommandBuffer::kCapacity; ++i) {
        const float x_pos{static_cast<float>(i)};
        const auto channel{static_cast<std::uint8_t>(i & kByteMask)};
        const game_core::RectF rect{x_pos, x_pos, kTestWidth, kTestHeight};
        const game_core::ColorRgba color{channel, channel, channel, 255U};

        // Stop reporting spam if an unexpected push error occurs before capacity is reached.
        if (buffer.push(game_core::make_fill_rect_command(rect, color)) !=
            game_core::ErrorCode::Ok) {
            ok = check(false, "Push within kCapacity failed unexpectedly") && ok;
            break;
        }
    }

    ok = check(
             buffer.size() == game_core::RenderCommandBuffer::kCapacity,
             "Buffer size equals kCapacity when full") &&
         ok;

    // Attempt a (kCapacity + 1)-th push using a sentinel color to ensure no overwrite occurs.
    constexpr game_core::ColorRgba kOverflowSentinelColor{1U, 2U, 3U, 4U};
    const game_core::ErrorCode overflow_result{
        buffer.push(game_core::make_clear_command(kOverflowSentinelColor))};
    ok = check(
             overflow_result == game_core::ErrorCode::BufferFull,
             "(kCapacity + 1)-th push returns ErrorCode::BufferFull") &&
         ok;
    ok = check(
             buffer.size() == game_core::RenderCommandBuffer::kCapacity,
             "Overflow push does not change buffer size") &&
         ok;
    ok = check(
             !buffer.get(game_core::RenderCommandBuffer::kCapacity).has_value(),
             "get(kCapacity) remains std::nullopt when full") &&
         ok;

    // Verify every previously stored entry remained completely intact after overflow rejection.
    for (std::size_t i{0U}; i < game_core::RenderCommandBuffer::kCapacity; ++i) {
        const auto entry{buffer.get(i)};
        const float expected_x{static_cast<float>(i)};
        const auto expected_channel{static_cast<std::uint8_t>(i & kByteMask)};
        const game_core::RectF expected_rect{expected_x, expected_x, kTestWidth, kTestHeight};
        const game_core::ColorRgba expected_color{
            expected_channel, expected_channel, expected_channel, 255U};

        // Fail immediately if any prior slot was mutated or became unreadable.
        if (!entry.has_value() || (entry->type != game_core::RenderCommandType::FillRect) ||
            !rect_equals(entry->rect, expected_rect) ||
            !color_equals(entry->color, expected_color)) {
            ok = check(false, "Prior buffer entry corrupted after overflow push") && ok;
            break;
        }
    }

    return ok;
}

/**
 * @brief Verifies clear() resets size to 0 and permits clean refilling of the buffer.
 *
 * @return true if clear and refill assertions pass; false otherwise.
 */
[[nodiscard]] bool test_clear_and_refill() noexcept {
    bool ok{true};

    // Populate the buffer with initial commands before clearing.
    constexpr game_core::ColorRgba kInitialColor{10U, 20U, 30U, 255U};
    constexpr game_core::ColorRgba kRefillColor{90U, 100U, 110U, 255U};
    constexpr game_core::RectF kRefillRect{4.0F, 8.0F, 16.0F, 32.0F};

    game_core::RenderCommandBuffer buffer{};
    ok = check(
             buffer.push(game_core::make_clear_command(kInitialColor)) == game_core::ErrorCode::Ok,
             "Initial push before clear succeeds") &&
         ok;
    ok = check(
             buffer.push(game_core::make_clear_command(kInitialColor)) == game_core::ErrorCode::Ok,
             "Second push before clear succeeds") &&
         ok;

    // Clear the buffer and verify it reports empty with no readable elements.
    buffer.clear();
    ok = check(buffer.size() == 0U, "clear() resets size() to 0") && ok;
    ok = check(!buffer.get(0U).has_value(), "get(0) returns std::nullopt after clear()") && ok;

    // Refill after clear and confirm new payloads cleanly replace old slots.
    ok = check(
             buffer.push(game_core::make_outline_rect_command(kRefillRect, kRefillColor)) ==
                 game_core::ErrorCode::Ok,
             "Push after clear() succeeds") &&
         ok;
    ok = check(buffer.size() == 1U, "size() equals 1 after refilling one command") && ok;

    const auto refilled{buffer.get(0U)};
    ok = check(
             refilled.has_value() && refilled->type == game_core::RenderCommandType::OutlineRect &&
                 rect_equals(refilled->rect, kRefillRect) &&
                 color_equals(refilled->color, kRefillColor),
             "Refilled command at slot 0 matches new payload") &&
         ok;
    ok = check(!buffer.get(1U).has_value(), "Old slot 1 remains inaccessible after clear/refill") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_render_command_buffer CTest suite.
 *
 * @return 0 if all test groups succeed; 1 if any assertion fails.
 */
int main() {
    // Execute every test group so all assertion failures are reported together.
    bool all_ok{true};
    all_ok = test_empty_buffer() && all_ok;
    all_ok = test_insertion_order_and_payloads() && all_ok;
    all_ok = test_capacity_and_overflow() && all_ok;
    all_ok = test_clear_and_refill() && all_ok;
    return all_ok ? 0 : 1;
}
