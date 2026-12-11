#ifndef FANT_GAME_GAME_CORE_INPUT_FRAME_HPP
#define FANT_GAME_GAME_CORE_INPUT_FRAME_HPP

#include "types.hpp"

#include <cstdint>

namespace game_core {

// 0.25 s (250 ms) matches platform_sdl3::FrameClock's spiral-of-death frame clamp
// and prevents excessive single-tick displacement or tunneling after a frame hitch.
inline constexpr float kMaxDeltaSeconds{0.25F};

/**
 * @brief Fixed-size, platform-agnostic snapshot of player input for a single simulation tick.
 *
 * Keeps SDL3 scancodes, events, and OS types out of src/game_core/. Every field is
 * explicitly initialized so default-constructed frames represent a valid idle tick.
 */
struct InputFrame {
    bool move_up{false};                        ///< Upward movement intent (screen-space -Y).
    bool move_down{false};                      ///< Downward movement intent (screen-space +Y).
    bool move_left{false};                      ///< Leftward movement intent (screen-space -X).
    bool move_right{false};                     ///< Rightward movement intent (screen-space +X).
    bool action_primary{false};                 ///< Primary player action trigger state.
    bool quit_requested{false};                 ///< Whether the platform requested a clean exit.
    std::uint64_t tick_index{0ULL};             ///< Monotonic simulation tick counter starting at 0.
    float dt_seconds{kFixedTimestepSeconds};    ///< Elapsed step duration in seconds (default 1/60 s).
};

/**
 * @brief Validates that an InputFrame carries a finite, strictly positive, bounded timestep.
 *
 * @param input Snapshot of player input and step timing for the current tick.
 * @return ErrorCode::Ok when input.dt_seconds is finite and within (0.0F, kMaxDeltaSeconds];
 *         ErrorCode::InvalidArgument otherwise.
 */
[[nodiscard]] ErrorCode validate_input_frame(const InputFrame& input) noexcept;

/**
 * @brief Converts directional movement flags into a normalized 2D screen-space direction vector.
 *
 * Uses screen-space Y-down coordinates (+X right, +Y down), cancels opposing horizontal or
 * vertical flags cleanly to 0.0F, and normalizes diagonals to unit length.
 *
 * @param input Snapshot of player directional input flags.
 * @return Normalized unit-length movement direction, or Vec2f{0.0F, 0.0F} when idle or cancelled.
 */
[[nodiscard]] Vec2f compute_move_direction(const InputFrame& input) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_INPUT_FRAME_HPP
