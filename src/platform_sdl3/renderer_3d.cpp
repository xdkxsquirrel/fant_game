#include "renderer_3d.hpp"

#include "math_3d.hpp"
#include "shader_loader.hpp"

#include <cstdio>
#include <cstring>
#include <utility>

namespace platform_sdl3 {

namespace {

// 4096U vertices = 2048 line segments (~112 KB), comfortably holding a 60 m x 60 m meter grid
// (244 vertices) plus up to RenderScene3D::kMaxDebugLines (1024 vertices) with ample headroom.
constexpr std::size_t kMaxLineVertices{4096U};

// 1.0F / 255.0F normalizes 8-bit sRGB/RGBA channel values into shader [0.0, 1.0] floats.
constexpr float kInvColorChannelMax{1.0F / 255.0F};

// 1.0 m minor spacing and every 5th line highlighted give crisp metric scale on the graybox floor.
constexpr float kGroundGridMinorSpacingMeters{1.0F};
constexpr std::uint32_t kGroundGridMajorEvery{5U};

// 0.01 m vertical lift prevents meter-scale grid lines from Z-fighting against the ground quad.
constexpr float kGroundGridLiftMeters{0.01F};

// 0.5F converts full ground quad scale into half-extents for append_ground_grid_lines().
constexpr float kHalfFactor{0.5F};

// 1.0F clears the [0.0, 1.0] D32_FLOAT depth buffer to maximum far-plane depth each frame.
constexpr float kFarDepthClear{1.0F};

// 0U binds uniform buffers to HLSL slot b0 (space1 for vertex, space3 for fragment).
constexpr Uint32 kUniformSlot0{0U};

// Byte offsets matching tightly packed LitVertex3D and DebugLineVertex3D structs.
constexpr Uint32 kPositionOffsetBytes{0U};
constexpr Uint32 kSecondAttributeOffsetBytes{12U};

/**
 * @brief Vertex uniform payload matching graybox lit HLSL cbuffer at register(b0, space1).
 */
struct LitVertexUniforms {
    game_core::Mat4f view_proj{};  ///< Combined projection * view column-major matrix.
    game_core::Mat4f model{};      ///< Per-instance T * Ry * Rx * S column-major model matrix.
    float tint_r{1.0F};            ///< Normalized red channel in [0, 1].
    float tint_g{1.0F};            ///< Normalized green channel in [0, 1].
    float tint_b{1.0F};            ///< Normalized blue channel in [0, 1].
    float tint_a{1.0F};            ///< Normalized alpha channel in [0, 1].
};

/**
 * @brief Fragment uniform payload matching graybox lit HLSL cbuffer at register(b0, space3).
 */
struct LitFragmentUniforms {
    float to_sun_x{0.0F};          ///< Unit direction X pointing toward the sun.
    float to_sun_y{1.0F};          ///< Unit direction Y pointing toward the sun.
    float to_sun_z{0.0F};          ///< Unit direction Z pointing toward the sun.
    float ambient_strength{0.35F}; ///< Ambient fill weight in [0, 1].
    float sun_r{1.0F};             ///< Sun red channel in [0, 1].
    float sun_g{1.0F};             ///< Sun green channel in [0, 1].
    float sun_b{1.0F};             ///< Sun blue channel in [0, 1].
    float sun_a{1.0F};             ///< Sun alpha channel in [0, 1].
    float ambient_r{0.25F};        ///< Ambient sky fill red channel in [0, 1].
    float ambient_g{0.30F};        ///< Ambient sky fill green channel in [0, 1].
    float ambient_b{0.40F};        ///< Ambient sky fill blue channel in [0, 1].
    float ambient_a{1.0F};         ///< Ambient alpha channel in [0, 1].
};

/**
 * @brief Vertex uniform payload matching debug-line HLSL cbuffer at register(b0, space1).
 */
struct LineVertexUniforms {
    game_core::Mat4f view_proj{};  ///< Combined projection * view column-major matrix.
};

// Verify uniform buffer byte sizes align to 16-byte HLSL cbuffer register boundaries.
static_assert(sizeof(LitVertexUniforms) == 144U, "LitVertexUniforms must be 144 bytes");
static_assert(sizeof(LitFragmentUniforms) == 48U, "LitFragmentUniforms must be 48 bytes");
static_assert(sizeof(LineVertexUniforms) == 64U, "LineVertexUniforms must be 64 bytes");

/**
 * @brief Maps a game_core::MeshId enumerator exhaustively to its internal GPU slot index [0, 3].
 *
 * @param mesh_id Procedural mesh identifier.
 * @return Zero-based array slot index.
 */
[[nodiscard]] std::size_t mesh_slot_index(const game_core::MeshId mesh_id) noexcept {
    // Dispatch exhaustively without a default branch so new MeshId values trigger compile errors.
    switch (mesh_id) {
        case game_core::MeshId::Box:
            return 0U;
        case game_core::MeshId::CharacterProxy:
            return 1U;
        case game_core::MeshId::GroundGrid:
            return 2U;
        case game_core::MeshId::Sphere:
            return 3U;
    }
    return 0U;
}

/**
 * @brief Converts an 8-bit ColorRgba into an SDL_FColor normalized to [0.0, 1.0].
 *
 * @param color 8-bit RGBA color value.
 * @return Floating-point SDL_FColor for render pass clearing.
 */
[[nodiscard]] SDL_FColor to_sdl_fcolor(const game_core::ColorRgba& color) noexcept {
    return SDL_FColor{
        static_cast<float>(color.r) * kInvColorChannelMax,
        static_cast<float>(color.g) * kInvColorChannelMax,
        static_cast<float>(color.b) * kInvColorChannelMax,
        static_cast<float>(color.a) * kInvColorChannelMax};
}

/**
 * @brief Wraps CompiledShader bytecode into an SDL_GPUShader handle for the requested stage.
 *
 * @param device Valid SDL_GPUDevice handle.
 * @param shader Compiled DXBC shader bytecode and uniform metadata.
 * @param stage SDL_GPU vertex or fragment shader stage.
 * @return Created SDL_GPUShader handle, or nullptr on error.
 */
[[nodiscard]] SDL_GPUShader* create_gpu_shader(
    SDL_GPUDevice* const device,
    const CompiledShader& shader,
    const SDL_GPUShaderStage stage) noexcept {
    SDL_GPUShaderCreateInfo info{};
    info.code_size = shader.bytecode.size();
    info.code = shader.bytecode.data();
    info.entrypoint = shader.entry_point;
    info.format = shader.format;
    info.stage = stage;
    info.num_uniform_buffers = shader.num_uniform_buffers;

    SDL_GPUShader* const handle{SDL_CreateGPUShader(device, &info)};
    // Log diagnostics immediately if driver shader ingestion fails.
    if (handle == nullptr) {
        std::fprintf(stderr, "SDL_CreateGPUShader failed: %s\n", SDL_GetError());
    }
    return handle;
}

/**
 * @brief Creates the depth-tested directional-lit graybox triangle graphics pipeline.
 *
 * @param device Valid SDL_GPUDevice handle.
 * @param swapchain_format Color format of the claimed window swapchain.
 * @return Created SDL_GPUGraphicsPipeline handle, or nullptr on shader/pipeline error.
 */
[[nodiscard]] SDL_GPUGraphicsPipeline* create_lit_pipeline(
    SDL_GPUDevice* const device,
    const SDL_GPUTextureFormat swapchain_format) noexcept {
    // Compile built-in lit vertex/fragment DXBC shaders and upload temporary SDL_GPUShader objects.
    const auto maybe_shaders{compile_graybox_lit_shaders()};
    if (!maybe_shaders.has_value()) {
        return nullptr;
    }

    SDL_GPUShader* const vs{
        create_gpu_shader(device, maybe_shaders->vertex, SDL_GPU_SHADERSTAGE_VERTEX)};
    SDL_GPUShader* const fs{
        create_gpu_shader(device, maybe_shaders->fragment, SDL_GPU_SHADERSTAGE_FRAGMENT)};
    if ((vs == nullptr) || (fs == nullptr)) {
        if (vs != nullptr) {
            SDL_ReleaseGPUShader(device, vs);
        }
        if (fs != nullptr) {
            SDL_ReleaseGPUShader(device, fs);
        }
        return nullptr;
    }

    // Describe LitVertex3D interleaved vertex buffer: location 0 = position, location 1 = normal.
    SDL_GPUVertexBufferDescription vb_desc{};
    vb_desc.slot = 0U;
    vb_desc.pitch = static_cast<Uint32>(sizeof(LitVertex3D));
    vb_desc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    SDL_GPUVertexAttribute attrs[2]{};
    attrs[0].location = 0U;
    attrs[0].buffer_slot = 0U;
    attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    attrs[0].offset = kPositionOffsetBytes;
    attrs[1].location = 1U;
    attrs[1].buffer_slot = 0U;
    attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    attrs[1].offset = kSecondAttributeOffsetBytes;

    SDL_GPUColorTargetDescription color_target{};
    color_target.format = swapchain_format;

    // Configure back-face CCW culling and LESS depth testing against D32_FLOAT.
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs;
    info.fragment_shader = fs;
    info.vertex_input_state.vertex_buffer_descriptions = &vb_desc;
    info.vertex_input_state.num_vertex_buffers = 1U;
    info.vertex_input_state.vertex_attributes = attrs;
    info.vertex_input_state.num_vertex_attributes = 2U;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_BACK;
    info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = true;
    info.target_info.color_target_descriptions = &color_target;
    info.target_info.num_color_targets = 1U;
    info.target_info.depth_stencil_format = GpuContext::kDepthFormat;
    info.target_info.has_depth_stencil_target = true;

    SDL_GPUGraphicsPipeline* const pipeline{SDL_CreateGPUGraphicsPipeline(device, &info)};
    // Always release temporary SDL_GPUShader handles once pipeline creation finishes.
    SDL_ReleaseGPUShader(device, vs);
    SDL_ReleaseGPUShader(device, fs);

    if (pipeline == nullptr) {
        std::fprintf(stderr, "SDL_CreateGPUGraphicsPipeline (lit) failed: %s\n", SDL_GetError());
    }
    return pipeline;
}

/**
 * @brief Creates the depth-tested 3D debug-line and ground-grid LINELIST graphics pipeline.
 *
 * @param device Valid SDL_GPUDevice handle.
 * @param swapchain_format Color format of the claimed window swapchain.
 * @return Created SDL_GPUGraphicsPipeline handle, or nullptr on shader/pipeline error.
 */
[[nodiscard]] SDL_GPUGraphicsPipeline* create_line_pipeline(
    SDL_GPUDevice* const device,
    const SDL_GPUTextureFormat swapchain_format) noexcept {
    // Compile built-in unlit line DXBC shaders and upload temporary SDL_GPUShader objects.
    const auto maybe_shaders{compile_debug_line_shaders()};
    if (!maybe_shaders.has_value()) {
        return nullptr;
    }

    SDL_GPUShader* const vs{
        create_gpu_shader(device, maybe_shaders->vertex, SDL_GPU_SHADERSTAGE_VERTEX)};
    SDL_GPUShader* const fs{
        create_gpu_shader(device, maybe_shaders->fragment, SDL_GPU_SHADERSTAGE_FRAGMENT)};
    if ((vs == nullptr) || (fs == nullptr)) {
        if (vs != nullptr) {
            SDL_ReleaseGPUShader(device, vs);
        }
        if (fs != nullptr) {
            SDL_ReleaseGPUShader(device, fs);
        }
        return nullptr;
    }

    // Describe DebugLineVertex3D interleaved buffer: location 0 = float3 pos, location 1 = float4 color.
    SDL_GPUVertexBufferDescription vb_desc{};
    vb_desc.slot = 0U;
    vb_desc.pitch = static_cast<Uint32>(sizeof(DebugLineVertex3D));
    vb_desc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    SDL_GPUVertexAttribute attrs[2]{};
    attrs[0].location = 0U;
    attrs[0].buffer_slot = 0U;
    attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    attrs[0].offset = kPositionOffsetBytes;
    attrs[1].location = 1U;
    attrs[1].buffer_slot = 0U;
    attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
    attrs[1].offset = kSecondAttributeOffsetBytes;

    SDL_GPUColorTargetDescription color_target{};
    color_target.format = swapchain_format;

    // Configure LINELIST topology with depth testing against the shared D32_FLOAT depth target.
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vs;
    info.fragment_shader = fs;
    info.vertex_input_state.vertex_buffer_descriptions = &vb_desc;
    info.vertex_input_state.num_vertex_buffers = 1U;
    info.vertex_input_state.vertex_attributes = attrs;
    info.vertex_input_state.num_vertex_attributes = 2U;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_LINELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = false;
    info.target_info.color_target_descriptions = &color_target;
    info.target_info.num_color_targets = 1U;
    info.target_info.depth_stencil_format = GpuContext::kDepthFormat;
    info.target_info.has_depth_stencil_target = true;

    SDL_GPUGraphicsPipeline* const pipeline{SDL_CreateGPUGraphicsPipeline(device, &info)};
    // Always release temporary SDL_GPUShader handles immediately after pipeline creation.
    SDL_ReleaseGPUShader(device, vs);
    SDL_ReleaseGPUShader(device, fs);

    if (pipeline == nullptr) {
        std::fprintf(stderr, "SDL_CreateGPUGraphicsPipeline (line) failed: %s\n", SDL_GetError());
    }
    return pipeline;
}

/**
 * @brief Uploads raw CPU bytes into a newly created static SDL_GPUBuffer using an active copy pass.
 *
 * @param device Valid SDL_GPUDevice handle.
 * @param copy_pass Active SDL_GPUCopyPass recording upload commands.
 * @param usage SDL_GPU buffer usage flag (VERTEX or INDEX).
 * @param data Pointer to raw source bytes.
 * @param byte_size Number of bytes to allocate and upload (> 0).
 * @param out_transfer Receives the temporary transfer buffer for post-submit release.
 * @return Created SDL_GPUBuffer handle, or nullptr on allocation/map error.
 */
[[nodiscard]] SDL_GPUBuffer* stage_static_gpu_buffer(
    SDL_GPUDevice* const device,
    SDL_GPUCopyPass* const copy_pass,
    const SDL_GPUBufferUsageFlags usage,
    const void* const data,
    const std::size_t byte_size,
    SDL_GPUTransferBuffer*& out_transfer) noexcept {
    out_transfer = nullptr;
    // Reject empty uploads before creating zero-sized GPU resources.
    if ((data == nullptr) || (byte_size == 0U)) {
        return nullptr;
    }

    SDL_GPUBufferCreateInfo buf_info{};
    buf_info.usage = usage;
    buf_info.size = static_cast<Uint32>(byte_size);
    SDL_GPUBuffer* const gpu_buffer{SDL_CreateGPUBuffer(device, &buf_info)};
    if (gpu_buffer == nullptr) {
        std::fprintf(stderr, "SDL_CreateGPUBuffer failed: %s\n", SDL_GetError());
        return nullptr;
    }

    SDL_GPUTransferBufferCreateInfo xfer_info{};
    xfer_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    xfer_info.size = static_cast<Uint32>(byte_size);
    SDL_GPUTransferBuffer* const xfer{SDL_CreateGPUTransferBuffer(device, &xfer_info)};
    if (xfer == nullptr) {
        std::fprintf(stderr, "SDL_CreateGPUTransferBuffer failed: %s\n", SDL_GetError());
        SDL_ReleaseGPUBuffer(device, gpu_buffer);
        return nullptr;
    }

    // Copy CPU mesh bytes into the mapped staging buffer and schedule GPU copy-pass upload.
    void* const mapped{SDL_MapGPUTransferBuffer(device, xfer, false)};
    if (mapped == nullptr) {
        std::fprintf(stderr, "SDL_MapGPUTransferBuffer failed: %s\n", SDL_GetError());
        SDL_ReleaseGPUTransferBuffer(device, xfer);
        SDL_ReleaseGPUBuffer(device, gpu_buffer);
        return nullptr;
    }
    std::memcpy(mapped, data, byte_size);
    SDL_UnmapGPUTransferBuffer(device, xfer);

    SDL_GPUTransferBufferLocation src{xfer, 0U};
    SDL_GPUBufferRegion dst{gpu_buffer, 0U, static_cast<Uint32>(byte_size)};
    SDL_UploadToGPUBuffer(copy_pass, &src, &dst, false);
    out_transfer = xfer;
    return gpu_buffer;
}

/**
 * @brief Converts game_core::DirectionalLight3D into LitFragmentUniforms with toward-sun direction.
 *
 * @param light Scene directional sunlight and ambient configuration.
 * @return Packed LitFragmentUniforms ready for SDL_PushGPUFragmentUniformData.
 */
[[nodiscard]] LitFragmentUniforms build_fragment_uniforms(
    const game_core::DirectionalLight3D& light) noexcept {
    // Negate normalized light travel vector so shader N dot L points toward the overhead sun.
    const game_core::Vec3f travel_dir{game_core::normalize_vec3(light.direction)};
    const game_core::Vec3f to_sun{
        (game_core::vec3_length_sq(travel_dir) > 0.0F)
            ? game_core::vec3_scale(travel_dir, -1.0F)
            : game_core::Vec3f{0.0F, 1.0F, 0.0F}};

    LitFragmentUniforms u{};
    u.to_sun_x = to_sun.x;
    u.to_sun_y = to_sun.y;
    u.to_sun_z = to_sun.z;
    u.ambient_strength = light.ambient_strength;
    u.sun_r = static_cast<float>(light.sun_color.r) * kInvColorChannelMax;
    u.sun_g = static_cast<float>(light.sun_color.g) * kInvColorChannelMax;
    u.sun_b = static_cast<float>(light.sun_color.b) * kInvColorChannelMax;
    u.sun_a = static_cast<float>(light.sun_color.a) * kInvColorChannelMax;
    u.ambient_r = static_cast<float>(light.ambient_color.r) * kInvColorChannelMax;
    u.ambient_g = static_cast<float>(light.ambient_color.g) * kInvColorChannelMax;
    u.ambient_b = static_cast<float>(light.ambient_color.b) * kInvColorChannelMax;
    u.ambient_a = static_cast<float>(light.ambient_color.a) * kInvColorChannelMax;
    return u;
}

}  // namespace

/**
 * @brief Releases all owned SDL_GPU graphics pipelines, vertex/index buffers, and transfer buffers.
 */
Renderer3D::~Renderer3D() noexcept {
    destroy();
}

/**
 * @brief Transfers ownership from another Renderer3D, leaving the source empty and invalid.
 *
 * @param other Source Renderer3D whose GPU handles are moved out.
 */
Renderer3D::Renderer3D(Renderer3D&& other) noexcept
    : device_{std::exchange(other.device_, nullptr)},
      lit_pipeline_{std::exchange(other.lit_pipeline_, nullptr)},
      line_pipeline_{std::exchange(other.line_pipeline_, nullptr)},
      meshes_{std::exchange(other.meshes_, std::array<GpuMeshBuffers, kMeshSlotCount>{})},
      line_vertex_buffer_{std::exchange(other.line_vertex_buffer_, nullptr)},
      line_transfer_buffer_{std::exchange(other.line_transfer_buffer_, nullptr)},
      scratch_lines_{std::move(other.scratch_lines_)},
      headless_{std::exchange(other.headless_, false)},
      valid_{std::exchange(other.valid_, false)} {}

/**
 * @brief Releases currently owned GPU resources and takes ownership from another Renderer3D.
 *
 * @param other Source Renderer3D whose GPU handles are moved out.
 * @return Reference to this Renderer3D.
 */
Renderer3D& Renderer3D::operator=(Renderer3D&& other) noexcept {
    // Guard against self-move assignment before releasing owned resources.
    if (this != &other) {
        destroy();
        device_ = std::exchange(other.device_, nullptr);
        lit_pipeline_ = std::exchange(other.lit_pipeline_, nullptr);
        line_pipeline_ = std::exchange(other.line_pipeline_, nullptr);
        meshes_ = std::exchange(other.meshes_, std::array<GpuMeshBuffers, kMeshSlotCount>{});
        line_vertex_buffer_ = std::exchange(other.line_vertex_buffer_, nullptr);
        line_transfer_buffer_ = std::exchange(other.line_transfer_buffer_, nullptr);
        scratch_lines_ = std::move(other.scratch_lines_);
        headless_ = std::exchange(other.headless_, false);
        valid_ = std::exchange(other.valid_, false);
    }
    return *this;
}

/**
 * @brief Creates a headless or live SDL_GPU Renderer3D bound to a validated GpuContext.
 *
 * @param context Active GpuContext owning the SDL_GPUDevice (or headless configuration).
 * @return Owning Renderer3D on success, or std::nullopt on invalid context or GPU failure.
 */
std::optional<Renderer3D> Renderer3D::create(const GpuContext& context) noexcept {
    // Reject moved-from or uninitialized GpuContext immediately.
    if (!context.is_valid()) {
        return std::nullopt;
    }

    Renderer3D renderer{};
    // Return a lightweight headless renderer when GpuContext operates without GPU hardware.
    if (context.is_headless()) {
        renderer.headless_ = true;
        renderer.valid_ = true;
        return renderer;
    }

    SDL_GPUDevice* const device{context.device()};
    if (device == nullptr) {
        return std::nullopt;
    }
    renderer.device_ = device;

    // Step 1: Create depth-tested lit graybox and unlit debug-line graphics pipelines.
    renderer.lit_pipeline_ = create_lit_pipeline(device, context.swapchain_format());
    renderer.line_pipeline_ = create_line_pipeline(device, context.swapchain_format());
    if ((renderer.lit_pipeline_ == nullptr) || (renderer.line_pipeline_ == nullptr)) {
        return std::nullopt;
    }

    // Step 2: Allocate dynamic line vertex buffer, staging transfer buffer, and CPU scratch vector.
    const Uint32 line_buffer_bytes{static_cast<Uint32>(kMaxLineVertices * sizeof(DebugLineVertex3D))};
    SDL_GPUBufferCreateInfo line_buf_info{SDL_GPU_BUFFERUSAGE_VERTEX, line_buffer_bytes, 0U};
    renderer.line_vertex_buffer_ = SDL_CreateGPUBuffer(device, &line_buf_info);
    SDL_GPUTransferBufferCreateInfo line_xfer_info{
        SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
        line_buffer_bytes,
        0U};
    renderer.line_transfer_buffer_ = SDL_CreateGPUTransferBuffer(device, &line_xfer_info);
    if ((renderer.line_vertex_buffer_ == nullptr) || (renderer.line_transfer_buffer_ == nullptr)) {
        std::fprintf(stderr, "Failed to allocate dynamic line GPU buffers: %s\n", SDL_GetError());
        return std::nullopt;
    }

    // Step 3: Build and upload static procedural meshes in a single GPU copy pass.
    try {
        renderer.scratch_lines_.reserve(kMaxLineVertices);
        SDL_GPUCommandBuffer* const upload_cmd{SDL_AcquireGPUCommandBuffer(device)};
        if (upload_cmd == nullptr) {
            std::fprintf(stderr, "SDL_AcquireGPUCommandBuffer (upload) failed: %s\n", SDL_GetError());
            return std::nullopt;
        }
        SDL_GPUCopyPass* const copy_pass{SDL_BeginGPUCopyPass(upload_cmd)};
        if (copy_pass == nullptr) {
            (void)SDL_SubmitGPUCommandBuffer(upload_cmd);
            return std::nullopt;
        }

        std::vector<SDL_GPUTransferBuffer*> temp_transfers{};
        constexpr std::array<game_core::MeshId, kMeshSlotCount> kAllMeshes{
            game_core::MeshId::Box,
            game_core::MeshId::CharacterProxy,
            game_core::MeshId::GroundGrid,
            game_core::MeshId::Sphere};
        bool upload_ok{true};

        for (const game_core::MeshId mesh_id : kAllMeshes) {
            const MeshGeometry3D geom{build_mesh_geometry(mesh_id)};
            const std::size_t slot{mesh_slot_index(mesh_id)};
            SDL_GPUTransferBuffer* vb_xfer{nullptr};
            SDL_GPUTransferBuffer* ib_xfer{nullptr};

            renderer.meshes_[slot].vertex_buffer = stage_static_gpu_buffer(
                device,
                copy_pass,
                SDL_GPU_BUFFERUSAGE_VERTEX,
                geom.vertices.data(),
                geom.vertices.size() * sizeof(LitVertex3D),
                vb_xfer);
            if (vb_xfer != nullptr) {
                temp_transfers.push_back(vb_xfer);
            }

            renderer.meshes_[slot].index_buffer = stage_static_gpu_buffer(
                device,
                copy_pass,
                SDL_GPU_BUFFERUSAGE_INDEX,
                geom.indices.data(),
                geom.indices.size() * sizeof(std::uint16_t),
                ib_xfer);
            if (ib_xfer != nullptr) {
                temp_transfers.push_back(ib_xfer);
            }
            renderer.meshes_[slot].index_count = static_cast<std::uint32_t>(geom.indices.size());

            if ((renderer.meshes_[slot].vertex_buffer == nullptr) ||
                (renderer.meshes_[slot].index_buffer == nullptr)) {
                upload_ok = false;
                break;
            }
        }

        SDL_EndGPUCopyPass(copy_pass);
        const bool submitted{SDL_SubmitGPUCommandBuffer(upload_cmd)};
        // Release all temporary mesh upload transfer buffers once submitted.
        for (SDL_GPUTransferBuffer* const xfer : temp_transfers) {
            SDL_ReleaseGPUTransferBuffer(device, xfer);
        }
        if ((!upload_ok) || (!submitted)) {
            return std::nullopt;
        }
    } catch (...) {
        std::fprintf(stderr, "Exception during Renderer3D mesh staging\n");
        return std::nullopt;
    }

    renderer.valid_ = true;
    return renderer;
}

/**
 * @brief Renders a complete game_core::RenderScene3D frame to the swapchain and depth target.
 *
 * @param context Active GpuContext matching this renderer's mode and owning swapchain/depth.
 * @param scene Read-only 3D scene buffer containing camera, light, meshes, and debug lines.
 * @return true if the frame validated and submitted cleanly; false on invalid state or GPU error.
 */
bool Renderer3D::render(GpuContext& context, const game_core::RenderScene3D& scene) noexcept {
    // Reject invalid renderer/context states or mismatched headless modes immediately.
    if ((!is_valid()) || (!context.is_valid()) || (headless_ != context.is_headless())) {
        return false;
    }

    // Validate scene camera invariants and build view + [0, 1] projection matrices.
    const game_core::CameraState3D& cam{scene.camera()};
    if (game_core::validate_camera_state_3d(cam) != game_core::ErrorCode::Ok) {
        return false;
    }
    const auto maybe_view{game_core::mat4_look_at_rh(cam.eye, cam.target, cam.up)};
    const auto maybe_proj{game_core::mat4_perspective_rh_zo(
        cam.fov_y_radians,
        cam.aspect_ratio,
        cam.near_z,
        cam.far_z)};
    if ((!maybe_view.has_value()) || (!maybe_proj.has_value())) {
        return false;
    }
    const game_core::Mat4f view_proj{game_core::mat4_multiply(*maybe_proj, *maybe_view)};

    // In headless mode, validate every queued command and return cleanly without GPU calls.
    if (headless_) {
        for (std::size_t i{0U}; i < scene.mesh_count(); ++i) {
            if (!scene.get_mesh(i).has_value()) {
                return false;
            }
        }
        for (std::size_t i{0U}; i < scene.line_count(); ++i) {
            if (!scene.get_line(i).has_value()) {
                return false;
            }
        }
        return true;
    }

    // Acquire GPU command buffer and swapchain texture for the active frame.
    SDL_GPUCommandBuffer* const cmd_buf{SDL_AcquireGPUCommandBuffer(device_)};
    if (cmd_buf == nullptr) {
        std::fprintf(stderr, "SDL_AcquireGPUCommandBuffer failed: %s\n", SDL_GetError());
        return false;
    }

    SDL_GPUTexture* swapchain_tex{nullptr};
    Uint32 sw_w{0U};
    Uint32 sw_h{0U};
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(
            cmd_buf,
            context.window(),
            &swapchain_tex,
            &sw_w,
            &sw_h)) {
        std::fprintf(stderr, "SDL_WaitAndAcquireGPUSwapchainTexture failed: %s\n", SDL_GetError());
        (void)SDL_SubmitGPUCommandBuffer(cmd_buf);
        return false;
    }

    // Handle minimized or occluded windows cleanly when no swapchain texture is available.
    if ((swapchain_tex == nullptr) || (sw_w == 0U) || (sw_h == 0U)) {
        return SDL_SubmitGPUCommandBuffer(cmd_buf);
    }

    // Keep the D32_FLOAT depth texture sized identically to the acquired swapchain image.
    if (!context.ensure_depth_texture(static_cast<std::uint32_t>(sw_w), static_cast<std::uint32_t>(sw_h))) {
        (void)SDL_SubmitGPUCommandBuffer(cmd_buf);
        return false;
    }

    // Upload per-frame ground grid + scene debug lines in a copy pass before the render pass.
    collect_frame_lines(scene);
    const std::size_t upload_vertex_count{
        (scratch_lines_.size() < kMaxLineVertices) ? scratch_lines_.size() : kMaxLineVertices};
    if (upload_vertex_count > 0U) {
        const std::size_t upload_bytes{upload_vertex_count * sizeof(DebugLineVertex3D)};
        void* const mapped{SDL_MapGPUTransferBuffer(device_, line_transfer_buffer_, true)};
        if (mapped == nullptr) {
            (void)SDL_SubmitGPUCommandBuffer(cmd_buf);
            return false;
        }
        std::memcpy(mapped, scratch_lines_.data(), upload_bytes);
        SDL_UnmapGPUTransferBuffer(device_, line_transfer_buffer_);

        SDL_GPUCopyPass* const copy_pass{SDL_BeginGPUCopyPass(cmd_buf)};
        if (copy_pass == nullptr) {
            (void)SDL_SubmitGPUCommandBuffer(cmd_buf);
            return false;
        }
        SDL_GPUTransferBufferLocation src{line_transfer_buffer_, 0U};
        SDL_GPUBufferRegion dst{line_vertex_buffer_, 0U, static_cast<Uint32>(upload_bytes)};
        SDL_UploadToGPUBuffer(copy_pass, &src, &dst, true);
        SDL_EndGPUCopyPass(copy_pass);
    }

    // Configure color clear (sky slate) and D32_FLOAT depth clear (1.0F) for the main render pass.
    SDL_GPUColorTargetInfo color_target{};
    color_target.texture = swapchain_tex;
    color_target.clear_color = to_sdl_fcolor(scene.light().clear_color);
    color_target.load_op = SDL_GPU_LOADOP_CLEAR;
    color_target.store_op = SDL_GPU_STOREOP_STORE;

    SDL_GPUDepthStencilTargetInfo depth_target{};
    depth_target.texture = context.depth_texture();
    depth_target.clear_depth = kFarDepthClear;
    depth_target.load_op = SDL_GPU_LOADOP_CLEAR;
    depth_target.store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth_target.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depth_target.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth_target.cycle = true;

    SDL_GPURenderPass* const render_pass{
        SDL_BeginGPURenderPass(cmd_buf, &color_target, 1U, &depth_target)};
    if (render_pass == nullptr) {
        std::fprintf(stderr, "SDL_BeginGPURenderPass failed: %s\n", SDL_GetError());
        (void)SDL_SubmitGPUCommandBuffer(cmd_buf);
        return false;
    }

    // Pass 1: Draw all lit graybox meshes with directional + hemisphere lighting.
    SDL_BindGPUGraphicsPipeline(render_pass, lit_pipeline_);
    const LitFragmentUniforms frag_uniforms{build_fragment_uniforms(scene.light())};
    SDL_PushGPUFragmentUniformData(
        cmd_buf,
        kUniformSlot0,
        &frag_uniforms,
        static_cast<Uint32>(sizeof(frag_uniforms)));

    for (std::size_t i{0U}; i < scene.mesh_count(); ++i) {
        const auto maybe_cmd{scene.get_mesh(i)};
        if (!maybe_cmd.has_value()) {
            continue;
        }
        const std::size_t slot{mesh_slot_index(maybe_cmd->mesh_id)};
        const GpuMeshBuffers& mesh{meshes_[slot]};

        LitVertexUniforms vert_uniforms{};
        vert_uniforms.view_proj = view_proj;
        vert_uniforms.model = game_core::mat4_from_transform(maybe_cmd->transform);
        vert_uniforms.tint_r = static_cast<float>(maybe_cmd->color.r) * kInvColorChannelMax;
        vert_uniforms.tint_g = static_cast<float>(maybe_cmd->color.g) * kInvColorChannelMax;
        vert_uniforms.tint_b = static_cast<float>(maybe_cmd->color.b) * kInvColorChannelMax;
        vert_uniforms.tint_a = static_cast<float>(maybe_cmd->color.a) * kInvColorChannelMax;

        SDL_PushGPUVertexUniformData(
            cmd_buf,
            kUniformSlot0,
            &vert_uniforms,
            static_cast<Uint32>(sizeof(vert_uniforms)));

        const SDL_GPUBufferBinding vb_bind{mesh.vertex_buffer, 0U};
        const SDL_GPUBufferBinding ib_bind{mesh.index_buffer, 0U};
        SDL_BindGPUVertexBuffers(render_pass, 0U, &vb_bind, 1U);
        SDL_BindGPUIndexBuffer(render_pass, &ib_bind, SDL_GPU_INDEXELEMENTSIZE_16BIT);
        SDL_DrawGPUIndexedPrimitives(render_pass, mesh.index_count, 1U, 0U, 0, 0U);
    }

    // Pass 2: Draw meter-scale ground grid lines and game_core 3D debug lines.
    if (upload_vertex_count > 0U) {
        SDL_BindGPUGraphicsPipeline(render_pass, line_pipeline_);
        const LineVertexUniforms line_uniforms{view_proj};
        SDL_PushGPUVertexUniformData(
            cmd_buf,
            kUniformSlot0,
            &line_uniforms,
            static_cast<Uint32>(sizeof(line_uniforms)));
        const SDL_GPUBufferBinding line_vb_bind{line_vertex_buffer_, 0U};
        SDL_BindGPUVertexBuffers(render_pass, 0U, &line_vb_bind, 1U);
        SDL_DrawGPUPrimitives(render_pass, static_cast<Uint32>(upload_vertex_count), 1U, 0U, 0U);
    }

    SDL_EndGPURenderPass(render_pass);
    return SDL_SubmitGPUCommandBuffer(cmd_buf);
}

/**
 * @brief Reports whether this renderer owns a valid live GPU or headless pipeline configuration.
 *
 * @return true if initialized and usable; false if moved-from.
 */
bool Renderer3D::is_valid() const noexcept {
    return valid_;
}

/**
 * @brief Reports whether this renderer operates in headless (no-GPU) verification mode.
 *
 * @return true if valid and headless; false otherwise.
 */
bool Renderer3D::is_headless() const noexcept {
    return valid_ && headless_;
}

/**
 * @brief Releases all owned SDL_GPU pipelines and buffers cleanly and resets members.
 */
void Renderer3D::destroy() noexcept {
    // Release GPU objects only when a live device pointer is present.
    if (device_ != nullptr) {
        if (line_transfer_buffer_ != nullptr) {
            SDL_ReleaseGPUTransferBuffer(device_, line_transfer_buffer_);
        }
        if (line_vertex_buffer_ != nullptr) {
            SDL_ReleaseGPUBuffer(device_, line_vertex_buffer_);
        }
        for (GpuMeshBuffers& mesh : meshes_) {
            if (mesh.index_buffer != nullptr) {
                SDL_ReleaseGPUBuffer(device_, mesh.index_buffer);
            }
            if (mesh.vertex_buffer != nullptr) {
                SDL_ReleaseGPUBuffer(device_, mesh.vertex_buffer);
            }
            mesh = GpuMeshBuffers{};
        }
        if (line_pipeline_ != nullptr) {
            SDL_ReleaseGPUGraphicsPipeline(device_, line_pipeline_);
        }
        if (lit_pipeline_ != nullptr) {
            SDL_ReleaseGPUGraphicsPipeline(device_, lit_pipeline_);
        }
    }

    device_ = nullptr;
    lit_pipeline_ = nullptr;
    line_pipeline_ = nullptr;
    meshes_ = std::array<GpuMeshBuffers, kMeshSlotCount>{};
    line_vertex_buffer_ = nullptr;
    line_transfer_buffer_ = nullptr;
    scratch_lines_.clear();
    headless_ = false;
    valid_ = false;
}

/**
 * @brief Populates scratch_lines_ with ground grid lines plus scene debug lines.
 *
 * @param scene Source 3D render scene carrying optional GroundGrid and DebugLineCommands.
 */
void Renderer3D::collect_frame_lines(const game_core::RenderScene3D& scene) noexcept {
    scratch_lines_.clear();
    try {
        // Generate meter-scale grid lines for any GroundGrid mesh emitted in the scene.
        for (std::size_t i{0U}; i < scene.mesh_count(); ++i) {
            const auto maybe_cmd{scene.get_mesh(i)};
            if ((!maybe_cmd.has_value()) || (maybe_cmd->mesh_id != game_core::MeshId::GroundGrid)) {
                continue;
            }
            append_ground_grid_lines(
                maybe_cmd->transform.scale.x * kHalfFactor,
                maybe_cmd->transform.scale.z * kHalfFactor,
                maybe_cmd->transform.position.y + kGroundGridLiftMeters,
                kGroundGridMinorSpacingMeters,
                kGroundGridMajorEvery,
                scratch_lines_);
        }

        // Append every explicit 3D debug line segment emitted by game_core.
        for (std::size_t i{0U}; i < scene.line_count(); ++i) {
            const auto maybe_line{scene.get_line(i)};
            if (!maybe_line.has_value()) {
                continue;
            }
            const float r{static_cast<float>(maybe_line->color.r) * kInvColorChannelMax};
            const float g{static_cast<float>(maybe_line->color.g) * kInvColorChannelMax};
            const float b{static_cast<float>(maybe_line->color.b) * kInvColorChannelMax};
            const float a{static_cast<float>(maybe_line->color.a) * kInvColorChannelMax};
            scratch_lines_.push_back(DebugLineVertex3D{
                maybe_line->start.x,
                maybe_line->start.y,
                maybe_line->start.z,
                r,
                g,
                b,
                a});
            scratch_lines_.push_back(DebugLineVertex3D{
                maybe_line->end.x,
                maybe_line->end.y,
                maybe_line->end.z,
                r,
                g,
                b,
                a});
        }
    } catch (...) {
        // Clamp safely on unexpected allocation failure so noexcept render contract holds.
        scratch_lines_.clear();
    }
}

}  // namespace platform_sdl3
