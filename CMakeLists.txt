cmake_minimum_required(VERSION 3.24)
project(fant_game VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(CTest)

# Enforce deterministic, MISRA-style C++17 constraints on game_core only
add_library(game_core_strict_options INTERFACE)
target_compile_features(game_core_strict_options INTERFACE cxx_std_17)
target_compile_options(game_core_strict_options INTERFACE
    -fno-exceptions
    -fno-rtti
    -Wall
    -Wextra
    -Wpedantic
    -Werror
    -Wconversion
    -Wsign-conversion
    -Wdouble-promotion
    -Wshadow
    -Wold-style-cast
    -Wnull-dereference
    -Wformat=2
    -Wundef
    -Wswitch-enum
)

# Resolve SDL3 from system install first; fall back to pinned FetchContent release
find_package(SDL3 CONFIG QUIET)
if(NOT SDL3_FOUND)
    include(FetchContent)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
        SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-3.4.22
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(SDL3)
endif()

if(NOT TARGET SDL3::SDL3)
    message(FATAL_ERROR "SDL3::SDL3 target was not resolved.")
endif()

function(fant_copy_runtime_dlls target_name)
    if(WIN32)
        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND "$<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:${target_name}>>,${CMAKE_COMMAND};-E;copy_if_different;$<TARGET_RUNTIME_DLLS:${target_name}>;$<TARGET_FILE_DIR:${target_name}>,${CMAKE_COMMAND};-E;true>"
            COMMAND_EXPAND_LISTS
        )
    endif()
endfunction()

add_library(game_core STATIC
    src/game_core/types.cpp
    src/game_core/math_3d.cpp
    src/game_core/input_frame.cpp
    src/game_core/render_command.cpp
    src/game_core/render_scene_3d.cpp
    src/game_core/arena_physics_3d.cpp
    src/game_core/orbit_camera_3d.cpp
    src/game_core/simulation.cpp
    src/game_core/simulation_3d.cpp
)
target_include_directories(game_core PUBLIC src/game_core)
target_link_libraries(game_core PRIVATE game_core_strict_options)

add_library(platform_sdl3 STATIC
    src/platform_sdl3/sdl_context.cpp
    src/platform_sdl3/gpu_context.cpp
    src/platform_sdl3/frame_clock.cpp
    src/platform_sdl3/input_mapper.cpp
    src/platform_sdl3/renderer.cpp
    src/platform_sdl3/shader_loader.cpp
    src/platform_sdl3/graybox_meshes.cpp
    src/platform_sdl3/renderer_3d.cpp
)
target_include_directories(platform_sdl3 PUBLIC src/platform_sdl3)
target_compile_features(platform_sdl3 PUBLIC cxx_std_17)
target_compile_options(platform_sdl3 PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_link_libraries(platform_sdl3 PUBLIC game_core SDL3::SDL3)
if(WIN32)
    target_link_libraries(platform_sdl3 PRIVATE d3dcompiler_47)
endif()

add_executable(game_client
    src/platform_sdl3/main.cpp
)
target_compile_options(game_client PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_link_libraries(game_client PRIVATE game_core platform_sdl3 SDL3::SDL3)
fant_copy_runtime_dlls(game_client)

if(BUILD_TESTING)
    add_test(
        NAME bootstrap_state_files
        COMMAND ${CMAKE_COMMAND} -E cat ${CMAKE_SOURCE_DIR}/PROGRESS.md
    )

    add_executable(test_core_types tests/test_core_types.cpp)
    target_link_libraries(test_core_types PRIVATE game_core game_core_strict_options)
    add_test(NAME test_core_types COMMAND test_core_types)

    add_executable(test_math_3d tests/test_math_3d.cpp)
    target_link_libraries(test_math_3d PRIVATE game_core game_core_strict_options)
    add_test(NAME test_math_3d COMMAND test_math_3d)

    add_executable(test_input_frame tests/test_input_frame.cpp)
    target_link_libraries(test_input_frame PRIVATE game_core game_core_strict_options)
    add_test(NAME test_input_frame COMMAND test_input_frame)

    add_executable(test_render_command_buffer tests/test_render_command_buffer.cpp)
    target_link_libraries(test_render_command_buffer PRIVATE game_core game_core_strict_options)
    add_test(NAME test_render_command_buffer COMMAND test_render_command_buffer)

    add_executable(test_render_scene_3d tests/test_render_scene_3d.cpp)
    target_link_libraries(test_render_scene_3d PRIVATE game_core game_core_strict_options)
    add_test(NAME test_render_scene_3d COMMAND test_render_scene_3d)

    add_executable(test_arena_physics_3d tests/test_arena_physics_3d.cpp)
    target_link_libraries(test_arena_physics_3d PRIVATE game_core game_core_strict_options)
    add_test(NAME test_arena_physics_3d COMMAND test_arena_physics_3d)

    add_executable(test_orbit_camera_3d tests/test_orbit_camera_3d.cpp)
    target_link_libraries(test_orbit_camera_3d PRIVATE game_core game_core_strict_options)
    add_test(NAME test_orbit_camera_3d COMMAND test_orbit_camera_3d)

    add_executable(test_simulation tests/test_simulation.cpp)
    target_link_libraries(test_simulation PRIVATE game_core game_core_strict_options)
    add_test(NAME test_simulation COMMAND test_simulation)

    add_executable(test_simulation_3d tests/test_simulation_3d.cpp)
    target_link_libraries(test_simulation_3d PRIVATE game_core game_core_strict_options)
    add_test(NAME test_simulation_3d COMMAND test_simulation_3d)

    add_executable(test_sdl_context tests/test_sdl_context.cpp)
    target_compile_options(test_sdl_context PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(test_sdl_context PRIVATE platform_sdl3)
    fant_copy_runtime_dlls(test_sdl_context)
    add_test(NAME test_sdl_context COMMAND test_sdl_context)
    set_tests_properties(test_sdl_context PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

    add_executable(test_gpu_context tests/test_gpu_context.cpp)
    target_compile_options(test_gpu_context PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(test_gpu_context PRIVATE platform_sdl3)
    fant_copy_runtime_dlls(test_gpu_context)
    add_test(NAME test_gpu_context COMMAND test_gpu_context)
    set_tests_properties(test_gpu_context PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

    add_executable(test_frame_clock tests/test_frame_clock.cpp)
    target_compile_options(test_frame_clock PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(test_frame_clock PRIVATE platform_sdl3 game_core)
    fant_copy_runtime_dlls(test_frame_clock)
    add_test(NAME test_frame_clock COMMAND test_frame_clock)

    add_executable(test_input_mapper tests/test_input_mapper.cpp)
    target_compile_options(test_input_mapper PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(test_input_mapper PRIVATE platform_sdl3)
    fant_copy_runtime_dlls(test_input_mapper)
    add_test(NAME test_input_mapper COMMAND test_input_mapper)
    set_tests_properties(test_input_mapper PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

    add_executable(test_sdl_renderer tests/test_sdl_renderer.cpp)
    target_compile_options(test_sdl_renderer PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(test_sdl_renderer PRIVATE platform_sdl3)
    fant_copy_runtime_dlls(test_sdl_renderer)
    add_test(NAME test_sdl_renderer COMMAND test_sdl_renderer)
    set_tests_properties(test_sdl_renderer PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

    add_executable(test_shader_loader tests/test_shader_loader.cpp)
    target_compile_options(test_shader_loader PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(test_shader_loader PRIVATE platform_sdl3)
    fant_copy_runtime_dlls(test_shader_loader)
    add_test(NAME test_shader_loader COMMAND test_shader_loader)

    add_executable(test_graybox_meshes tests/test_graybox_meshes.cpp)
    target_compile_options(test_graybox_meshes PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(test_graybox_meshes PRIVATE platform_sdl3)
    fant_copy_runtime_dlls(test_graybox_meshes)
    add_test(NAME test_graybox_meshes COMMAND test_graybox_meshes)

    add_executable(test_renderer_3d tests/test_renderer_3d.cpp)
    target_compile_options(test_renderer_3d PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(test_renderer_3d PRIVATE platform_sdl3)
    fant_copy_runtime_dlls(test_renderer_3d)
    add_test(NAME test_renderer_3d COMMAND test_renderer_3d)
    set_tests_properties(test_renderer_3d PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

    add_test(
        NAME game_client_headless_smoke
        COMMAND $<TARGET_FILE:game_client> --max-frames 5
    )
    set_tests_properties(game_client_headless_smoke PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")

    add_test(
        NAME game_client_invalid_args
        COMMAND $<TARGET_FILE:game_client> --max-frames invalid
    )
    set_tests_properties(game_client_invalid_args PROPERTIES WILL_FAIL TRUE)

    add_test(
        NAME game_core_boundary_isolation
        COMMAND ${CMAKE_COMMAND} -DPROJECT_ROOT=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/tests/check_boundary_isolation.cmake
    )
endif()
