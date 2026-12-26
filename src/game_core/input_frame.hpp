#ifndef FANT_GAME_GAME_CORE_INPUT_FRAME_HPP
#define FANT_GAME_GAME_CORE_INPUT_FRAME_HPP

#include "types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace game_core {

// 0.25 s (250 ms) matches platform_sdl3::FrameClock's spiral-of-death frame clamp
// and prevents excessive single-tick displacement or tunneling after a frame hitch.
inline constexpr float kMaxDeltaSeconds{0.25F};

// 1280 x 720 defines the default 16:9 HD viewport dimensions used to compute 3D camera aspect ratio.
inline constexpr std::uint32_t kDefaultViewportWidth{1280U};
inline constexpr std::uint32_t kDefaultViewportHeight{720U};

// 4U maps the four starter skill-shot hotbar slots (keys 1-4: Slash, Thrust, Bolt, Dodge).
inline constexpr std::size_t kSkillSlotCount{4U};

/**
 * @brief Fixed-size, platform-agnostic snapshot of player input for a single simulation tick.
 *
 * Keeps SDL3 scancodes, mouse masks, events, and OS types out of src/game_core/. Every field
 * is explicitly initialized so default-constructed frames represent a valid idle tick.
 */
struct InputFrame {
    bool move_up{false};                                  ///< Forward/upward movement intent.
    bool move_down{false};                                ///< Backward/downward movement intent.
    bool move_left{false};                                ///< Leftward/strafe-left movement intent.
    bool move_right{false};                               ///< Rightward/strafe-right movement intent.
    bool action_primary{false};                           ///< Legacy primary action state (Space).
    bool quit_requested{false};                           ///< Whether the platform requested exit.
    std::uint64_t tick_index{0ULL};                       ///< Monotonic simulation tick index.
    float dt_seconds{kFixedTimestepSeconds};              ///< Elapsed step duration (default 1/60 s).
    float look_delta_x{0.0F};                             ///< Horizontal orbit drag delta (+X right).
    float look_delta_y{0.0F};                             ///< Vertical orbit drag delta (+Y down).
    float zoom_delta{0.0F};                               ///< Scroll wheel ticks (+zoom in, -out).
    bool mouse_left_held{false};                          ///< LMB held (free-orbit / LMB+RMB run).
    bool mouse_right_held{false};                         ///< RMB held (steer-orbit & facing lock).
    bool jump_held{false};                                ///< Jump key held state (Space).
    bool jump_pressed{false};                             ///< Jump rising edge on this tick.
    bool sprint_held{false};                              ///< Sprint key held state (Left/Right Shift).
    std::array<bool, kSkillSlotCount> skill_held{};       ///< Held state for skill keys 1-4 (slots 0-3).
    std::array<bool, kSkillSlotCount> skill_pressed{};    ///< Rising edge for skill keys 1-4 this tick.
    bool crosshair_cam_active{false};                     ///< True when free mouse-look crosshair is on.
    std::uint32_t viewport_width{kDefaultViewportWidth};  ///< Drawable viewport width in px (> 0).
    std::uint32_t viewport_height{kDefaultViewportHeight}; ///< Drawable viewport height in px (> 0).
};

/**
 * @brief Validates an InputFrame's timestep, analog look/zoom deltas, and viewport bounds.
 *
 * @param input Snapshot of player input, timing, and viewport dimensions for the current tick.
 * @return ErrorCode::Ok when dt_seconds is finite in (0, kMaxDeltaSeconds], look/zoom deltas are
 *         finite, and viewport dimensions are strictly positive; ErrorCode::InvalidArgument otherwise.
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
