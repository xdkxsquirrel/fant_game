#include "shader_loader.hpp"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <d3dcompiler.h>
#endif

namespace platform_sdl3 {

namespace {

// Vertex stage binds 1 uniform buffer (view_proj, model, tint_color) at register(b0, space1).
constexpr std::uint32_t kGrayboxLitVertexUniformBuffers{1U};

// Fragment stage binds 1 uniform buffer (sun_dir_and_ambient, sun_color, ambient_color) at space3.
constexpr std::uint32_t kGrayboxLitFragmentUniformBuffers{1U};

// Debug line vertex stage binds 1 uniform buffer (view_proj) at register(b0, space1).
constexpr std::uint32_t kDebugLineVertexUniformBuffers{1U};

// Debug line fragment stage outputs interpolated vertex color directly with 0 uniform buffers.
constexpr std::uint32_t kDebugLineFragmentUniformBuffers{0U};

// Canonical entry symbol shared across all built-in HLSL shaders.
constexpr const char* kDefaultEntryPoint{"main"};

// Built-in HLSL SM 5.1 vertex shader for lit graybox 3D meshes obeying SDL_GPU D3D12 rules:
// TEXCOORD0/TEXCOORD1 vertex semantics, register(b0, space1) vertex cbuffer, column-major matrices.
constexpr const char kGrayboxLitVertexHlsl[]{
    "cbuffer VertexUniforms : register(b0, space1) {\n"
    "    column_major float4x4 view_proj;\n"
    "    column_major float4x4 model;\n"
    "    float4 tint_color;\n"
    "};\n"
    "struct VsInput {\n"
    "    float3 position : TEXCOORD0;\n"
    "    float3 normal   : TEXCOORD1;\n"
    "};\n"
    "struct VsOutput {\n"
    "    float4 clip_position : SV_Position;\n"
    "    float3 world_normal  : TEXCOORD0;\n"
    "    float4 tint_color    : TEXCOORD1;\n"
    "};\n"
    "VsOutput main(VsInput input) {\n"
    "    VsOutput output;\n"
    "    float4 world_pos = mul(model, float4(input.position, 1.0));\n"
    "    output.clip_position = mul(view_proj, world_pos);\n"
    "    output.world_normal = mul((float3x3)model, input.normal);\n"
    "    output.tint_color = tint_color;\n"
    "    return output;\n"
    "}\n"};

// Built-in HLSL SM 5.1 fragment shader applying directional sun (N dot L) plus hemisphere ambient
// shading from register(b0, space3) so shadowed graybox faces remain visually distinct in 3D.
constexpr const char kGrayboxLitFragmentHlsl[]{
    "cbuffer FragmentUniforms : register(b0, space3) {\n"
    "    float4 sun_dir_and_ambient;\n"
    "    float4 sun_color;\n"
    "    float4 ambient_color;\n"
    "};\n"
    "struct PsInput {\n"
    "    float4 clip_position : SV_Position;\n"
    "    float3 world_normal  : TEXCOORD0;\n"
    "    float4 tint_color    : TEXCOORD1;\n"
    "};\n"
    "float4 main(PsInput input) : SV_Target0 {\n"
    "    float3 n = normalize(input.world_normal);\n"
    "    float3 l = normalize(sun_dir_and_ambient.xyz);\n"
    "    float ndotl = saturate(dot(n, l));\n"
    "    float hemi = saturate((n.y * 0.5) + 0.5);\n"
    "    float ambient_weight = saturate(sun_dir_and_ambient.w);\n"
    "    float3 ambient = ambient_color.rgb * (ambient_weight * (0.6 + (0.4 * hemi)));\n"
    "    float3 diffuse = sun_color.rgb * ndotl;\n"
    "    float3 lit_rgb = input.tint_color.rgb * (ambient + diffuse);\n"
    "    return float4(lit_rgb, input.tint_color.a);\n"
    "}\n"};

// Built-in HLSL SM 5.1 vertex shader for unlit 3D debug lines and ground grid lines.
constexpr const char kDebugLineVertexHlsl[]{
    "cbuffer LineUniforms : register(b0, space1) {\n"
    "    column_major float4x4 view_proj;\n"
    "};\n"
    "struct VsInput {\n"
    "    float3 position : TEXCOORD0;\n"
    "    float4 color    : TEXCOORD1;\n"
    "};\n"
    "struct VsOutput {\n"
    "    float4 clip_position : SV_Position;\n"
    "    float4 color         : TEXCOORD0;\n"
    "};\n"
    "VsOutput main(VsInput input) {\n"
    "    VsOutput output;\n"
    "    output.clip_position = mul(view_proj, float4(input.position, 1.0));\n"
    "    output.color = input.color;\n"
    "    return output;\n"
    "}\n"};

// Built-in HLSL SM 5.1 fragment shader outputting interpolated debug-line RGBA colors directly.
constexpr const char kDebugLineFragmentHlsl[]{
    "struct PsInput {\n"
    "    float4 clip_position : SV_Position;\n"
    "    float4 color         : TEXCOORD0;\n"
    "};\n"
    "float4 main(PsInput input) : SV_Target0 {\n"
    "    return input.color;\n"
    "}\n"};

#ifdef _WIN32
/**
 * @brief Lightweight RAII guard ensuring COM ID3DBlob objects are always released on scope exit.
 */
struct ComBlobGuard {
    ID3DBlob* ptr{nullptr};  ///< Owned COM blob pointer, or nullptr when empty.

    /**
     * @brief Releases the managed ID3DBlob when non-null.
     */
    ~ComBlobGuard() noexcept {
        // Release the COM reference if D3DCompile allocated a blob.
        if (ptr != nullptr) {
            ptr->Release();
            ptr = nullptr;
        }
    }

    ComBlobGuard() noexcept = default;
    ComBlobGuard(const ComBlobGuard&) = delete;
    ComBlobGuard& operator=(const ComBlobGuard&) = delete;
};

/**
 * @brief Maps a ShaderStage enumerator to its Shader Model 5.1 HLSL profile string.
 *
 * @param stage Target graphics shader stage.
 * @return Null-terminated D3DCompile target profile ("vs_5_1" or "ps_5_1").
 */
[[nodiscard]] const char* dxbc_target_profile(const ShaderStage stage) noexcept {
    // Dispatch exhaustively without a default branch so new stages fail to compile if unhandled.
    switch (stage) {
        case ShaderStage::Vertex:
            return "vs_5_1";
        case ShaderStage::Fragment:
            return "ps_5_1";
    }
    return "vs_5_1";
}
#endif

/**
 * @brief Compiles a matched pair of built-in HLSL vertex and fragment source strings to DXBC.
 *
 * @param vs_source Null-terminated vertex HLSL source string.
 * @param vs_length Byte length of vs_source (excluding null terminator).
 * @param vs_uniform_buffers Number of uniform buffers declared in the vertex stage.
 * @param ps_source Null-terminated fragment HLSL source string.
 * @param ps_length Byte length of ps_source (excluding null terminator).
 * @param ps_uniform_buffers Number of uniform buffers declared in the fragment stage.
 * @return Populated ShaderPair on success, or std::nullopt if either stage fails to compile.
 */
[[nodiscard]] std::optional<ShaderPair> compile_builtin_pair(
    const char* const vs_source,
    const std::size_t vs_length,
    const std::uint32_t vs_uniform_buffers,
    const char* const ps_source,
    const std::size_t ps_length,
    const std::uint32_t ps_uniform_buffers) noexcept {
    // Compile the vertex stage first and abort immediately if compilation fails.
    auto maybe_vertex{compile_hlsl_to_dxbc(
        vs_source,
        vs_length,
        kDefaultEntryPoint,
        ShaderStage::Vertex,
        vs_uniform_buffers)};
    if (!maybe_vertex.has_value()) {
        return std::nullopt;
    }

    // Compile the paired fragment stage and abort if compilation fails.
    auto maybe_fragment{compile_hlsl_to_dxbc(
        ps_source,
        ps_length,
        kDefaultEntryPoint,
        ShaderStage::Fragment,
        ps_uniform_buffers)};
    if (!maybe_fragment.has_value()) {
        return std::nullopt;
    }

    // Package both compiled stages into a single ShaderPair value.
    return ShaderPair{std::move(*maybe_vertex), std::move(*maybe_fragment)};
}

}  // namespace

/**
 * @brief Compiles an HLSL Shader Model 5.1 source string to DXBC bytecode via d3dcompiler_47.
 *
 * @param source Non-null pointer to UTF-8/ASCII HLSL source code.
 * @param source_length Length of source in bytes (must be > 0).
 * @param entry_point Non-null, non-empty HLSL entry function name (e.g., "main").
 * @param stage Target graphics pipeline stage (Vertex or Fragment).
 * @param num_uniform_buffers Number of uniform buffers expected by SDL_CreateGPUShader.
 * @return Populated CompiledShader carrying DXBC bytecode on success, or std::nullopt on error.
 */
std::optional<CompiledShader> compile_hlsl_to_dxbc(
    const char* const source,
    const std::size_t source_length,
    const char* const entry_point,
    const ShaderStage stage,
    const std::uint32_t num_uniform_buffers) noexcept {
    // Reject null/empty HLSL source or null/empty entry point before invoking D3DCompile.
    if ((source == nullptr) || (source_length == 0U) ||
        (entry_point == nullptr) || (entry_point[0] == '\0')) {
        return std::nullopt;
    }

#ifdef _WIN32
    ComBlobGuard bytecode_blob{};
    ComBlobGuard error_blob{};

    // Enforce strict HLSL syntax and column-major matrix packing matching game_core::Mat4f.
    const UINT compile_flags{
        static_cast<UINT>(D3DCOMPILE_ENABLE_STRICTNESS) |
        static_cast<UINT>(D3DCOMPILE_PACK_MATRIX_COLUMN_MAJOR)};
    // 0U effect flags because standalone graphics shaders do not use legacy FX effect profiles.
    constexpr UINT kEffectFlags{0U};

    // Invoke Windows d3dcompiler_47 to compile SM 5.1 HLSL into SDL_GPU-compatible DXBC bytecode.
    const HRESULT hr{D3DCompile(
        source,
        static_cast<SIZE_T>(source_length),
        nullptr,
        nullptr,
        nullptr,
        entry_point,
        dxbc_target_profile(stage),
        compile_flags,
        kEffectFlags,
        &bytecode_blob.ptr,
        &error_blob.ptr)};

    // Log compiler error/warning diagnostics whenever D3DCompile fails or produces no bytecode.
    if (FAILED(hr) || (bytecode_blob.ptr == nullptr) ||
        (bytecode_blob.ptr->GetBufferPointer() == nullptr) ||
        (bytecode_blob.ptr->GetBufferSize() == 0U)) {
        // Print the compiler's diagnostic text if an error message blob was returned.
        if ((error_blob.ptr != nullptr) && (error_blob.ptr->GetBufferPointer() != nullptr)) {
            std::fprintf(
                stderr,
                "D3DCompile (%s) failed: %.*s\n",
                dxbc_target_profile(stage),
                static_cast<int>(error_blob.ptr->GetBufferSize()),
                static_cast<const char*>(error_blob.ptr->GetBufferPointer()));
        } else {
            std::fprintf(
                stderr,
                "D3DCompile (%s) failed with HRESULT 0x%08lx\n",
                dxbc_target_profile(stage),
                static_cast<unsigned long>(hr));
        }
        return std::nullopt;
    }

    // Copy the COM blob bytes into an owning std::vector safely inside a noexcept boundary.
    try {
        const auto* const raw_bytes{
            static_cast<const std::uint8_t*>(bytecode_blob.ptr->GetBufferPointer())};
        const std::size_t byte_count{static_cast<std::size_t>(bytecode_blob.ptr->GetBufferSize())};

        CompiledShader result{};
        result.bytecode.assign(raw_bytes, raw_bytes + byte_count);
        result.format = SDL_GPU_SHADERFORMAT_DXBC;
        result.entry_point = entry_point;
        result.num_uniform_buffers = num_uniform_buffers;
        return result;
    } catch (...) {
        std::fprintf(stderr, "Failed to allocate memory for compiled DXBC shader bytecode\n");
        return std::nullopt;
    }
#else
    (void)stage;
    (void)num_uniform_buffers;
    std::fprintf(stderr, "HLSL-to-DXBC compilation via d3dcompiler_47 requires Windows\n");
    return std::nullopt;
#endif
}

/**
 * @brief Compiles the built-in directional + hemisphere lit graybox mesh shader pair.
 *
 * @return Compiled vertex and fragment DXBC ShaderPair on success, or std::nullopt on error.
 */
std::optional<ShaderPair> compile_graybox_lit_shaders() noexcept {
    // Subtract 1U from sizeof to exclude the trailing C-string null terminator byte.
    return compile_builtin_pair(
        kGrayboxLitVertexHlsl,
        sizeof(kGrayboxLitVertexHlsl) - 1U,
        kGrayboxLitVertexUniformBuffers,
        kGrayboxLitFragmentHlsl,
        sizeof(kGrayboxLitFragmentHlsl) - 1U,
        kGrayboxLitFragmentUniformBuffers);
}

/**
 * @brief Compiles the built-in unlit 3D debug-line and ground-grid shader pair.
 *
 * @return Compiled vertex and fragment DXBC ShaderPair on success, or std::nullopt on error.
 */
std::optional<ShaderPair> compile_debug_line_shaders() noexcept {
    // Subtract 1U from sizeof to exclude the trailing C-string null terminator byte.
    return compile_builtin_pair(
        kDebugLineVertexHlsl,
        sizeof(kDebugLineVertexHlsl) - 1U,
        kDebugLineVertexUniformBuffers,
        kDebugLineFragmentHlsl,
        sizeof(kDebugLineFragmentHlsl) - 1U,
        kDebugLineFragmentUniformBuffers);
}

}  // namespace platform_sdl3
