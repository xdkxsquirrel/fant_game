#ifndef FANT_GAME_PLATFORM_SDL3_SHADER_LOADER_HPP
#define FANT_GAME_PLATFORM_SDL3_SHADER_LOADER_HPP

#include <SDL3/SDL.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace platform_sdl3 {

/**
 * @brief Pipeline stage selector for compiling SDL_GPU graphics shaders.
 *
 * Backed by std::uint8_t for compact, explicit fixed-width representation.
 */
enum class ShaderStage : std::uint8_t {
    Vertex = 0U,   ///< Vertex processing stage (HLSL target vs_5_1).
    Fragment = 1U  ///< Pixel/fragment processing stage (HLSL target ps_5_1).
};

/**
 * @brief Compiled GPU shader bytecode and SDL_GPU binding metadata.
 *
 * Abstracts shader bytecode format behind SDL_GPUShaderFormat so future SPIR-V or
 * DXIL pipelines can plug into Renderer3D without altering game_core.
 */
struct CompiledShader {
    std::vector<std::uint8_t> bytecode{};                  ///< Compiled shader binary bytes.
    SDL_GPUShaderFormat format{SDL_GPU_SHADERFORMAT_DXBC}; ///< Bytecode format for SDL_GPU.
    const char* entry_point{"main"};                       ///< Null-terminated HLSL entry symbol.
    std::uint32_t num_uniform_buffers{0U};                 ///< Uniform buffer slots declared.
};

/**
 * @brief Matched vertex and fragment shader pair ready for SDL_GPU graphics pipeline creation.
 */
struct ShaderPair {
    CompiledShader vertex{};    ///< Compiled vertex stage shader.
    CompiledShader fragment{};  ///< Compiled fragment stage shader.
};

/**
 * @brief Compiles an HLSL Shader Model 5.1 source string to DXBC bytecode via d3dcompiler_47.
 *
 * Targets "vs_5_1" for Vertex stages and "ps_5_1" for Fragment stages, logging any compiler
 * diagnostics to stderr and releasing all COM blobs cleanly across success and error paths.
 *
 * @param source Non-null pointer to UTF-8/ASCII HLSL source code.
 * @param source_length Length of source in bytes (must be > 0).
 * @param entry_point Non-null, non-empty HLSL entry function name (e.g., "main").
 * @param stage Target graphics pipeline stage (Vertex or Fragment).
 * @param num_uniform_buffers Number of uniform buffers expected by SDL_CreateGPUShader.
 * @return Populated CompiledShader carrying DXBC bytecode on success, or std::nullopt on error.
 */
[[nodiscard]] std::optional<CompiledShader> compile_hlsl_to_dxbc(
    const char* source,
    std::size_t source_length,
    const char* entry_point,
    ShaderStage stage,
    std::uint32_t num_uniform_buffers) noexcept;

/**
 * @brief Compiles the built-in directional + hemisphere lit graybox mesh shader pair.
 *
 * Vertex layout uses TEXCOORD0 (float3 position) and TEXCOORD1 (float3 normal), with vertex
 * uniform buffer at register(b0, space1) and fragment lighting buffer at register(b0, space3).
 *
 * @return Compiled vertex and fragment DXBC ShaderPair on success, or std::nullopt on error.
 */
[[nodiscard]] std::optional<ShaderPair> compile_graybox_lit_shaders() noexcept;

/**
 * @brief Compiles the built-in unlit 3D debug-line and ground-grid shader pair.
 *
 * Vertex layout uses TEXCOORD0 (float3 world position) and TEXCOORD1 (float4 RGBA color),
 * with vertex uniform buffer at register(b0, space1) and zero fragment uniform buffers.
 *
 * @return Compiled vertex and fragment DXBC ShaderPair on success, or std::nullopt on error.
 */
[[nodiscard]] std::optional<ShaderPair> compile_debug_line_shaders() noexcept;

}  // namespace platform_sdl3

#endif  // FANT_GAME_PLATFORM_SDL3_SHADER_LOADER_HPP
