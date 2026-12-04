cmake_minimum_required(VERSION 3.15)
project(ReflectionArena LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Reflection Arena currently uses the Windows WGL platform layer.")
endif()

add_executable(ReflectionArena
    src/main.cpp
    src/platform.cpp
    src/renderer.cpp
    src/game.cpp
)
target_compile_features(ReflectionArena PRIVATE cxx_std_17)
set_target_properties(ReflectionArena PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(ReflectionArena PRIVATE opengl32 gdi32 user32)

if(MSVC)
    target_compile_options(ReflectionArena PRIVATE /W4 /utf-8)
    set_target_properties(ReflectionArena PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
elseif(MINGW)
    target_compile_options(ReflectionArena PRIVATE -Wall -Wextra)
    target_link_options(ReflectionArena PRIVATE -static)
endif()
