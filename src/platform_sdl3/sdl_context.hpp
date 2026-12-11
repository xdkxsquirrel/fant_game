#ifndef FANT_GAME_PLATFORM_SDL3_SDL_CONTEXT_HPP
#define FANT_GAME_PLATFORM_SDL3_SDL_CONTEXT_HPP

#include <SDL3/SDL.h>

#include <optional>

namespace platform_sdl3 {

/**
 * @brief Configuration parameters for creating the SDL3 application window and renderer.
 */
struct WindowConfig {
    const char* title{"Fantasy Game"};  ///< Null-terminated UTF-8 window title string.
    // 800 x 600 matches the default 4:3 arena dimensions simulated by game_core::WorldState.
    int width{800};                     ///< Initial window width in screen coordinates (> 0).
    int height{600};                    ///< Initial window height in screen coordinates (> 0).
    bool enable_vsync{true};            ///< Request VSync on presentation when driver supports it.
};

/**
 * @brief Move-only RAII wrapper owning SDL3 video initialization, window, and renderer handles.
 *
 * Guarantees deterministic reverse-order teardown (renderer -> window -> SDL_Quit) across
 * normal exit, error paths, and ownership transfers. Contains zero game simulation rules.
 */
class SdlContext {
public:
    /**
     * @brief Releases any owned SDL3 renderer, window, and video subsystem resources.
     */
    ~SdlContext() noexcept;

    SdlContext(const SdlContext&) = delete;
    SdlContext& operator=(const SdlContext&) = delete;

    /**
     * @brief Transfers ownership of SDL3 handles from another SdlContext, invalidating the source.
     *
     * @param other Source SdlContext whose handles are moved out and cleared.
     */
    SdlContext(SdlContext&& other) noexcept;

    /**
     * @brief Destroys any currently owned handles and takes ownership from another SdlContext.
     *
     * @param other Source SdlContext whose handles are moved out and cleared.
     * @return Reference to this SdlContext.
     */
    SdlContext& operator=(SdlContext&& other) noexcept;

    /**
     * @brief Validates config, initializes SDL3 video, and creates the window and renderer.
     *
     * @param config Window title, positive dimensions, and VSync preference.
     * @return Owning SdlContext on success, or std::nullopt on invalid input or SDL3 error.
     */
    [[nodiscard]] static std::optional<SdlContext> create(const WindowConfig& config) noexcept;

    /**
     * @brief Returns the owned SDL_Window handle, or nullptr if moved-from.
     *
     * @return Non-owning pointer to the managed SDL_Window, or nullptr.
     */
    [[nodiscard]] SDL_Window* window() const noexcept;

    /**
     * @brief Returns the owned SDL_Renderer handle, or nullptr if moved-from.
     *
     * @return Non-owning pointer to the managed SDL_Renderer, or nullptr.
     */
    [[nodiscard]] SDL_Renderer* renderer() const noexcept;

    /**
     * @brief Reports whether this context currently owns a live SDL3 window and renderer.
     *
     * @return true if SDL video is active and both window and renderer handles are non-null.
     */
    [[nodiscard]] bool is_valid() const noexcept;

private:
    /**
     * @brief Constructs an owning SdlContext from already-initialized SDL3 handles.
     *
     * @param window Created SDL_Window handle.
     * @param renderer Created SDL_Renderer handle.
     * @param sdl_initialized Whether SDL_Init(SDL_INIT_VIDEO) succeeded for this context.
     */
    SdlContext(SDL_Window* window, SDL_Renderer* renderer, bool sdl_initialized) noexcept;

    /**
     * @brief Tears down owned SDL3 resources in reverse creation order and resets all members.
     */
    void destroy() noexcept;

    SDL_Window* window_{nullptr};       ///< Owned SDL3 window handle, or nullptr when empty.
    SDL_Renderer* renderer_{nullptr};   ///< Owned SDL3 renderer handle, or nullptr when empty.
    bool sdl_initialized_{false};       ///< Tracks whether destructor must invoke SDL_Quit().
};

}  // namespace platform_sdl3

#endif  // FANT_GAME_PLATFORM_SDL3_SDL_CONTEXT_HPP
