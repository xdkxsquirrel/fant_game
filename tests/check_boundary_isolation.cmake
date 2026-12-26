# Cross-platform architectural guardrail verifying src/game_core/ isolation.
# Invoked via: cmake -DPROJECT_ROOT=<source_dir> -P tests/check_boundary_isolation.cmake

if(NOT DEFINED PROJECT_ROOT OR "${PROJECT_ROOT}" STREQUAL "")
    message(FATAL_ERROR "PROJECT_ROOT must be provided via -DPROJECT_ROOT=<path>")
endif()

set(GAME_CORE_DIR "${PROJECT_ROOT}/src/game_core")
if(NOT EXISTS "${GAME_CORE_DIR}")
    message(FATAL_ERROR "Expected game_core directory does not exist: ${GAME_CORE_DIR}")
endif()

file(GLOB_RECURSE GAME_CORE_FILES
    "${GAME_CORE_DIR}/*.hpp"
    "${GAME_CORE_DIR}/*.cpp"
)

list(LENGTH GAME_CORE_FILES GAME_CORE_FILE_COUNT)
if(GAME_CORE_FILE_COUNT EQUAL 0)
    message(FATAL_ERROR "No .hpp or .cpp files found under ${GAME_CORE_DIR}")
endif()

set(VIOLATIONS "")

foreach(FILE_PATH IN LISTS GAME_CORE_FILES)
    file(READ "${FILE_PATH}" FILE_CONTENT)
    string(TOLOWER "${FILE_CONTENT}" FILE_CONTENT_LOWER)

    # Forbid any SDL header inclusion inside src/game_core/
    if(FILE_CONTENT MATCHES "#include[ \t]*[<\"]SDL")
        list(APPEND VIOLATIONS "${FILE_PATH}: forbidden SDL #include detected")
    endif()

    # Forbid Windows and Direct3D OS/graphics headers inside src/game_core/
    if(FILE_CONTENT_LOWER MATCHES "#include[ \t]*[<\"]d3dcompiler\\.h[>\"]")
        list(APPEND VIOLATIONS "${FILE_PATH}: forbidden d3dcompiler.h #include detected")
    endif()

    if(FILE_CONTENT_LOWER MATCHES "#include[ \t]*[<\"]d3d12\\.h[>\"]")
        list(APPEND VIOLATIONS "${FILE_PATH}: forbidden d3d12.h #include detected")
    endif()

    if(FILE_CONTENT_LOWER MATCHES "#include[ \t]*[<\"]windows\\.h[>\"]")
        list(APPEND VIOLATIONS "${FILE_PATH}: forbidden windows.h #include detected")
    endif()

    # Forbid dynamic standard containers inside src/game_core/
    if(FILE_CONTENT MATCHES "std::vector([^A-Za-z0-9_]|$)")
        list(APPEND VIOLATIONS "${FILE_PATH}: forbidden std::vector usage detected")
    endif()

    if(FILE_CONTENT MATCHES "std::string([^A-Za-z0-9_]|$)")
        list(APPEND VIOLATIONS "${FILE_PATH}: forbidden std::string usage detected")
    endif()

    if(FILE_CONTENT MATCHES "std::map([^A-Za-z0-9_]|$)")
        list(APPEND VIOLATIONS "${FILE_PATH}: forbidden std::map usage detected")
    endif()
endforeach()

if(VIOLATIONS)
    string(JOIN "\n  - " VIOLATION_SUMMARY ${VIOLATIONS})
    message(FATAL_ERROR "Boundary isolation check failed:\n  - ${VIOLATION_SUMMARY}")
endif()

message(STATUS "Boundary isolation check passed (${GAME_CORE_FILE_COUNT} files verified in ${GAME_CORE_DIR}).")
