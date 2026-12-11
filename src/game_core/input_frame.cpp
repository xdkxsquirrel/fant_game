#include "input_frame.hpp"

#include <cmath>

namespace game_core {

/**
 * @brief Validates that an InputFrame carries a finite, strictly positive, bounded timestep.
 *
 * @param input Snapshot of player input and step timing for the current tick.
 * @return ErrorCode::Ok if input.dt_seconds is finite and in (0.0F, kMaxDeltaSeconds];
 *         ErrorCode::InvalidArgument otherwise.
 */
ErrorCode validate_input_frame(const InputFrame& input) noexcept {
    // Reject NaN and +/-Infinity timesteps before checking numeric bounds.
    if (!std::isfinite(input.dt_seconds)) {
        return ErrorCode::InvalidArgument;
    }

    // Reject zero or negative timesteps because simulation time must advance strictly forward.
    if (input.dt_seconds <= 0.0F) {
        return ErrorCode::InvalidArgument;
    }

    // Reject timesteps exceeding kMaxDeltaSeconds to guard against spiral-of-death hitches.
    if (input.dt_seconds > kMaxDeltaSeconds) {
        return ErrorCode::InvalidArgument;
    }

    // All timestep invariants hold, so the input frame is valid for simulation.
    return ErrorCode::Ok;
}

/**
 * @brief Converts directional movement flags into a normalized 2D screen-space direction vector.
 *
 * @param input Snapshot of player directional input flags.
 * @return Unit-length movement direction in screen-space Y-down coordinates, or (0.0F, 0.0F)
 *         when no net movement is requested.
 */
Vec2f compute_move_direction(const InputFrame& input) noexcept {
    // 1.0F represents a full unit contribution along a single digital cardinal axis;
    // adding +1.0F and -1.0F for opposing inputs cancels cleanly to exact 0.0F.
    constexpr float kAxisUnitStep{1.0F};

    // Accumulate horizontal and vertical digital intent independently so opposing keys cancel.
    float axis_x{0.0F};
    float axis_y{0.0F};

    // Rightward input contributes positively along screen-space +X.
    if (input.move_right) {
        axis_x += kAxisUnitStep;
    }

    // Leftward input contributes negatively along screen-space -X.
    if (input.move_left) {
        axis_x -= kAxisUnitStep;
    }

    // Downward input contributes positively along screen-space +Y (Y-down convention).
    if (input.move_down) {
        axis_y += kAxisUnitStep;
    }

    // Upward input contributes negatively along screen-space -Y (Y-down convention).
    if (input.move_up) {
        axis_y -= kAxisUnitStep;
    }

    // Normalize the combined axis vector so diagonal movement matches cardinal speed.
    return normalize_vec2(Vec2f{axis_x, axis_y});
}

}  // namespace game_core
