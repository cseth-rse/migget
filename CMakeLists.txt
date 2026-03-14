cmake_minimum_required(VERSION 3.16)
project(migget VERSION 1.0.0 LANGUAGES CXX)

# ── C++ standard ──────────────────────────────────────────────────────────────
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── Compiler warnings (Ultra-Strict Safety Guide §1.2) ───────────────────────
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(
        -Wall -Wextra -Wpedantic -Werror
        -Wconversion -Wsign-conversion -Wshadow -Wcast-align
        -Wformat=2 -Wnull-dereference -Wdouble-promotion
        -Wwrite-strings -Wcast-qual
        -Wzero-as-null-pointer-constant
        -Wnon-virtual-dtor -Woverloaded-virtual
        -Wold-style-cast -Wswitch-enum -Wswitch-default
    )
elseif(MSVC)
    add_compile_options(/W4 /WX)
endif()

# ── Header-only interface library ────────────────────────────────────────────
add_library(migget INTERFACE)
target_include_directories(migget INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(migget INTERFACE cxx_std_17)

# ── Tests ─────────────────────────────────────────────────────────────────────
option(MIGGET_BUILD_TESTS   "Build test suite"      ON)
option(MIGGET_BUILD_EXAMPLES "Build examples"       ON)
option(MIGGET_SANITIZERS    "Enable sanitizers"     OFF)

if(MIGGET_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-fsanitize=address,undefined)
    add_link_options(-fsanitize=address,undefined)
endif()

if(MIGGET_BUILD_TESTS)
    enable_testing()
    add_executable(test_migget tests/test_migget.cpp)
    target_link_libraries(test_migget PRIVATE migget)
    add_test(NAME migget_tests COMMAND test_migget)
endif()

if(MIGGET_BUILD_EXAMPLES)
    add_executable(example examples/example.cpp)
    target_link_libraries(example PRIVATE migget)
endif()

# ── Install rules ─────────────────────────────────────────────────────────────
include(GNUInstallDirs)
install(TARGETS migget EXPORT miggetTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT miggetTargets
    FILE miggetConfig.cmake
    NAMESPACE migget::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/migget
)
