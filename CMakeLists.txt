cmake_minimum_required(VERSION 3.20)

project(CCCompanion
    VERSION 0.1.0
    DESCRIPTION "Logger and award companion for the 3905 Century Club nets"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 REQUIRED COMPONENTS Core Widgets Network Sql Test)
qt_standard_project_setup()

# One predictable place for executables on every platform.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Before any add_subdirectory(), so tests in every directory register with ctest.
enable_testing()

# A clone without --recursive, and GitHub's "Source code" archives, leave the
# submodule directory empty.
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/libs/nf0t-core/CMakeLists.txt")
    message(FATAL_ERROR
        "libs/nf0t-core is empty. In a git clone, run:\n"
        "  git submodule update --init\n"
        "GitHub's source archives do not include it; use git clone --recursive.")
endif()
# nf0t-core's own CI runs its tests on the same platforms for every tag.
option(NF0T_CORE_BUILD_TESTS "Build the nf0t-core unit tests" OFF)
add_subdirectory(libs/nf0t-core)
add_subdirectory(src)
add_subdirectory(tests)
