#include "simulation.hpp"

#include <cmath>

namespace game_core {

namespace {

// 0.5F computes the exact geometric center offset without double promotion.
constexpr float kHalfFactor{0.5F};

// Dark slate (24, 28, 38, 255) specified by Issue #5 for high contrast with arena and player.
constexpr ColorRgba kBackgroundColor{24U, 28U, 38U, 255U};

// Muted cool light-slate (140, 152, 176, 255) frames the arena cleanly without competing
// visually with the brighter emerald/gold player rectangle.
constexpr ColorRgba kArenaBorderColor{140U, 152U, 176U, 255U};

/**
 * @brief Validates that a single-precision value is finite and strictly greater than zero.
 *
 * @param value Scalar quantity to validate.
 * @return true if value is finite and > 0.0F; false otherwise.
 */
[[nodiscard]] bool is_positive_finite(const float value) noexcept {
    return std::isfinite(value) && (value > 0.0F);
}

/**
 * @brief Emits the ordered frame draw commands for the current WorldState.
 *
 * Pushes Clear (background), OutlineRect (arena border), and FillRect (player) into
 * out_commands and propagates any buffer-full error immediately.
 *
 * @param world Read-only simulation state to visualize.
 * @param out_commands Destination render command buffer (already cleared by caller).
 * @return ErrorCode::Ok if all three commands were pushed; otherwise the push ErrorCode.
 */
[[nodiscard]] ErrorCode emit_world_render_commands(
    const WorldState& world,
    RenderCommandBuffer& out_commands) noexcept {
    // Emit step 1: clear the viewport to the dark slate background color.
    const ErrorCode clear_status{out_commands.push(make_clear_command(kBackgroundColor))};
    if (clear_status != ErrorCode::Ok) {
        return clear_status;
    }

    // Emit step 2: outline the playable arena perimeter from (0, 0) to (arena_width, arena_height).
    const RectF arena_rect{0.0F, 0.0F, world.arena_width, world.arena_height};
    const ErrorCode border_status{
        out_commands.push(make_outline_rect_command(arena_rect, kArenaBorderColor))};
    if (border_status != ErrorCode::Ok) {
        return border_status;
    }

    // Select the player fill color based on whether the primary action is currently active.
    const ColorRgba player_color{world.action_active ? world.player.action_color : world.player.color};
    const RectF player_rect{
        world.player.position.x,
        world.player.position.y,
        world.player.size.x,
        world.player.size.y};

    // Emit step 3: draw the solid player rectangle at its clamped arena position.
    return out_commands.push(make_fill_rect_command(player_rect, player_color));
}

}  // namespace

/**
 * @brief Initializes a WorldState with validated arena bounds and centers the player.
 *
 * @param world WorldState instance to initialize in place.
 * @param arena_width Playable arena width in pixels (must be finite and >= world.player.size.x).
 * @param arena_height Playable arena height in pixels (must be finite and >= world.player.size.y).
 * @return ErrorCode::Ok on valid dimensions; ErrorCode::InvalidArgument otherwise.
 */
ErrorCode init_world(
    WorldState& world,
    const float arena_width,
    const float arena_height) noexcept {
    // Verify player dimensions are finite and positive before comparing arena bounds against them.
    if ((!is_positive_finite(world.player.size.x)) || (!is_positive_finite(world.player.size.y))) {
        return ErrorCode::InvalidArgument;
    }

    // Verify player movement speed is finite and non-negative so integration stays deterministic.
    if ((!std::isfinite(world.player.speed_px_per_sec)) || (world.player.speed_px_per_sec < 0.0F)) {
        return ErrorCode::InvalidArgument;
    }

    // Verify arena width and height are finite and large enough to contain the player sprite.
    if ((!std::isfinite(arena_width)) || (!std::isfinite(arena_height)) ||
        (arena_width < world.player.size.x) || (arena_height < world.player.size.y)) {
        return ErrorCode::InvalidArgument;
    }

    // Commit validated arena dimensions and center the player inside the playable bounds.
    world.arena_width = arena_width;
    world.arena_height = arena_height;
    world.player.position = Vec2f{
        (arena_width - world.player.size.x) * kHalfFactor,
        (arena_height - world.player.size.y) * kHalfFactor};
    world.tick_count = 0ULL;
    world.action_active = false;
    world.initialized = true;
    return ErrorCode::Ok;
}

/**
 * @brief Advances the simulation by one validated input tick and emits render commands.
 *
 * @param world Mutable simulation state to step forward.
 * @param input Fixed-size player input snapshot for this tick.
 * @param out_commands Caller-owned render command buffer populated with frame draw commands.
 * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument on invalid world/input, or
 *         ErrorCode::BufferFull if out_commands cannot hold the emitted commands.
 */
ErrorCode tick(
    WorldState& world,
    const InputFrame& input,
    RenderCommandBuffer& out_commands) noexcept {
    // Clear caller buffer immediately so failed ticks never leave stale frame commands behind.
    out_commands.clear();

    // Reject simulation steps on an uninitialized world to prevent operating on unvalidated bounds.
    if (!world.initialized) {
        return ErrorCode::InvalidArgument;
    }

    // Validate input timing bounds before integrating player position.
    const ErrorCode input_status{validate_input_frame(input)};
    if (input_status != ErrorCode::Ok) {
        return input_status;
    }

    // Integrate normalized player movement and clamp position inside the playable arena.
    const Vec2f direction{compute_move_direction(input)};
    const float step_distance{world.player.speed_px_per_sec * input.dt_seconds};
    const float max_x{world.arena_width - world.player.size.x};
    const float max_y{world.arena_height - world.player.size.y};
    world.player.position.x =
        clamp_float(world.player.position.x + (direction.x * step_distance), 0.0F, max_x);
    world.player.position.y =
        clamp_float(world.player.position.y + (direction.y * step_distance), 0.0F, max_y);

    // Record action toggle state and advance the deterministic tick counter.
    world.action_active = input.action_primary;
    ++world.tick_count;

    // Emit the frame's ordered render commands and propagate any buffer error.
    return emit_world_render_commands(world, out_commands);
}

}  // namespace game_core
