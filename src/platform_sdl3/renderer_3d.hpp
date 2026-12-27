#ifndef FANT_GAME_PLATFORM_SDL3_RENDERER_3D_HPP
#define FANT_GAME_PLATFORM_SDL3_RENDERER_3D_HPP

#include "gpu_context.hpp"
#include "graybox_meshes.hpp"
#include "render_scene_3d.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace platform_sdl3 {

/**
 * @brief Move-only RAII SDL_GPU 3D renderer consuming platform-agnostic game_core::RenderScene3D.
 *
 * Manages lit-graybox and debug-line graphics pipelines, static procedural GPU mesh buffers
 * (Box, CharacterProxy, GroundGrid), and a reusable dynamic vertex buffer for meter-scale ground
 * grid lines and 3D debug lines. Must be destroyed before the GpuContext whose device it uses.
 * Supports an explicit headless mode matching GpuContext::is_headless() for CI verification.
 */
class Renderer3D {
public:
    /**
     * @brief Releases all owned SDL_GPU graphics pipelines, vertex/index buffers, and transfer buffers.
     */
    ~Renderer3D() noexcept;

    Renderer3D(const Renderer3D&) = delete;
    Renderer3D& operator=(const Renderer3D&) = delete;

    /**
     * @brief Transfers ownership from another Renderer3D, leaving the source empty and invalid.
     *
     * @param other Source Renderer3D whose GPU handles are moved out.
     */
    Renderer3D(Renderer3D&& other) noexcept;

    /**
     * @brief Releases currently owned GPU resources and takes ownership from another Renderer3D.
     *
     * @param other Source Renderer3D whose GPU handles are moved out.
     * @return Reference to this Renderer3D.
     */
    Renderer3D& operator=(Renderer3D&& other) noexcept;

    /**
     * @brief Creates a headless or live SDL_GPU Renderer3D bound to a validated GpuContext.
     *
     * Compiles built-in DXBC shaders, constructs depth-tested lit and debug-line graphics
     * pipelines, uploads static procedural meshes, and allocates the dynamic line buffer.
     *
     * @param context Active GpuContext owning the SDL_GPUDevice (or headless configuration).
     * @return Owning Renderer3D on success, or std::nullopt on invalid context or GPU failure.
     */
    [[nodiscard]] static std::optional<Renderer3D> create(const GpuContext& context) noexcept;

    /**
     * @brief Renders a complete game_core::RenderScene3D frame to the swapchain and depth target.
     *
     * Validates camera math and scene commands in both headless and live GPU modes. Handles
     * minimized windows cleanly when swapchain acquisition yields nullptr.
     *
     * @param context Active GpuContext matching this renderer's mode and owning swapchain/depth.
     * @param scene Read-only 3D scene buffer containing camera, light, meshes, and debug lines.
     * @return true if the frame validated and submitted cleanly; false on invalid state or GPU error.
     */
    [[nodiscard]] bool render(
        GpuContext& context,
        const game_core::RenderScene3D& scene) noexcept;

    /**
     * @brief Reports whether this renderer owns a valid live GPU or headless pipeline configuration.
     *
     * @return true if initialized and usable; false if moved-from.
     */
    [[nodiscard]] bool is_valid() const noexcept;

    /**
     * @brief Reports whether this renderer operates in headless (no-GPU) verification mode.
     *
     * @return true if valid and headless; false otherwise.
     */
    [[nodiscard]] bool is_headless() const noexcept;

private:
    // 4U corresponds to the four game_core::MeshId enumerators: Box, CharacterProxy, GroundGrid, Sphere.
    static constexpr std::size_t kMeshSlotCount{4U};

    /**
     * @brief Static GPU vertex and index buffers backing a single procedural MeshId.
     */
    struct GpuMeshBuffers {
        SDL_GPUBuffer* vertex_buffer{nullptr};  ///< Owned static vertex buffer on GPU.
        SDL_GPUBuffer* index_buffer{nullptr};   ///< Owned static uint16 index buffer on GPU.
        std::uint32_t index_count{0U};          ///< Number of triangle indices to draw.
    };

    /**
     * @brief Private default constructor used internally by Renderer3D::create().
     */
    Renderer3D() noexcept = default;

    /**
     * @brief Releases all owned SDL_GPU pipelines and buffers cleanly and resets members.
     */
    void destroy() noexcept;

    /**
     * @brief Populates scratch_lines_ with ground grid lines plus scene debug lines (zero alloc).
     *
     * @param scene Source 3D render scene carrying optional GroundGrid and DebugLineCommands.
     */
    void collect_frame_lines(const game_core::RenderScene3D& scene) noexcept;

    SDL_GPUDevice* device_{nullptr};                         ///< Non-owning GPU device pointer.
    SDL_GPUGraphicsPipeline* lit_pipeline_{nullptr};         ///< Depth-tested lit graybox PSO.
    SDL_GPUGraphicsPipeline* line_pipeline_{nullptr};        ///< Depth-tested debug line PSO.
    std::array<GpuMeshBuffers, kMeshSlotCount> meshes_{};    ///< Static buffers per MeshId.
    SDL_GPUBuffer* line_vertex_buffer_{nullptr};             ///< Dynamic GPU line vertex buffer.
    SDL_GPUTransferBuffer* line_transfer_buffer_{nullptr};   ///< Staging transfer buffer for lines.
    std::vector<DebugLineVertex3D> scratch_lines_{};         ///< Pre-reserved per-frame line scratch.
    bool headless_{false};                                   ///< True when running in headless mode.
    bool valid_{false};                                      ///< Active initialization flag.
};

}  // namespace platform_sdl3

#endif  // FANT_GAME_PLATFORM_SDL3_RENDERER_3D_HPP
