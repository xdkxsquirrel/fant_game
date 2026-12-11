#ifndef FANT_GAME_GAME_CORE_SIMULATION_HPP
#define FANT_GAME_GAME_CORE_SIMULATION_HPP

#include "input_frame.hpp"
#include "render_command.hpp"
#include "types.hpp"

#include <cstdint>

namespace game_core {

/**
 * @brief Simulation state and visual appearance for the controllable player avatar.
 */
struct PlayerState {
    Vec2f position{0.0F, 0.0F};  ///< Top-left world/arena coordinate in pixels; centered on init.
    // 32.0F x 32.0F is a standard 32-pixel 2D sprite footprint that fits comfortably in 800x600.
    Vec2f size{32.0F, 32.0F};
    // 220.0F px/s crosses an 800 px arena in ~3.6 s for responsive, controllable 2D movement.
    float speed_px_per_sec{220.0F};
    // Opaque emerald green (80, 200, 120, 255) gives high contrast on the dark slate background.
    ColorRgba color{80U, 200U, 120U, 255U};
    // Opaque golden amber (240, 196, 64, 255) clearly highlights an active primary action.
    ColorRgba action_color{240U, 196U, 64U, 255U};
};

/**
 * @brief Complete deterministic simulation state for the bounded 2D arena world.
 */
struct WorldState {
    // 800.0F x 600.0F matches the default 4:3 window dimensions used by platform_sdl3.
    float arena_width{800.0F};
    float arena_height{600.0F};
    PlayerState player{};              ///< Controllable player entity state.
    std::uint64_t tick_count{0ULL};    ///< Total completed simulation ticks since init_world().
    bool action_active{false};         ///< Whether the primary action was held on the latest tick.
    bool initialized{false};           ///< Guard flag preventing tick() before init_world().
};

/**
 * @brief Initializes a WorldState with validated arena bounds and centers the player.
 *
 * @param world WorldState instance to initialize in place.
 * @param arena_width Playable arena width in pixels (must be finite and >= world.player.size.x).
 * @param arena_height Playable arena height in pixels (must be finite and >= world.player.size.y).
 * @return ErrorCode::Ok on valid dimensions; ErrorCode::InvalidArgument otherwise.
 */
[[nodiscard]] ErrorCode init_world(WorldState& world, float arena_width, float arena_height) noexcept;

/**
 * @brief Advances the simulation by one validated input tick and emits render commands.
 *
 * Always clears out_commands at entry. Validates world initialization and input timing,
 * integrates clamped player motion, updates action/tick state, and pushes Clear, OutlineRect,
 * and FillRect draw commands into out_commands.
 *
 * @param world Mutable simulation state to step forward.
 * @param input Validated fixed-size player input snapshot for this tick.
 * @param out_commands Caller-owned render command buffer populated with frame draw commands.
 * @return ErrorCode::Ok on success, ErrorCode::InvalidArgument on invalid world/input, or
 *         ErrorCode::BufferFull if out_commands cannot hold the emitted commands.
 */
[[nodiscard]] ErrorCode tick(
    WorldState& world,
    const InputFrame& input,
    RenderCommandBuffer& out_commands) noexcept;

}  // namespace game_core

#endif  // FANT_GAME_GAME_CORE_SIMULATION_HPP
