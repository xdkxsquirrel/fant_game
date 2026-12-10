add_library(game_core STATIC
    src/game_core/simulation.cpp
)

target_include_directories(game_core PUBLIC src/game_core)
target_compile_features(game_core PUBLIC cxx_std_17)

# Enforce deterministic, MISRA-style constraints on game_core only
target_compile_options(game_core PRIVATE
    -fno-exceptions
    -fno-rtti
    -Wall -Wextra -Wpedantic -Werror
    -Wconversion -Wsign-conversion -Wdouble-promotion
    -Wshadow -Wold-style-cast -Wnull-dereference
    -Wformat=2 -Wundef -Wswitch-enum
)

# SDL3 lives strictly in the platform executable
find_package(SDL3 REQUIRED)
add_executable(game_client src/platform_sdl3/main.cpp)
target_link_libraries(game_client PRIVATE game_core SDL3::SDL3)