cmake_minimum_required(VERSION 3.20)
project(extra_characters_mod LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party")

add_library(minhook STATIC
    "${THIRD_PARTY_DIR}/minhook/src/buffer.c"
    "${THIRD_PARTY_DIR}/minhook/src/hook.c"
    "${THIRD_PARTY_DIR}/minhook/src/trampoline.c"
    "${THIRD_PARTY_DIR}/minhook/src/hde/hde64.c"
)
target_include_directories(minhook PUBLIC "${THIRD_PARTY_DIR}/minhook/include")
set_source_files_properties(
    "${THIRD_PARTY_DIR}/minhook/src/buffer.c"
    "${THIRD_PARTY_DIR}/minhook/src/hook.c"
    "${THIRD_PARTY_DIR}/minhook/src/trampoline.c"
    "${THIRD_PARTY_DIR}/minhook/src/hde/hde64.c"
    PROPERTIES LANGUAGE C
)

add_library(extra-characters MODULE
    src/plugin.cpp
    src/character_format.cpp
    src/character_manager.cpp
    src/wheel_hooks.cpp
    src/native_page.cpp
    src/portrait.cpp
)
target_include_directories(extra-characters PRIVATE
    src
    "${THIRD_PARTY_DIR}/vise/include"
    "${THIRD_PARTY_DIR}/minhook/include"
)
target_compile_definitions(extra-characters PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(extra-characters PRIVATE minhook xinput user32 gdi32)
set_target_properties(extra-characters PROPERTIES
    PREFIX ""
    SUFFIX ".asi"
    MSVC_RUNTIME_LIBRARY "MultiThreaded"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/out"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/out"
)
set_target_properties(minhook PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")

add_executable(extra_characters_test
    tests/extra_characters_test.cpp
    src/character_format.cpp
)
target_include_directories(extra_characters_test PRIVATE src)
