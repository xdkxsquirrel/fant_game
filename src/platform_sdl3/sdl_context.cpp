#include "sdl_context.hpp"

#include <cstdio>

namespace platform_sdl3 {

/**
 * @brief Constructs an owning SdlContext from already-initialized SDL3 handles.
 *
 * @param window Created SDL_Window handle.
 * @param renderer Created SDL_Renderer handle.
 * @param sdl_initialized Whether SDL_Init(SDL_INIT_VIDEO) succeeded for this context.
 */
SdlContext::SdlContext(
    SDL_Window* const window,
    SDL_Renderer* const renderer,
    const bool sdl_initialized) noexcept
    : window_{window}, renderer_{renderer}, sdl_initialized_{sdl_initialized} {}

/**
 * @brief Releases any owned SDL3 renderer, window, and video subsystem resources.
 */
SdlContext::~SdlContext() noexcept {
    // Delegate to destroy() so destruction and move-assignment share identical teardown ordering.
    destroy();
}

/**
 * @brief Transfers ownership of SDL3 handles from another SdlContext, invalidating the source.
 *
 * @param other Source SdlContext whose handles are moved out and cleared.
 */
SdlContext::SdlContext(SdlContext&& other) noexcept
    : window_{other.window_},
      renderer_{other.renderer_},
      sdl_initialized_{other.sdl_initialized_} {
    // Clear the moved-from instance so its destructor will not double-free or call SDL_Quit().
    other.window_ = nullptr;
    other.renderer_ = nullptr;
    other.sdl_initialized_ = false;
}

/**
 * @brief Destroys any currently owned handles and takes ownership from another SdlContext.
 *
 * @param other Source SdlContext whose handles are moved out and cleared.
 * @return Reference to this SdlContext.
 */
SdlContext& SdlContext::operator=(SdlContext&& other) noexcept {
    // Guard against self-move so an object never destroys its own active SDL3 handles.
    if (this != &other) {
        // Release any resources currently held by this instance before adopting other's handles.
        destroy();

        window_ = other.window_;
        renderer_ = other.renderer_;
        sdl_initialized_ = other.sdl_initialized_;

        // Leave the moved-from instance empty and safe for subsequent destruction.
        other.window_ = nullptr;
        other.renderer_ = nullptr;
        other.sdl_initialized_ = false;
    }
    return *this;
}

/**
 * @brief Validates config, initializes SDL3 video, and creates the window and renderer.
 *
 * @param config Window title, positive dimensions, and VSync preference.
 * @return Owning SdlContext on success, or std::nullopt on invalid input or SDL3 error.
 */
std::optional<SdlContext> SdlContext::create(const WindowConfig& config) noexcept {
    // 0U requests a standard windowed surface with default platform flags.
    constexpr SDL_WindowFlags kDefaultWindowFlags{0U};
    // 1 synchronizes SDL_RenderPresent to every display vertical refresh cycle.
    constexpr int kVsyncEnabledInterval{1};

    // Reject null titles or non-positive dimensions before touching SDL3 global state.
    if ((config.title == nullptr) || (config.width <= 0) || (config.height <= 0)) {
        return std::nullopt;
    }

    // Initialize the SDL3 video subsystem; SDL3 returns false on failure.
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init(SDL_INIT_VIDEO) failed: %s\n", SDL_GetError());
        return std::nullopt;
    }

    // Create the paired window and renderer; unwind SDL_Quit cleanly if creation fails.
    SDL_Window* window{nullptr};
    SDL_Renderer* renderer{nullptr};
    if (!SDL_CreateWindowAndRenderer(
            config.title,
            config.width,
            config.height,
            kDefaultWindowFlags,
            &window,
            &renderer)) {
        std::fprintf(stderr, "SDL_CreateWindowAndRenderer failed: %s\n", SDL_GetError());
        // Defensively release any partial handle returned on failure before shutting down SDL.
        if (renderer != nullptr) {
            SDL_DestroyRenderer(renderer);
        }
        if (window != nullptr) {
            SDL_DestroyWindow(window);
        }
        SDL_Quit();
        return std::nullopt;
    }

    // Request VSync as best-effort so headless drivers (e.g., dummy) do not fail context creation.
    if (config.enable_vsync) {
        (void)SDL_SetRenderVSync(renderer, kVsyncEnabledInterval);
    }

    return SdlContext{window, renderer, true};
}

/**
 * @brief Returns the owned SDL_Window handle, or nullptr if moved-from.
 *
 * @return Non-owning pointer to the managed SDL_Window, or nullptr.
 */
SDL_Window* SdlContext::window() const noexcept {
    return window_;
}

/**
 * @brief Returns the owned SDL_Renderer handle, or nullptr if moved-from.
 *
 * @return Non-owning pointer to the managed SDL_Renderer, or nullptr.
 */
SDL_Renderer* SdlContext::renderer() const noexcept {
    return renderer_;
}

/**
 * @brief Reports whether this context currently owns a live SDL3 window and renderer.
 *
 * @return true if SDL video is active and both window and renderer handles are non-null.
 */
bool SdlContext::is_valid() const noexcept {
    return (window_ != nullptr) && (renderer_ != nullptr) && sdl_initialized_;
}

/**
 * @brief Tears down owned SDL3 resources in reverse creation order and resets all members.
 */
void SdlContext::destroy() noexcept {
    // Destroy the renderer first because it depends on the underlying window.
    if (renderer_ != nullptr) {
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }

    // Destroy the window before shutting down the SDL3 video subsystem.
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }

    // Only call SDL_Quit when this context actually owns an active SDL_Init call.
    if (sdl_initialized_) {
        SDL_Quit();
        sdl_initialized_ = false;
    }
}

}  // namespace platform_sdl3
