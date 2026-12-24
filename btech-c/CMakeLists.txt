# BattleTech CHI C recreation — portable CMake build (primary: Windows).
#
# Unix developers keep using the Makefile (needs sdl2-config). This file
# exists so the same sources build on Windows without MSYS/MinGW hacks:
#
#   Visual Studio 2022 + vcpkg (recommended):
#     vcpkg install sdl2:x64-windows
#     cmake -B build -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\\scripts\\buildsystems\\vcpkg.cmake
#     cmake --build build --config Release
#
#   MSYS2 MinGW-w64 (alternative):
#     pacman -S mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-SDL2
#     cmake -B build -G "MinGW Makefiles"   # inside the MINGW64 shell
#     cmake --build build
#
#   Manual SDL2 (any generator): download SDL2-devel-VC.zip from
#   https://github.com/libsdl-org/SDL/releases (2.30.x, matches <SDL2/SDL.h>
#   includes used here) and pass -DSDL2_DIR=<dir>/cmake.
#
# If SDL2 is not found the configure step stops with install instructions
# instead of a cryptic compile error (see below).
#
# Tests need no window system: ./build/btech-c --selftest and
# ./build/btech-c --shot 'op=... ...' run headless in a console
# (Windows needs no xvfb equivalent — just run the .exe).
cmake_minimum_required(VERSION 3.21)
project(btech-c LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)   # strict ISO C, like -std=c99 (no GNU extensions)

add_executable(btech-c
    src/main.c
    src/loop.c
    src/render.c
    src/map_window.c
    src/platform.c
    src/assets.c
    src/blit.c
    src/combat.c
    src/battle.c
    src/spawner.c
    src/font.c
    src/scene.c
    src/bld.c
    src/world.c
    src/savegame.c
    src/saveload.c
    src/training.c
    src/anm.c
    src/startup.c
    src/audio.c
    src/world_panel.c
    src/world_overlay.c
    src/world_anim.c
    src/mission.c
    src/story.c
)

if(MSVC)
    # /W4 ≈ -Wall -Wextra. No /WX: MSVC version quirks must not break the build.
    target_compile_options(btech-c PRIVATE /W4)
else()
    target_compile_options(btech-c PRIVATE -Wall -Wextra -O2)
endif()

find_package(SDL2 QUIET)
if(NOT SDL2_FOUND)
    message(FATAL_ERROR
        "SDL2 not found. Install it one of these ways, then re-run cmake:\n"
        "  vcpkg:  vcpkg install sdl2:x64-windows  (pass -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake)\n"
        "  MSYS2:  pacman -S mingw-w64-x86_64-SDL2  (inside the MINGW64 shell)\n"
        "  Manual: -DSDL2_DIR=<SDL2-devel>/cmake  (SDL2 2.30.x devel package)\n"
        "  Linux:  your distro's SDL2 dev package (or keep using the Makefile)")
endif()

# SDL2main first: on Windows <SDL2/SDL.h> renames main() to SDL_main and
# SDL2main.lib provides the real WinMain entry point that calls it.
# (On Unix the rename is compiled out, so this changes nothing there.)
target_link_libraries(btech-c PRIVATE SDL2::SDL2main SDL2::SDL2)

# MSVC deprecates standard C library calls (strcpy/fopen/strtok, C4996).
# The calls in-tree are bounds-checked at each site; the portable spelling
# stays, and the Windows-only deprecation notice is silenced here instead
# of rewriting everything into non-portable fopen_s/strcpy_s.
if(MSVC)
    target_compile_definitions(btech-c PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# On Windows the SDL2 DLL must sit next to the .exe; copy it automatically
# (no-op on other platforms / static builds).
if(WIN32)
    add_custom_command(TARGET btech-c POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:btech-c> $<TARGET_FILE_DIR:btech-c>
        COMMAND_EXPAND_LISTS)
endif()
