#include "render_command.hpp"

#include <iterator>

namespace game_core {

/**
 * @brief Constructs a Clear render command filled with the requested background color.
 *
 * @param color RGBA clear color applied to the entire viewport.
 * @return A RenderCommand with type RenderCommandType::Clear, zeroed rect, and the given color.
 */
RenderCommand make_clear_command(const ColorRgba& color) noexcept {
    // Clear operates on the full render target, so rect stays default-zeroed.
    return RenderCommand{RenderCommandType::Clear, RectF{}, color};
}

/**
 * @brief Constructs a FillRect render command for a solid axis-aligned rectangle.
 *
 * @param rect Axis-aligned rectangle bounds in screen-space pixels.
 * @param color Solid RGBA fill color.
 * @return A RenderCommand with type RenderCommandType::FillRect and the specified geometry/color.
 */
RenderCommand make_fill_rect_command(const RectF& rect, const ColorRgba& color) noexcept {
    // Package the geometry and color into a flat value command for filled rendering.
    return RenderCommand{RenderCommandType::FillRect, rect, color};
}

/**
 * @brief Constructs an OutlineRect render command for an axis-aligned rectangle border.
 *
 * @param rect Axis-aligned rectangle bounds in screen-space pixels.
 * @param color RGBA stroke color for the border.
 * @return A RenderCommand with type RenderCommandType::OutlineRect and the specified geometry/color.
 */
RenderCommand make_outline_rect_command(const RectF& rect, const ColorRgba& color) noexcept {
    // Package the geometry and color into a flat value command for outline rendering.
    return RenderCommand{RenderCommandType::OutlineRect, rect, color};
}

/**
 * @brief Resets the active command count to zero so the buffer can be reused next frame.
 */
void RenderCommandBuffer::clear() noexcept {
    // Logical reset in O(1) time without reallocating or touching fixed backing storage.
    count_ = 0U;
}

/**
 * @brief Appends a RenderCommand to the buffer if capacity remains.
 *
 * @param command Draw command to copy into the next available slot.
 * @return ErrorCode::Ok if stored, or ErrorCode::BufferFull when the buffer is already full.
 */
ErrorCode RenderCommandBuffer::push(const RenderCommand& command) noexcept {
    // Reject writes once fixed capacity is reached so memory usage remains strictly bounded.
    if (count_ >= kCapacity) {
        return ErrorCode::BufferFull;
    }

    // Advance an iterator to the verified in-bounds slot without unchecked operator[] indexing.
    const auto slot{std::next(commands_.begin(), static_cast<std::ptrdiff_t>(count_))};
    *slot = command;
    ++count_;
    return ErrorCode::Ok;
}

/**
 * @brief Returns the number of active commands currently stored in the buffer.
 *
 * @return Current element count in [0, kCapacity].
 */
std::size_t RenderCommandBuffer::size() const noexcept {
    return count_;
}

/**
 * @brief Retrieves a copy of the command at the given index with full bounds checking.
 *
 * @param index Zero-based index into the active commands.
 * @return Copy of the stored RenderCommand if index < size(); std::nullopt otherwise.
 */
std::optional<RenderCommand> RenderCommandBuffer::get(const std::size_t index) const noexcept {
    // Reject indices at or past the active count (and defensively past fixed capacity).
    if ((index >= count_) || (index >= kCapacity)) {
        return std::nullopt;
    }

    // Read the verified in-bounds element via iterator offset (no exceptions, no unchecked []).
    const auto slot{std::next(commands_.cbegin(), static_cast<std::ptrdiff_t>(index))};
    return *slot;
}

}  // namespace game_core
