#ifndef FANT_GAME_PLATFORM_SDL3_GPU_CONTEXT_HPP
#define FANT_GAME_PLATFORM_SDL3_GPU_CONTEXT_HPP

#include <SDL3/SDL.h>

#include <cstdint>
#include <optional>

namespace platform_sdl3 {

/**
 * @brief Configuration parameters for creating a 3D SDL_GPU window, device, and depth target.
 */
struct GpuContextConfig {
    const char* title{"Fantasy Game - 3D Movement Sandbox"};  ///< Null-terminated UTF-8 title.
    // 1280 x 720 establishes a standard 16:9 HD viewport for third-person 3D camera framing.
    int width{1280};                                          ///< Initial window width in px (> 0).
    int height{720};                                          ///< Initial window height in px (> 0).
    bool resizable{true};                                     ///< Allow user window resizing.
    bool enable_vsync{true};                                  ///< Prefer VSync swapchain present.
    bool debug_mode{false};                                   ///< Request SDL_GPU validation layers.
    bool headless{false};                                     ///< Skip GPU/swapchain init for CI.
};

/**
 * @brief Move-only RAII wrapper owning SDL3 video, window, SDL_GPUDevice, swapchain, and depth target.
 *
 * Enforces deterministic reverse-order teardown (depth texture -> window release -> GPU device ->
 * window -> SDL_Quit) across normal shutdown, partial initialization failure, and move transfers.
 * Supports an explicit headless mode so automated CTest runs verify the 3D loop without GPU hardware.
 */
class GpuContext {
public:
    // 32-bit floating-point depth buffer maximizes precision across the [0.1 m, 250 m] 3D frustum.
    static constexpr SDL_GPUTextureFormat kDepthFormat{SDL_GPU_TEXTUREFORMAT_D32_FLOAT};

    /**
     * @brief Releases all owned SDL_GPU and SDL3 video resources in strict reverse creation order.
     */
    ~GpuContext() noexcept;

    GpuContext(const GpuContext&) = delete;
    GpuContext& operator=(const GpuContext&) = delete;

    /**
     * @brief Transfers ownership from another GpuContext, leaving the source empty and invalid.
     *
     * @param other Source GpuContext whose owned handles are moved out.
     */
    GpuContext(GpuContext&& other) noexcept;

    /**
     * @brief Releases any currently owned resources and takes ownership from another GpuContext.
     *
     * @param other Source GpuContext whose owned handles are moved out.
     * @return Reference to this GpuContext.
     */
    GpuContext& operator=(GpuContext&& other) noexcept;

    /**
     * @brief Validates config and initializes either a headless or live SDL_GPU 3D context.
     *
     * @param config Window title, positive dimensions, resize/VSync preferences, and headless flag.
     * @return Owning GpuContext on success, or std::nullopt on invalid inputs or SDL3 GPU failure.
     */
    [[nodiscard]] static std::optional<GpuContext> create(const GpuContextConfig& config) noexcept;

    /**
     * @brief Ensures the D32_FLOAT depth texture (or headless dimensions) matches width x height.
     *
     * Recreates the GPU depth texture only when dimensions change or no depth texture exists yet,
     * releasing the previous depth texture safely.
     *
     * @param width Drawable target width in pixels (must be > 0).
     * @param height Drawable target height in pixels (must be > 0).
     * @return true if dimensions are updated and depth target is ready; false on invalid args/error.
     */
    [[nodiscard]] bool ensure_depth_texture(std::uint32_t width, std::uint32_t height) noexcept;

    /**
     * @brief Returns the owned SDL_Window handle, or nullptr in headless/moved-from state.
     *
     * @return Non-owning pointer to SDL_Window, or nullptr.
     */
    [[nodiscard]] SDL_Window* window() const noexcept;

    /**
     * @brief Returns the owned SDL_GPUDevice handle, or nullptr in headless/moved-from state.
     *
     * @return Non-owning pointer to SDL_GPUDevice, or nullptr.
     */
    [[nodiscard]] SDL_GPUDevice* device() const noexcept;

    /**
     * @brief Returns the owned D32_FLOAT depth SDL_GPUTexture, or nullptr in headless/moved-from state.
     *
     * @return Non-owning pointer to the depth texture, or nullptr.
     */
    [[nodiscard]] SDL_GPUTexture* depth_texture() const noexcept;

    /**
     * @brief Returns the claimed window swapchain color format, or INVALID in headless mode.
     *
     * @return SDL_GPUTextureFormat of the swapchain color target.
     */
    [[nodiscard]] SDL_GPUTextureFormat swapchain_format() const noexcept;

    /**
     * @brief Returns the current drawable width in pixels tracked for depth and projection sizing.
     *
     * @return Drawable width in pixels, or 0U when moved-from.
     */
    [[nodiscard]] std::uint32_t drawable_width() const noexcept;

    /**
     * @brief Returns the current drawable height in pixels tracked for depth and projection sizing.
     *
     * @return Drawable height in pixels, or 0U when moved-from.
     */
    [[nodiscard]] std::uint32_t drawable_height() const noexcept;

    /**
     * @brief Reports whether this context was created in headless (no-GPU) verification mode.
     *
     * @return true if valid and headless; false otherwise.
     */
    [[nodiscard]] bool is_headless() const noexcept;

    /**
     * @brief Reports whether this context represents a usable live GPU or headless session.
     *
     * @return true if active and valid; false if moved-from or uninitialized.
     */
    [[nodiscard]] bool is_valid() const noexcept;

private:
    /**
     * @brief Private default constructor used internally by GpuContext::create().
     */
    GpuContext() noexcept = default;

    /**
     * @brief Tears down all owned GPU/SDL handles in strict reverse creation order and clears fields.
     */
    void destroy() noexcept;

    SDL_Window* window_{nullptr};                                         ///< Owned SDL3 window.
    SDL_GPUDevice* device_{nullptr};                                      ///< Owned SDL_GPUDevice.
    SDL_GPUTexture* depth_texture_{nullptr};                              ///< Owned D32 depth target.
    SDL_GPUTextureFormat swapchain_format_{SDL_GPU_TEXTUREFORMAT_INVALID}; ///< Swapchain pixel format.
    std::uint32_t drawable_width_{0U};                                    ///< Active target width.
    std::uint32_t drawable_height_{0U};                                   ///< Active target height.
    bool window_claimed_{false};                                          ///< Tracks swapchain claim.
    bool sdl_initialized_{false};                                         ///< Tracks SDL_Init call.
    bool headless_{false};                                                ///< Headless CI mode flag.
    bool valid_{false};                                                   ///< Active ownership flag.
};

}  // namespace platform_sdl3

#endif  // FANT_GAME_PLATFORM_SDL3_GPU_CONTEXT_HPP
