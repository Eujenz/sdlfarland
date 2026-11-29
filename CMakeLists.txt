cmake_minimum_required(VERSION 3.16)
project(farland C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(SDL2_TTF REQUIRED IMPORTED_TARGET SDL2_ttf)

add_executable(farland
    src/main.c
    src/res.c
    src/video.c
    src/map.c
    src/apd.c
    src/stage.c
    src/field.c
    src/script.c
    src/game.c
    src/exe.c
    src/tables.c
    src/rules.c
    src/battle.c
    src/save.c
    src/fs2.c
    src/ui.c
    src/scenes.c
    src/credits.c
    src/config.c
    src/options.c
    src/ai.c
    src/audio.c
    src/text.c
)
target_include_directories(farland PRIVATE src)
target_link_libraries(farland PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF)
if(WIN32)
    target_link_libraries(farland PRIVATE winmm)
endif()

if(MSVC)
    target_compile_options(farland PRIVATE /W4)
else()
    target_compile_options(farland PRIVATE -Wall -Wextra)
endif()
