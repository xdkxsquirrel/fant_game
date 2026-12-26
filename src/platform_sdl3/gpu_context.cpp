#include "gpu_context.hpp"

#include <cstdio>
#include <utility>

namespace platform_sdl3 {

namespace {

// 1U layer and 1U mip level define a standard single-sample 2D depth attachment texture.
constexpr Uint32 kSingleLayer{1U};
constexpr Uint32 kSingleMipLevel{1U};

// 0U properties ID indicates no extra D3D12/Vulkan texture extension properties are required.
constexpr SDL_PropertiesID kNoTextureProps{0U};

/**
 * @brief Validates GpuContextConfig title and positive window dimensions before SDL3 calls.
 *
 * @param config Configuration to inspect.
 * @return true if title is non-null/non-empty and width/height are strictly positive.
 */
[[nodiscard]] bool is_valid_config(const GpuContextConfig& config) noexcept {
    return (config.title != nullptr) && (config.title[0] != '\0') &&
           (config.width > 0) && (config.height > 0);
}

/**
 * @brief Configures best-effort swapchain present mode (VSync or Immediate) on a claimed window.
 *
 * @param device Valid SDL_GPUDevice handle.
 * @param window Claimed SDL_Window handle.
 * @param enable_vsync True to prefer VSync; false to prefer Immediate when supported.
 */
void configure_swapchain_present_mode(
    SDL_GPUDevice* const device,
    SDL_Window* const window,
    const bool enable_vsync) noexcept {
    // Default to VSync; select Immediate only when VSync is disabled and the driver supports it.
    SDL_GPUPresentMode present_mode{SDL_GPU_PRESENTMODE_VSYNC};
    if ((!enable_vsync) &&
        SDL_WindowSupportsGPUPresentMode(device, window, SDL_GPU_PRESENTMODE_IMMEDIATE)) {
        present_mode = SDL_GPU_PRESENTMODE_IMMEDIATE;
    }

    // Apply best-effort swapchain parameters without failing creation if a driver rejects overrides.
    if (!SDL_SetGPUSwapchainParameters(
            device,
            window,
            SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
            present_mode)) {
        std::fprintf(
            stderr,
            "Warning: SDL_SetGPUSwapchainParameters failed: %s\n",
            SDL_GetError());
    }
}

/**
 * @brief Allocates a 2D D32_FLOAT depth-stencil target texture of size width x height.
 *
 * @param device Valid SDL_GPUDevice handle.
 * @param width Texture width in pixels (> 0).
 * @param height Texture height in pixels (> 0).
 * @return Newly allocated SDL_GPUTexture handle, or nullptr after logging SDL_GetError().
 */
[[nodiscard]] SDL_GPUTexture* create_depth_texture_2d(
    SDL_GPUDevice* const device,
    const std::uint32_t width,
    const std::uint32_t height) noexcept {
    // Configure a single-sample 2D D32_FLOAT depth target matching Renderer3D's pipeline format.
    SDL_GPUTextureCreateInfo create_info{};
    create_info.type = SDL_GPU_TEXTURETYPE_2D;
    create_info.format = GpuContext::kDepthFormat;
    create_info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    create_info.width = static_cast<Uint32>(width);
    create_info.height = static_cast<Uint32>(height);
    create_info.layer_count_or_depth = kSingleLayer;
    create_info.num_levels = kSingleMipLevel;
    create_info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    create_info.props = kNoTextureProps;

    SDL_GPUTexture* const texture{SDL_CreateGPUTexture(device, &create_info)};
    // Log SDL3 diagnostics immediately if GPU depth texture allocation failed.
    if (texture == nullptr) {
        std::fprintf(stderr, "SDL_CreateGPUTexture (depth) failed: %s\n", SDL_GetError());
    }
    return texture;
}

}  // namespace

/**
 * @brief Releases all owned SDL_GPU and SDL3 video resources in strict reverse creation order.
 */
GpuContext::~GpuContext() noexcept {
    destroy();
}

/**
 * @brief Transfers ownership from another GpuContext, leaving the source empty and invalid.
 *
 * @param other Source GpuContext whose owned handles are moved out.
 */
GpuContext::GpuContext(GpuContext&& other) noexcept
    : window_{std::exchange(other.window_, nullptr)},
      device_{std::exchange(other.device_, nullptr)},
      depth_texture_{std::exchange(other.depth_texture_, nullptr)},
      swapchain_format_{std::exchange(other.swapchain_format_, SDL_GPU_TEXTUREFORMAT_INVALID)},
      drawable_width_{std::exchange(other.drawable_width_, 0U)},
      drawable_height_{std::exchange(other.drawable_height_, 0U)},
      window_claimed_{std::exchange(other.window_claimed_, false)},
      sdl_initialized_{std::exchange(other.sdl_initialized_, false)},
      headless_{std::exchange(other.headless_, false)},
      valid_{std::exchange(other.valid_, false)} {}

/**
 * @brief Releases any currently owned resources and takes ownership from another GpuContext.
 *
 * @param other Source GpuContext whose owned handles are moved out.
 * @return Reference to this GpuContext.
 */
GpuContext& GpuContext::operator=(GpuContext&& other) noexcept {
    // Guard against self-move assignment before releasing owned resources.
    if (this != &other) {
        destroy();
        window_ = std::exchange(other.window_, nullptr);
        device_ = std::exchange(other.device_, nullptr);
        depth_texture_ = std::exchange(other.depth_texture_, nullptr);
        swapchain_format_ = std::exchange(other.swapchain_format_, SDL_GPU_TEXTUREFORMAT_INVALID);
        drawable_width_ = std::exchange(other.drawable_width_, 0U);
        drawable_height_ = std::exchange(other.drawable_height_, 0U);
        window_claimed_ = std::exchange(other.window_claimed_, false);
        sdl_initialized_ = std::exchange(other.sdl_initialized_, false);
        headless_ = std::exchange(other.headless_, false);
        valid_ = std::exchange(other.valid_, false);
    }
    return *this;
}

/**
 * @brief Validates config and initializes either a headless or live SDL_GPU 3D context.
 *
 * @param config Window title, positive dimensions, resize/VSync preferences, and headless flag.
 * @return Owning GpuContext on success, or std::nullopt on invalid inputs or SDL3 GPU failure.
 */
std::optional<GpuContext> GpuContext::create(const GpuContextConfig& config) noexcept {
    // Reject null/empty window titles or non-positive dimensions before touching SDL3.
    if (!is_valid_config(config)) {
        return std::nullopt;
    }

    GpuContext ctx{};
    // Handle explicit headless mode immediately without requiring a GPU device or OS window.
    if (config.headless) {
        ctx.drawable_width_ = static_cast<std::uint32_t>(config.width);
        ctx.drawable_height_ = static_cast<std::uint32_t>(config.height);
        ctx.headless_ = true;
        ctx.valid_ = true;
        return ctx;
    }

    // Step 1: Initialize SDL3 video subsystem (ctx destructor handles rollback on later failures).
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init(SDL_INIT_VIDEO) failed: %s\n", SDL_GetError());
        return std::nullopt;
    }
    ctx.sdl_initialized_ = true;

    // Step 2: Create resizable or fixed SDL3 window.
    const SDL_WindowFlags window_flags{config.resizable ? SDL_WINDOW_RESIZABLE : 0ULL};
    ctx.window_ = SDL_CreateWindow(config.title, config.width, config.height, window_flags);
    if (ctx.window_ == nullptr) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return std::nullopt;
    }

    // Step 3: Create SDL_GPUDevice supporting DXBC (D3D12) shaders.
    ctx.device_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_DXBC, config.debug_mode, nullptr);
    if (ctx.device_ == nullptr) {
        std::fprintf(stderr, "SDL_CreateGPUDevice failed: %s\n", SDL_GetError());
        return std::nullopt;
    }

    // Step 4: Claim the window swapchain for the GPU device and configure present mode.
    if (!SDL_ClaimWindowForGPUDevice(ctx.device_, ctx.window_)) {
        std::fprintf(stderr, "SDL_ClaimWindowForGPUDevice failed: %s\n", SDL_GetError());
        return std::nullopt;
    }
    ctx.window_claimed_ = true;
    configure_swapchain_present_mode(ctx.device_, ctx.window_, config.enable_vsync);
    ctx.swapchain_format_ = SDL_GetGPUSwapchainTextureFormat(ctx.device_, ctx.window_);

    // Step 5: Query drawable pixel size and allocate initial D32_FLOAT depth target.
    int pixel_w{config.width};
    int pixel_h{config.height};
    if (!SDL_GetWindowSizeInPixels(ctx.window_, &pixel_w, &pixel_h) ||
        (pixel_w <= 0) || (pixel_h <= 0)) {
        pixel_w = config.width;
        pixel_h = config.height;
    }
    ctx.valid_ = true;
    if (!ctx.ensure_depth_texture(
            static_cast<std::uint32_t>(pixel_w),
            static_cast<std::uint32_t>(pixel_h))) {
        return std::nullopt;
    }

    return ctx;
}

/**
 * @brief Ensures the D32_FLOAT depth texture (or headless dimensions) matches width x height.
 *
 * @param width Drawable target width in pixels (must be > 0).
 * @param height Drawable target height in pixels (must be > 0).
 * @return true if dimensions are updated and depth target is ready; false on invalid args/error.
 */
bool GpuContext::ensure_depth_texture(
    const std::uint32_t width,
    const std::uint32_t height) noexcept {
    // Reject calls on moved-from/invalid contexts or zero drawable dimensions.
    if ((!valid_) || (width == 0U) || (height == 0U)) {
        return false;
    }

    // In headless mode simply record the latest logical drawable dimensions.
    if (headless_) {
        drawable_width_ = width;
        drawable_height_ = height;
        return true;
    }

    // Guard against unexpected null GPU device handle before invoking SDL_GPU texture APIs.
    if (device_ == nullptr) {
        return false;
    }

    // Skip reallocation when an active depth texture already matches the requested size.
    if ((depth_texture_ != nullptr) && (drawable_width_ == width) && (drawable_height_ == height)) {
        return true;
    }

    // Allocate the replacement texture before releasing the old one so failures stay non-destructive.
    SDL_GPUTexture* const next_depth{create_depth_texture_2d(device_, width, height)};
    if (next_depth == nullptr) {
        return false;
    }

    // Release the superseded depth texture if one was previously owned.
    if (depth_texture_ != nullptr) {
        SDL_ReleaseGPUTexture(device_, depth_texture_);
    }
    depth_texture_ = next_depth;
    drawable_width_ = width;
    drawable_height_ = height;
    return true;
}

/**
 * @brief Returns the owned SDL_Window handle, or nullptr in headless/moved-from state.
 *
 * @return Non-owning pointer to SDL_Window, or nullptr.
 */
SDL_Window* GpuContext::window() const noexcept {
    return window_;
}

/**
 * @brief Returns the owned SDL_GPUDevice handle, or nullptr in headless/moved-from state.
 *
 * @return Non-owning pointer to SDL_GPUDevice, or nullptr.
 */
SDL_GPUDevice* GpuContext::device() const noexcept {
    return device_;
}

/**
 * @brief Returns the owned D32_FLOAT depth SDL_GPUTexture, or nullptr in headless/moved-from state.
 *
 * @return Non-owning pointer to the depth texture, or nullptr.
 */
SDL_GPUTexture* GpuContext::depth_texture() const noexcept {
    return depth_texture_;
}

/**
 * @brief Returns the claimed window swapchain color format, or INVALID in headless mode.
 *
 * @return SDL_GPUTextureFormat of the swapchain color target.
 */
SDL_GPUTextureFormat GpuContext::swapchain_format() const noexcept {
    return swapchain_format_;
}

/**
 * @brief Returns the current drawable width in pixels tracked for depth and projection sizing.
 *
 * @return Drawable width in pixels, or 0U when moved-from.
 */
std::uint32_t GpuContext::drawable_width() const noexcept {
    return drawable_width_;
}

/**
 * @brief Returns the current drawable height in pixels tracked for depth and projection sizing.
 *
 * @return Drawable height in pixels, or 0U when moved-from.
 */
std::uint32_t GpuContext::drawable_height() const noexcept {
    return drawable_height_;
}

/**
 * @brief Reports whether this context was created in headless (no-GPU) verification mode.
 *
 * @return true if valid and headless; false otherwise.
 */
bool GpuContext::is_headless() const noexcept {
    return valid_ && headless_;
}

/**
 * @brief Reports whether this context represents a usable live GPU or headless session.
 *
 * @return true if active and valid; false if moved-from or uninitialized.
 */
bool GpuContext::is_valid() const noexcept {
    // Headless contexts are valid without GPU/window handles.
    if (headless_) {
        return valid_;
    }

    // Live GPU contexts require initialized video, window, claimed device, and depth texture.
    return valid_ && sdl_initialized_ && (window_ != nullptr) && (device_ != nullptr) &&
           window_claimed_ && (depth_texture_ != nullptr);
}

/**
 * @brief Tears down all owned GPU/SDL handles in strict reverse creation order and clears fields.
 */
void GpuContext::destroy() noexcept {
    // 1. Release depth texture while GPU device is still alive.
    if ((device_ != nullptr) && (depth_texture_ != nullptr)) {
        SDL_ReleaseGPUTexture(device_, depth_texture_);
    }
    depth_texture_ = nullptr;

    // 2. Release claimed window from the GPU device before destroying device or window.
    if ((device_ != nullptr) && (window_ != nullptr) && window_claimed_) {
        SDL_ReleaseWindowFromGPUDevice(device_, window_);
    }
    window_claimed_ = false;

    // 3. Destroy the SDL_GPUDevice.
    if (device_ != nullptr) {
        SDL_DestroyGPUDevice(device_);
        device_ = nullptr;
    }

    // 4. Destroy the SDL_Window.
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }

    // 5. Shut down SDL video only when this context initialized SDL_INIT_VIDEO.
    if (sdl_initialized_) {
        SDL_Quit();
        sdl_initialized_ = false;
    }

    swapchain_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    drawable_width_ = 0U;
    drawable_height_ = 0U;
    headless_ = false;
    valid_ = false;
}

}  // namespace platform_sdl3
