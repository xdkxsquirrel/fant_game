#ifndef FANT_GAME_GAME_CORE_RENDER_COMMAND_HPP
#define FANT_GAME_GAME_CORE_RENDER_COMMAND_HPP

#include "types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace game_core {

/**
 * @brief Discriminator identifying the draw operation encoded in a RenderCommand.
 *
 * Uses std::uint8_t for compact fixed-width storage across the core/platform boundary.
 */
enum class RenderCommandType : std::uint8_t {
    Clear = 0U,        ///< Clear the frame target using command.color (0 = default/first command).
    FillRect = 1U,     ///< Draw a solid filled rectangle using command.rect and command.color.
    OutlineRect = 2U   ///< Draw a 1-pixel rectangle outline using command.rect and command.color.
};

/**
 * @brief Flat, trivially copyable draw command emitted by game_core for platform rendering.
 *
 * Avoids raw unions and exception-throwing std::variant so commands remain deterministic,
 * MISRA-compliant, and safe under -fno-exceptions -fno-rtti.
 */
struct RenderCommand {
    RenderCommandType type{RenderCommandType::Clear};  ///< Draw operation type; defaults to Clear.
    RectF rect{};                                      ///< Geometry in screen pixels (unused for Clear).
    ColorRgba color{};                                 ///< RGBA color applied by the draw operation.
};

/**
 * @brief Constructs a Clear render command filled with the requested background color.
 *
 * @param color RGBA clear color applied to the entire viewport.
 * @return A RenderCommand with type RenderCommandType::Clear, zeroed rect, and the given color.
 */
[[nodiscard]] RenderCommand make_clear_command(const ColorRgba& color) noexcept;

/**
 * @brief Constructs a FillRect render command for a solid axis-aligned rectangle.
 *
 * @param rect Axis-aligned rectangle bounds in screen-space pixels.
 * @param color Solid RGBA fill color.
 * @return A RenderCommand with type RenderCommandType::FillRect and the specified geometry/color.
 */
[[nodiscard]] RenderCommand make_fill_rect_command(const RectF& rect, const ColorRgba& color) noexcept;

/**
 * @brief Constructs an OutlineRect render command for an axis-aligned rectangle border.
 *
 * @param rect Axis-aligned rectangle bounds in screen-space pixels.
 * @param color RGBA stroke color for the border.
 * @return A RenderCommand with type RenderCommandType::OutlineRect and the specified geometry/color.
 */
[[nodiscard]] RenderCommand make_outline_rect_command(const RectF& rect, const ColorRgba& color) noexcept;

/**
 * @brief Caller-owned, fixed-capacity buffer storing RenderCommand entries without heap allocation.
 *
 * Backed strictly by std::array so game_core::tick() can emit draw lists deterministically
 * with zero dynamic memory allocation or graphics API coupling.
 */
class RenderCommandBuffer {
public:
    // 256U accommodates the arena background, borders, entities, and HUD primitives for the
    // 2D framework (~6 KB total stack footprint) without requiring heap allocation.
    static constexpr std::size_t kCapacity{256U};

    /**
     * @brief Resets the active command count to zero so the buffer can be reused next frame.
     */
    void clear() noexcept;

    /**
     * @brief Appends a RenderCommand to the buffer if capacity remains.
     *
     * @param command Draw command to copy into the next available slot.
     * @return ErrorCode::Ok on success, or ErrorCode::BufferFull if size() == capacity().
     */
    [[nodiscard]] ErrorCode push(const RenderCommand& command) noexcept;

    /**
     * @brief Returns the number of active commands currently stored in the buffer.
     *
     * @return Current element count in [0, kCapacity].
     */
    [[nodiscard]] std::size_t size() const noexcept;

    /**
     * @brief Returns the compile-time maximum number of commands the buffer can hold.
     *
     * @return Fixed storage capacity (kCapacity).
     */
    [[nodiscard]] constexpr std::size_t capacity() const noexcept { return kCapacity; }

    /**
     * @brief Retrieves a copy of the command at the given index with full bounds checking.
     *
     * @param index Zero-based index into the active commands.
     * @return Copy of the stored RenderCommand if index < size(); std::nullopt otherwise.
     */
    [[nodiscard]] std::optional<RenderCommand> get(std::size_t index) const noexcept;

private:
    std::array<RenderCommand, kCapacity> commands_{};  ///< Fixed-size pre-allocated command storage.
    std::size_t count_{0U};                            ///< Active command count; defaults to empty (0).
};

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_RENDER_COMMAND_HPP
