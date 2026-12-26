#include "shader_loader.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

// Every valid Direct3D DXBC container begins with the 4-byte ASCII magic header "DXBC".
constexpr std::size_t kDxbcMagicLength{4U};

/**
 * @brief Evaluates a test assertion and prints a diagnostic message to stderr when false.
 *
 * @param condition Assertion result to check.
 * @param message Human-readable label describing the check.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Report the failing assertion immediately so CTest output identifies the broken check.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies that a CompiledShader holds non-empty DXBC bytecode with the "DXBC" magic header.
 *
 * @param shader Compiled shader result to inspect.
 * @param expected_uniform_buffers Expected SDL_GPU uniform buffer count metadata.
 * @return true if bytecode, format, entry point, and uniform count match expectations.
 */
[[nodiscard]] bool is_valid_dxbc_shader(
    const platform_sdl3::CompiledShader& shader,
    const std::uint32_t expected_uniform_buffers) noexcept {
    // Require non-empty bytecode at least as large as the 4-byte DXBC container header.
    if (shader.bytecode.size() < kDxbcMagicLength) {
        return false;
    }

    // Verify the container starts with the standard ASCII "DXBC" four-CC signature.
    const bool has_dxbc_magic{
        (shader.bytecode[0U] == static_cast<std::uint8_t>('D')) &&
        (shader.bytecode[1U] == static_cast<std::uint8_t>('X')) &&
        (shader.bytecode[2U] == static_cast<std::uint8_t>('B')) &&
        (shader.bytecode[3U] == static_cast<std::uint8_t>('C'))};

    // Verify format, entry point string, and uniform buffer binding metadata match contract.
    const bool has_valid_metadata{
        (shader.format == SDL_GPU_SHADERFORMAT_DXBC) &&
        (shader.entry_point != nullptr) &&
        (std::strcmp(shader.entry_point, "main") == 0) &&
        (shader.num_uniform_buffers == expected_uniform_buffers)};

    return has_dxbc_magic && has_valid_metadata;
}

/**
 * @brief Verifies that compile_graybox_lit_shaders() produces valid DXBC vertex and fragment code.
 *
 * @return true if both stages compile cleanly with expected DXBC headers and metadata.
 */
[[nodiscard]] bool test_graybox_lit_shaders() noexcept {
    bool ok{true};

    // Compile the built-in directional + hemisphere lit graybox shader pair.
    const auto maybe_pair{platform_sdl3::compile_graybox_lit_shaders()};
    ok = check(maybe_pair.has_value(), "compile_graybox_lit_shaders succeeds") && ok;
    // Validate both compiled stages when compilation succeeded.
    if (maybe_pair.has_value()) {
        // Graybox lit vertex and fragment shaders each declare 1 uniform buffer (space1 / space3).
        constexpr std::uint32_t kExpectedLitUniformBuffers{1U};
        ok = check(
                 is_valid_dxbc_shader(maybe_pair->vertex, kExpectedLitUniformBuffers),
                 "graybox lit vertex shader has valid DXBC magic and 1 uniform buffer") &&
             ok;
        ok = check(
                 is_valid_dxbc_shader(maybe_pair->fragment, kExpectedLitUniformBuffers),
                 "graybox lit fragment shader has valid DXBC magic and 1 uniform buffer") &&
             ok;
    }

    return ok;
}

/**
 * @brief Verifies that compile_debug_line_shaders() produces valid DXBC vertex and fragment code.
 *
 * @return true if both stages compile cleanly with expected DXBC headers and uniform counts.
 */
[[nodiscard]] bool test_debug_line_shaders() noexcept {
    bool ok{true};

    // Compile the built-in unlit 3D debug-line and grid shader pair.
    const auto maybe_pair{platform_sdl3::compile_debug_line_shaders()};
    ok = check(maybe_pair.has_value(), "compile_debug_line_shaders succeeds") && ok;
    // Validate vertex (1 uniform buffer) and fragment (0 uniform buffers) DXBC outputs.
    if (maybe_pair.has_value()) {
        // Debug line vertex stage uses 1 uniform buffer (view_proj); fragment stage uses 0.
        constexpr std::uint32_t kExpectedLineVertexUniforms{1U};
        constexpr std::uint32_t kExpectedLineFragmentUniforms{0U};
        ok = check(
                 is_valid_dxbc_shader(maybe_pair->vertex, kExpectedLineVertexUniforms),
                 "debug line vertex shader has valid DXBC magic and 1 uniform buffer") &&
             ok;
        ok = check(
                 is_valid_dxbc_shader(maybe_pair->fragment, kExpectedLineFragmentUniforms),
                 "debug line fragment shader has valid DXBC magic and 0 uniform buffers") &&
             ok;
    }

    return ok;
}

/**
 * @brief Verifies compile_hlsl_to_dxbc() rejects invalid arguments and broken HLSL cleanly.
 *
 * @return true if every negative input returns std::nullopt without crashing.
 */
[[nodiscard]] bool test_invalid_inputs() noexcept {
    bool ok{true};

    // Minimal valid HLSL snippet used to verify non-source argument guards independently.
    constexpr const char kMinimalValidPs[]{
        "float4 main() : SV_Target0 { return float4(1.0, 1.0, 1.0, 1.0); }\n"};
    const std::size_t valid_len{sizeof(kMinimalValidPs) - 1U};

    // Syntactically broken HLSL source that must fail D3DCompile cleanly.
    constexpr const char kBrokenHlsl[]{
        "float4 main() : SV_Target0 { return undeclared_symbol + ; }\n"};
    const std::size_t broken_len{sizeof(kBrokenHlsl) - 1U};

    // Reject null source pointer, zero length, null entry point, empty entry point, and bad HLSL.
    ok = check(
             !platform_sdl3::compile_hlsl_to_dxbc(
                  nullptr,
                  valid_len,
                  "main",
                  platform_sdl3::ShaderStage::Fragment,
                  0U)
                  .has_value(),
             "compile_hlsl_to_dxbc rejects null source") &&
         ok;
    ok = check(
             !platform_sdl3::compile_hlsl_to_dxbc(
                  kMinimalValidPs,
                  0U,
                  "main",
                  platform_sdl3::ShaderStage::Fragment,
                  0U)
                  .has_value(),
             "compile_hlsl_to_dxbc rejects zero source length") &&
         ok;
    ok = check(
             !platform_sdl3::compile_hlsl_to_dxbc(
                  kMinimalValidPs,
                  valid_len,
                  nullptr,
                  platform_sdl3::ShaderStage::Fragment,
                  0U)
                  .has_value(),
             "compile_hlsl_to_dxbc rejects null entry point") &&
         ok;
    ok = check(
             !platform_sdl3::compile_hlsl_to_dxbc(
                  kMinimalValidPs,
                  valid_len,
                  "",
                  platform_sdl3::ShaderStage::Fragment,
                  0U)
                  .has_value(),
             "compile_hlsl_to_dxbc rejects empty entry point") &&
         ok;
    ok = check(
             !platform_sdl3::compile_hlsl_to_dxbc(
                  kBrokenHlsl,
                  broken_len,
                  "main",
                  platform_sdl3::ShaderStage::Fragment,
                  0U)
                  .has_value(),
             "compile_hlsl_to_dxbc rejects syntactically invalid HLSL") &&
         ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_shader_loader headless CTest suite.
 *
 * @return 0 if all shader compilation and error-handling tests succeed; 1 otherwise.
 */
int main() {
    // Execute all test groups without short-circuiting so every failure prints clearly.
    bool all_ok{true};
    all_ok = test_graybox_lit_shaders() && all_ok;
    all_ok = test_debug_line_shaders() && all_ok;
    all_ok = test_invalid_inputs() && all_ok;
    return all_ok ? 0 : 1;
}
