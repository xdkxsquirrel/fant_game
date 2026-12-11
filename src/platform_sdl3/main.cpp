#include "frame_clock.hpp"
#include "input_mapper.hpp"
#include "renderer.hpp"
#include "sdl_context.hpp"
#include "simulation.hpp"

#include <SDL3/SDL.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>

namespace {

// 0 indicates clean shutdown via user quit or reaching the requested --max-frames limit.
constexpr int kExitSuccess{0};

// 1 indicates an unrecoverable runtime failure in SDL3 initialization, simulation, or rendering.
constexpr int kExitRuntimeError{1};

// 2 follows standard CLI conventions for malformed or unrecognized command-line arguments.
constexpr int kExitInvalidArgs{2};

// 800 x 600 matches the default 4:3 arena dimensions defined in game_core::WorldState.
constexpr int kWindowWidth{800};
constexpr int kWindowHeight{600};

// Base 10 parses human-readable decimal frame counts passed to --max-frames.
constexpr int kDecimalBase{10};

// 1 ms yields the thread slice when VSync is unavailable or no simulation step ran,
// preventing 100% CPU busy-spinning while keeping headless smoke runs fast.
constexpr std::uint32_t kIdleYieldMs{1U};

/**
 * @brief Parsed command-line configuration for the game_client executable.
 */
struct CliOptions {
    std::optional<std::uint64_t> max_frames{};  ///< Optional frame limit; std::nullopt runs until quit.
};

/**
 * @brief Prints command-line usage instructions for game_client to stderr.
 *
 * @param program_name Executable path or fallback display name shown in the usage line.
 */
void print_usage(const char* const program_name) noexcept {
    // Fall back to the canonical binary name if argv[0] is null or empty.
    const char* const name{
        ((program_name != nullptr) && (program_name[0] != '\0')) ? program_name : "game_client"};
    std::fprintf(stderr, "Usage: %s [--max-frames <positive-integer>]\n", name);
}

/**
 * @brief Parses a strictly positive base-10 unsigned 64-bit integer without whitespace or signs.
 *
 * @param text Null-terminated ASCII string to parse.
 * @param out_value Output parameter populated with the parsed value on success.
 * @return true if text consists solely of ASCII digits representing a value in [1, UINT64_MAX].
 */
[[nodiscard]] bool parse_positive_u64(const char* const text, std::uint64_t& out_value) noexcept {
    // Reject null or empty inputs immediately before inspecting characters.
    if ((text == nullptr) || (text[0] == '\0')) {
        return false;
    }

    // Require every character to be an ASCII decimal digit so leading spaces, signs, or suffixes fail.
    for (const char* cursor{text}; *cursor != '\0'; ++cursor) {
        // Reject any non-digit character rather than letting strtoull silently accept prefixes/signs.
        if ((*cursor < '0') || (*cursor > '9')) {
            return false;
        }
    }

    // Reset errno before calling strtoull so range overflow is detected reliably.
    errno = 0;
    char* end_ptr{nullptr};
    const unsigned long long parsed{std::strtoull(text, &end_ptr, kDecimalBase)};
    // Reject overflow, incomplete parses, or a zero frame limit.
    if ((errno == ERANGE) || (end_ptr == nullptr) || (*end_ptr != '\0') || (parsed == 0ULL)) {
        return false;
    }

    out_value = static_cast<std::uint64_t>(parsed);
    return true;
}

/**
 * @brief Parses and validates command-line arguments passed to main().
 *
 * Supports an optional `--max-frames <N>` flag where N is a positive uint64_t. Prints usage to
 * stderr and returns std::nullopt on any missing value, malformed integer, or unknown flag.
 *
 * @param argc Argument count forwarded from main().
 * @param argv Argument vector forwarded from main().
 * @return Populated CliOptions on valid arguments, or std::nullopt on invalid usage.
 */
[[nodiscard]] std::optional<CliOptions> parse_cli_args(
    const int argc,
    char* const argv[]) noexcept {
    CliOptions options{};
    const char* const program_name{((argc > 0) && (argv != nullptr)) ? argv[0] : nullptr};

    // Inspect each CLI token after argv[0], rejecting unrecognized flags or missing flag values.
    for (int i{1}; i < argc; ++i) {
        // Handle the optional --max-frames <N> flag.
        if ((argv[i] != nullptr) && (std::strcmp(argv[i], "--max-frames") == 0)) {
            // Require a following token for the frame count value.
            if ((i + 1) >= argc) {
                print_usage(program_name);
                return std::nullopt;
            }
            ++i;
            std::uint64_t parsed_frames{0ULL};
            // Validate that the supplied value is a strictly positive unsigned 64-bit integer.
            if (!parse_positive_u64(argv[i], parsed_frames)) {
                print_usage(program_name);
                return std::nullopt;
            }
            options.max_frames = parsed_frames;
        } else {
            // Reject any unsupported flag or unexpected positional argument.
            print_usage(program_name);
            return std::nullopt;
        }
    }

    return options;
}

/**
 * @brief Runs fixed-timestep simulation steps for the current host frame.
 *
 * @param world Mutable game_core simulation state advanced by each fixed step.
 * @param base_input Polled input snapshot for the current host frame.
 * @param steps Number of fixed simulation steps requested by FrameClock::advance().
 * @param tick_index Monotonic tick counter incremented once per executed simulation step.
 * @param render_buffer Caller-owned draw buffer updated by each game_core::tick() call.
 * @return true if every simulation tick returned game_core::ErrorCode::Ok; false otherwise.
 */
[[nodiscard]] bool step_simulation(
    game_core::WorldState& world,
    const game_core::InputFrame& base_input,
    const std::uint32_t steps,
    std::uint64_t& tick_index,
    game_core::RenderCommandBuffer& render_buffer) noexcept {
    // Advance game_core once per accumulated fixed step, stamping each step with its monotonic index.
    for (std::uint32_t step{0U}; step < steps; ++step) {
        game_core::InputFrame step_input{base_input};
        step_input.tick_index = tick_index;
        // Abort cleanly if game_core reports an invalid state, bad input, or full render buffer.
        if (game_core::tick(world, step_input, render_buffer) != game_core::ErrorCode::Ok) {
            std::fprintf(stderr, "game_core::tick failed at tick %llu\n",
                         static_cast<unsigned long long>(tick_index));
            return false;
        }
        ++tick_index;
    }

    return true;
}

/**
 * @brief Executes the main poll -> simulate -> render loop until quit or frame limit is reached.
 *
 * @param renderer Valid non-null SDL3 renderer handle for presenting frames.
 * @param world Initialized game_core simulation state stepped on each fixed interval.
 * @param render_buffer Caller-owned draw buffer populated with the initial frame's commands.
 * @param clock Monotonic fixed-timestep accumulator already reset to the loop start timestamp.
 * @param tick_index Starting monotonic tick counter after the initial simulation tick.
 * @param options Validated command-line options controlling optional frame-bounded execution.
 * @return kExitSuccess (0) on clean exit, or kExitRuntimeError (1) on simulation/render error.
 */
[[nodiscard]] int run_main_loop(
    SDL_Renderer* const renderer,
    game_core::WorldState& world,
    game_core::RenderCommandBuffer& render_buffer,
    platform_sdl3::FrameClock& clock,
    std::uint64_t tick_index,
    const CliOptions& options) noexcept {
    std::uint64_t presented_frames{0ULL};
    bool running{true};

    // Run the fixed-timestep poll -> simulate -> render loop until quit or frame budget expires.
    while (running) {
        // Poll SDL3 events and keyboard state into a platform-agnostic InputFrame.
        const game_core::InputFrame input{
            platform_sdl3::poll_input_frame(tick_index, clock.fixed_dt_seconds())};
        // Exit cleanly when the user closes the window or presses Escape.
        if (input.quit_requested) {
            break;
        }

        // Advance the fixed-timestep accumulator for elapsed wall time since the last frame.
        const std::uint32_t steps{clock.advance(platform_sdl3::FrameClock::now_ns())};
        // Execute the requested number of fixed simulation steps and fail fast on core error.
        if (!step_simulation(world, input, steps, tick_index, render_buffer)) {
            return kExitRuntimeError;
        }

        // Submit the latest RenderCommandBuffer to SDL3 and present the frame.
        if (!platform_sdl3::render_commands(renderer, render_buffer)) {
            return kExitRuntimeError;
        }

        // Track presented frames and exit cleanly once --max-frames is satisfied.
        ++presented_frames;
        // Stop the loop when the optional frame limit has been reached.
        if (options.max_frames.has_value() && (presented_frames >= *options.max_frames)) {
            running = false;
            continue;
        }

        // Avoid busy-spinning CPU when VSync is disabled/unavailable or no fixed step ran.
        if ((!options.max_frames.has_value()) || (steps == 0U)) {
            SDL_Delay(kIdleYieldMs);
        }
    }

    return kExitSuccess;
}

/**
 * @brief Initializes SDL3, game_core, and FrameClock, then delegates to the platform main loop.
 *
 * Contains zero game simulation rules; delegates all world state updates to game_core::tick()
 * and all presentation to platform_sdl3::render_commands().
 *
 * @param options Validated command-line options controlling optional frame-bounded execution.
 * @return kExitSuccess (0) on clean exit, or kExitRuntimeError (1) on any subsystem failure.
 */
[[nodiscard]] int run_application(const CliOptions& options) noexcept {
    // Initialize the RAII SDL3 window and renderer with VSync requested.
    const platform_sdl3::WindowConfig window_config{
        "Fantasy Game - SDL3 Framework",
        kWindowWidth,
        kWindowHeight,
        true};
    const auto context{platform_sdl3::SdlContext::create(window_config)};
    // Fail immediately if SDL3 initialization or window/renderer creation did not succeed.
    if (!context.has_value()) {
        return kExitRuntimeError;
    }

    // Initialize pure game_core world state and stack-allocated render buffer with zero heap use.
    game_core::WorldState world{};
    // Reject world initialization errors before entering the simulation loop.
    if (game_core::init_world(
            world,
            static_cast<float>(kWindowWidth),
            static_cast<float>(kWindowHeight)) != game_core::ErrorCode::Ok) {
        std::fprintf(stderr, "game_core::init_world failed\n");
        return kExitRuntimeError;
    }
    game_core::RenderCommandBuffer render_buffer{};

    // Initialize the monotonic fixed-timestep clock at the current SDL3 nanosecond timestamp.
    platform_sdl3::FrameClock clock{};
    clock.reset(platform_sdl3::FrameClock::now_ns());

    // Prepare an idle initial input frame so tick 0 populates valid draw commands for frame 1.
    std::uint64_t tick_index{0ULL};
    game_core::InputFrame initial_input{};
    initial_input.tick_index = tick_index;
    initial_input.dt_seconds = clock.fixed_dt_seconds();
    // Run an initial simulation tick before looping so the first rendered frame has valid commands.
    if (game_core::tick(world, initial_input, render_buffer) != game_core::ErrorCode::Ok) {
        std::fprintf(stderr, "Initial game_core::tick failed\n");
        return kExitRuntimeError;
    }
    ++tick_index;

    return run_main_loop(
        context->renderer(),
        world,
        render_buffer,
        clock,
        tick_index,
        options);
}

}  // namespace

/**
 * @brief Entry point for the game_client executable.
 *
 * Parses CLI options and launches the SDL3/game_core main loop.
 *
 * @param argc Number of command-line arguments.
 * @param argv Array of null-terminated command-line argument strings.
 * @return 0 on clean exit, 1 on runtime error, or 2 on invalid CLI arguments.
 */
int main(int argc, char* argv[]) {
    // Parse and validate optional CLI flags before initializing SDL3.
    const auto options{parse_cli_args(argc, argv)};
    // Exit with code 2 when CLI parsing failed and usage was printed to stderr.
    if (!options.has_value()) {
        return kExitInvalidArgs;
    }

    return run_application(*options);
}
