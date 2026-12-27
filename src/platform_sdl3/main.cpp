#include "frame_clock.hpp"
#include "gpu_context.hpp"
#include "input_mapper.hpp"
#include "renderer_3d.hpp"
#include "simulation_3d.hpp"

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

// 1 indicates an unrecoverable runtime failure in SDL_GPU initialization, simulation, or rendering.
constexpr int kExitRuntimeError{1};

// 2 follows standard CLI conventions for malformed or unrecognized command-line arguments.
constexpr int kExitInvalidArgs{2};

// 1280 x 720 establishes the default 16:9 HD window dimensions for the 3D movement sandbox.
constexpr int kWindowWidth{1280};
constexpr int kWindowHeight{720};

// Base 10 parses human-readable decimal frame counts passed to --max-frames.
constexpr int kDecimalBase{10};

// 1 ms yields the thread slice when VSync is unavailable or no fixed step ran,
// preventing 100% CPU busy-spinning while keeping headless smoke runs fast.
constexpr std::uint32_t kIdleYieldMs{1U};

/**
 * @brief Parsed command-line configuration for the 3D game_client executable.
 */
struct CliOptions {
    std::optional<std::uint64_t> max_frames{};  ///< Optional frame limit; std::nullopt runs until quit.
    bool headless{false};                       ///< Run without GPU/window swapchain for CI runs.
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
    std::fprintf(stderr, "Usage: %s [--headless] [--max-frames <positive-integer>]\n", name);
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

    // Require every character to be an ASCII decimal digit so signs, spaces, or suffixes fail.
    for (const char* cursor{text}; *cursor != '\0'; ++cursor) {
        if ((*cursor < '0') || (*cursor > '9')) {
            return false;
        }
    }

    // Reset errno before calling strtoull so range overflow is detected reliably.
    errno = 0;
    char* end_ptr{nullptr};
    const unsigned long long parsed{std::strtoull(text, &end_ptr, kDecimalBase)};
    if ((errno == ERANGE) || (end_ptr == nullptr) || (*end_ptr != '\0') || (parsed == 0ULL)) {
        return false;
    }

    out_value = static_cast<std::uint64_t>(parsed);
    return true;
}

/**
 * @brief Parses and validates command-line arguments passed to main().
 *
 * Accepts optional `--headless` and `--max-frames <positive-integer>` flags in any order.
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

    // Inspect each CLI token after argv[0], rejecting unknown flags or missing values.
    for (int i{1}; i < argc; ++i) {
        if ((argv[i] != nullptr) && (std::strcmp(argv[i], "--headless") == 0)) {
            options.headless = true;
        } else if ((argv[i] != nullptr) && (std::strcmp(argv[i], "--max-frames") == 0)) {
            if ((i + 1) >= argc) {
                print_usage(program_name);
                return std::nullopt;
            }
            ++i;
            std::uint64_t parsed_frames{0ULL};
            if (!parse_positive_u64(argv[i], parsed_frames)) {
                print_usage(program_name);
                return std::nullopt;
            }
            options.max_frames = parsed_frames;
        } else {
            print_usage(program_name);
            return std::nullopt;
        }
    }

    return options;
}

/**
 * @brief Checks whether the process environment selects SDL's dummy video driver.
 *
 * @return true when SDL_VIDEODRIVER is set to "dummy"; false otherwise.
 */
[[nodiscard]] bool is_dummy_video_driver_env() noexcept {
    const char* const driver{std::getenv("SDL_VIDEODRIVER")};
    return (driver != nullptr) && (std::strcmp(driver, "dummy") == 0);
}

/**
 * @brief Builds an idle valid InputFrame carrying current viewport dimensions for headless runs.
 *
 * @param context Active headless GpuContext supplying drawable dimensions.
 * @param tick_index Current monotonic simulation tick counter.
 * @param dt_seconds Fixed simulation timestep in seconds.
 * @return Valid idle game_core::InputFrame.
 */
[[nodiscard]] game_core::InputFrame make_headless_input_frame(
    const platform_sdl3::GpuContext& context,
    const std::uint64_t tick_index,
    const float dt_seconds) noexcept {
    game_core::InputFrame frame{};
    frame.tick_index = tick_index;
    frame.dt_seconds = dt_seconds;
    frame.viewport_width = context.drawable_width();
    frame.viewport_height = context.drawable_height();
    return frame;
}

/**
 * @brief Runs fixed-timestep 3D simulation steps for the current host frame.
 *
 * Consumes per-frame one-shot mouse/wheel/jump/skill-press deltas strictly on step 0 and clears
 * them for any subsequent catch-up steps (step > 0) so drags, wheel ticks, jump presses, and
 * skill keys 1-4 never double-fire on frame hitches while preserving skill_held for charges.
 *
 * @param world Mutable 3D simulation state advanced by each fixed step.
 * @param base_input Polled input snapshot for the current host frame.
 * @param steps Number of fixed simulation steps requested by FrameClock::advance().
 * @param tick_index Monotonic tick counter incremented once per executed simulation step.
 * @param render_scene Caller-owned 3D scene buffer updated by each game_core::tick_3d() call.
 * @return true if every simulation tick returned game_core::ErrorCode::Ok; false otherwise.
 */
[[nodiscard]] bool step_simulation_3d(
    game_core::WorldState3D& world,
    const game_core::InputFrame& base_input,
    const std::uint32_t steps,
    std::uint64_t& tick_index,
    game_core::RenderScene3D& render_scene) noexcept {
    // Advance game_core once per accumulated fixed step without double-applying one-shot deltas.
    for (std::uint32_t step{0U}; step < steps; ++step) {
        game_core::InputFrame step_input{base_input};
        step_input.tick_index = tick_index;
        // Clear one-shot deltas and rising-edge presses on catch-up steps while preserving held flags.
        if (step > 0U) {
            step_input.look_delta_x = 0.0F;
            step_input.look_delta_y = 0.0F;
            step_input.zoom_delta = 0.0F;
            step_input.jump_pressed = false;
            step_input.skill_pressed.fill(false);
        }

        // Abort the frame immediately if deterministic 3D simulation reports an error.
        if (game_core::tick_3d(world, step_input, render_scene) != game_core::ErrorCode::Ok) {
            std::fprintf(
                stderr,
                "game_core::tick_3d failed at tick %llu\n",
                static_cast<unsigned long long>(tick_index));
            return false;
        }
        ++tick_index;
    }

    return true;
}

/**
 * @brief Executes the main poll -> simulate -> render loop until quit or frame budget completes.
 *
 * @param context Owning GpuContext (live SDL_GPU or headless).
 * @param renderer Owning Renderer3D matching context mode.
 * @param world Initialized game_core::WorldState3D stepped on each fixed interval.
 * @param render_scene Caller-owned 3D render scene buffer populated with frame 1 commands.
 * @param clock Monotonic fixed-timestep accumulator already reset to loop start.
 * @param input_state Persistent caller-owned mouse/jump/viewport input state.
 * @param tick_index Starting monotonic tick index after the initial pre-loop tick.
 * @param options Validated CLI options governing headless and optional --max-frames execution.
 * @return kExitSuccess (0) on clean exit, or kExitRuntimeError (1) on simulation/render failure.
 */
[[nodiscard]] int run_main_loop(
    platform_sdl3::GpuContext& context,
    platform_sdl3::Renderer3D& renderer,
    game_core::WorldState3D& world,
    game_core::RenderScene3D& render_scene,
    platform_sdl3::FrameClock& clock,
    platform_sdl3::InputPollState& input_state,
    std::uint64_t tick_index,
    const CliOptions& options) noexcept {
    std::uint64_t presented_frames{0ULL};
    bool running{true};

    // Run the fixed-timestep poll -> simulate -> render loop until quit or frame limit expires.
    while (running) {
        // Poll live SDL3 input in windowed mode, or produce an idle valid frame in headless mode.
        const game_core::InputFrame input{
            context.is_headless()
                ? make_headless_input_frame(context, tick_index, clock.fixed_dt_seconds())
                : platform_sdl3::poll_input_frame(
                      context.window(),
                      input_state,
                      tick_index,
                      clock.fixed_dt_seconds())};
        if (input.quit_requested) {
            break;
        }

        // Advance the fixed-timestep accumulator and execute deterministic 3D ticks.
        const std::uint32_t steps{clock.advance(platform_sdl3::FrameClock::now_ns())};
        if (!step_simulation_3d(world, input, steps, tick_index, render_scene)) {
            return kExitRuntimeError;
        }

        // Submit the latest 3D RenderScene3D to SDL_GPU (or headless validator).
        if (!renderer.render(context, render_scene)) {
            return kExitRuntimeError;
        }

        // Count presented frames and exit cleanly once --max-frames is satisfied.
        ++presented_frames;
        if (options.max_frames.has_value() && (presented_frames >= *options.max_frames)) {
            running = false;
            continue;
        }

        // Yield briefly when VSync is absent or no fixed simulation step elapsed this host frame.
        if ((!options.max_frames.has_value()) || (steps == 0U)) {
            SDL_Delay(kIdleYieldMs);
        }
    }

    return kExitSuccess;
}

/**
 * @brief Initializes GpuContext, Renderer3D, WorldState3D, and FrameClock, then runs the loop.
 *
 * Declares context before renderer so C++ reverse-order destruction tears down GPU pipelines
 * and buffers strictly before destroying SDL_GPUDevice.
 *
 * @param options Validated CLI options governing headless and frame-bounded execution.
 * @return kExitSuccess (0) on clean exit, or kExitRuntimeError (1) on subsystem failure.
 */
[[nodiscard]] int run_application(const CliOptions& options) noexcept {
    // Honor explicit --headless or automatic headless fallback when SDL_VIDEODRIVER=dummy.
    platform_sdl3::GpuContextConfig gpu_config{};
    gpu_config.title = "Fantasy Game - 3D Skill-Shot Combat Sandbox";
    gpu_config.width = kWindowWidth;
    gpu_config.height = kWindowHeight;
    gpu_config.resizable = true;
    gpu_config.enable_vsync = true;
    gpu_config.headless = options.headless || is_dummy_video_driver_env();

    // Initialize RAII GpuContext first so it outlives Renderer3D on every return path.
    auto context{platform_sdl3::GpuContext::create(gpu_config)};
    if (!context.has_value()) {
        return kExitRuntimeError;
    }

    // Initialize RAII Renderer3D bound to the active GpuContext.
    auto renderer{platform_sdl3::Renderer3D::create(*context)};
    if (!renderer.has_value()) {
        return kExitRuntimeError;
    }

    // Initialize pure game_core 3D simulation state and caller-owned RenderScene3D.
    game_core::WorldState3D world{};
    if (game_core::init_world_3d(world) != game_core::ErrorCode::Ok) {
        std::fprintf(stderr, "game_core::init_world_3d failed\n");
        return kExitRuntimeError;
    }
    game_core::RenderScene3D render_scene{};

    // Initialize persistent input state and monotonic fixed-timestep clock.
    platform_sdl3::InputPollState input_state{};
    input_state.viewport_width = context->drawable_width();
    input_state.viewport_height = context->drawable_height();

    platform_sdl3::FrameClock clock{};
    clock.reset(platform_sdl3::FrameClock::now_ns());

    // Run one initial idle 3D simulation tick so frame 1 carries valid camera and mesh commands.
    std::uint64_t tick_index{0ULL};
    game_core::InputFrame initial_input{
        make_headless_input_frame(*context, tick_index, clock.fixed_dt_seconds())};
    if (game_core::tick_3d(world, initial_input, render_scene) != game_core::ErrorCode::Ok) {
        std::fprintf(stderr, "Initial game_core::tick_3d failed\n");
        return kExitRuntimeError;
    }
    ++tick_index;

    return run_main_loop(
        *context,
        *renderer,
        world,
        render_scene,
        clock,
        input_state,
        tick_index,
        options);
}

}  // namespace

/**
 * @brief Entry point for the 3D game_client executable.
 *
 * Parses CLI options and launches the SDL_GPU / game_core 3D sandbox loop.
 *
 * @param argc Number of command-line arguments.
 * @param argv Array of null-terminated command-line argument strings.
 * @return 0 on clean exit, 1 on runtime error, or 2 on invalid CLI arguments.
 */
int main(int argc, char* argv[]) {
    // Parse and validate optional CLI flags before initializing SDL3.
    const auto options{parse_cli_args(argc, argv)};
    if (!options.has_value()) {
        return kExitInvalidArgs;
    }

    return run_application(*options);
}
