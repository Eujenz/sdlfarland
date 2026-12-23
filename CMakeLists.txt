cmake_minimum_required(VERSION 3.16)
project(farland VERSION 1.1.1 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(SDL2_TTF REQUIRED IMPORTED_TARGET SDL2_ttf)

# MIDI backend: "auto" = winmm on Windows, SDL2_mixer elsewhere; or winmm / mixer / none.
set(FARLAND_AUDIO "auto" CACHE STRING "MIDI backend: auto, winmm, mixer, none")
set_property(CACHE FARLAND_AUDIO PROPERTY STRINGS auto winmm mixer none)
if(FARLAND_AUDIO STREQUAL "auto")
    if(WIN32)
        set(_audio winmm)
    else()
        set(_audio mixer)
    endif()
else()
    set(_audio ${FARLAND_AUDIO})
endif()
if(_audio STREQUAL "winmm" AND NOT WIN32)
    message(FATAL_ERROR "FARLAND_AUDIO=winmm requires Windows")
endif()
message(STATUS "Farland MIDI backend: ${_audio}")

# every game source except main.c and the --selftest-input sweep: shared by the game and the tests that draw the real UI (bar_test)
set(FARLAND_CORE_SOURCES
    src/autoplay_shop.c
    src/res.c
    src/video.c
    src/map.c
    src/apd.c
    src/stage.c
    src/field.c
    src/script.c
    src/game.c
    src/exe.c
    src/cursors.c
    src/tables.c
    src/rules.c
    src/battle.c
    src/save.c
    src/fs2.c
    src/fs2_shape.c
    src/ui.c
    src/bui.c
    src/scenes.c
    src/credits.c
    src/config.c
    src/cue.c
    src/u8file.c
    src/options.c
    src/launch.c
    src/ai.c
    src/audio.c
    src/text.c
    src/clock.c
    src/weather.c
    src/trace.c
    src/dlog.c
)
add_executable(farland src/main.c src/selftest_input.c ${FARLAND_CORE_SOURCES})
target_include_directories(farland PRIVATE src ${CMAKE_BINARY_DIR}/generated)
# FARLAND_VERSION (src/version.h) from `git describe`, refreshed at every build; PROJECT_VERSION outside a git checkout
add_custom_target(farland_version
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${CMAKE_BINARY_DIR}/generated/farland_version.h
            -DFALLBACK=${PROJECT_VERSION} -P ${CMAKE_SOURCE_DIR}/cmake/version.cmake
    BYPRODUCTS ${CMAKE_BINARY_DIR}/generated/farland_version.h)
add_dependencies(farland farland_version)
if(WIN32 AND NOT MSVC)
    # version information in the exe (win32/farland.rc.in): author, licence, source URL
    enable_language(RC)
    configure_file(win32/farland.rc.in ${CMAKE_BINARY_DIR}/generated/farland.rc @ONLY)
    target_sources(farland PRIVATE ${CMAKE_BINARY_DIR}/generated/farland.rc)
    set_property(SOURCE ${CMAKE_BINARY_DIR}/generated/farland.rc APPEND PROPERTY OBJECT_DEPENDS
                 ${CMAKE_BINARY_DIR}/generated/farland_version.h)
    target_include_directories(farland PRIVATE ${CMAKE_BINARY_DIR}/generated)
endif()
# virtual clock for the test-only --turbo mode: every source sees SDL_GetTicks() as farland_ticks()
if(MSVC)
    target_compile_options(farland PRIVATE /FIclock.h)
else()
    target_compile_options(farland PRIVATE -include clock.h)
endif()
target_link_libraries(farland PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF)
if(_audio STREQUAL "mixer")
    pkg_check_modules(SDL2_MIXER REQUIRED IMPORTED_TARGET SDL2_mixer)
    target_link_libraries(farland PRIVATE PkgConfig::SDL2_MIXER)
    # Homebrew's SDL2_mixer.pc pulls in fluidsynth -> readline (keg-only), so `pkg-config --libs` can come back empty
    # while the package is still "found": link the library file directly then.
    if(NOT SDL2_MIXER_LINK_LIBRARIES)
        find_library(SDL2_MIXER_FILE SDL2_mixer HINTS "${SDL2_MIXER_PREFIX}/lib")
        if(NOT SDL2_MIXER_FILE)
            message(FATAL_ERROR "SDL2_mixer was found by pkg-config, but its library file was not")
        endif()
        target_link_libraries(farland PRIVATE ${SDL2_MIXER_FILE})
    endif()
    target_compile_definitions(farland PRIVATE FARLAND_USE_MIXER=1)
elseif(_audio STREQUAL "winmm")
    target_link_libraries(farland PRIVATE winmm)
endif()
if(NOT WIN32)
    target_link_libraries(farland PRIVATE m)
endif()

if(MSVC)
    target_compile_options(farland PRIVATE /W4)
else()
    target_compile_options(farland PRIVATE -Wall -Wextra)
endif()

# Game folder / CUE auto-detection test (tools/check_all.sh runs it): ninja -C build config_detect_test
add_executable(config_detect_test EXCLUDE_FROM_ALL tests/config_detect_test.c src/config.c src/cue.c src/u8file.c)
target_include_directories(config_detect_test PRIVATE src)
target_link_libraries(config_detect_test PRIVATE PkgConfig::SDL2)

# Headless tests run by tools/check_all.sh (the source lists live only here): ninja -C build <name>
function(farland_test name)
    add_executable(${name} EXCLUDE_FROM_ALL ${ARGN} src/u8file.c src/dlog.c)
    target_include_directories(${name} PRIVATE src)
    if(NOT MSVC)
        target_compile_options(${name} PRIVATE -include clock.h -Wall)
    endif()
    target_link_libraries(${name} PRIVATE PkgConfig::SDL2)
    if(NOT WIN32)
        target_link_libraries(${name} PRIVATE m)
    endif()
endfunction()
farland_test(rules_test tests/rules_test.c src/rules.c src/tables.c src/res.c src/map.c src/stage.c src/video.c src/clock.c)
farland_test(ai_test tests/ai_test.c src/ai.c src/rules.c src/stage.c src/tables.c src/map.c src/res.c src/video.c src/apd.c
    src/clock.c)
farland_test(desc_fit_test tests/desc_fit_test.c src/text.c tests/scenes_stub.c)
target_link_libraries(desc_fit_test PRIVATE PkgConfig::SDL2_TTF)
farland_test(save_test tests/save_test.c src/save.c src/res.c src/exe.c src/clock.c)
farland_test(glyph_audit tests/glyph_audit.c src/text.c src/credits.c src/script.c src/fs2_shape.c src/tables.c src/res.c src/clock.c tests/scenes_stub.c)
target_link_libraries(glyph_audit PRIVATE PkgConfig::SDL2_TTF)
farland_test(video_map_test tests/video_map_test.c src/video.c src/res.c src/clock.c)
farland_test(wave_loop_test tests/wave_loop_test.c src/audio.c src/cue.c src/res.c src/clock.c)
if(WIN32)
    target_link_libraries(wave_loop_test PRIVATE winmm)
endif()

# Bar / number boundary test (tools/check_all.sh runs it per game): renders the real HUD / roster / EXP bars and the
# "%3d/%3d" fields offscreen and measures them.  Links the whole game minus main.c: ninja -C build bar_test
add_executable(bar_test EXCLUDE_FROM_ALL tests/bar_test.c ${FARLAND_CORE_SOURCES})
target_include_directories(bar_test PRIVATE src ${CMAKE_BINARY_DIR}/generated)
if(MSVC)
    target_compile_options(bar_test PRIVATE /FIclock.h)
else()
    target_compile_options(bar_test PRIVATE -include clock.h -Wall)
endif()
target_link_libraries(bar_test PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF)
if(_audio STREQUAL "mixer")
    target_link_libraries(bar_test PRIVATE PkgConfig::SDL2_MIXER)
    if(NOT SDL2_MIXER_LINK_LIBRARIES AND SDL2_MIXER_FILE)
        target_link_libraries(bar_test PRIVATE ${SDL2_MIXER_FILE})
    endif()
    target_compile_definitions(bar_test PRIVATE FARLAND_USE_MIXER=1)
elseif(_audio STREQUAL "winmm")
    target_link_libraries(bar_test PRIVATE winmm)
endif()
if(NOT WIN32)
    target_link_libraries(bar_test PRIVATE m)
endif()
add_dependencies(bar_test farland_version)

# Story-scene frame dumper (docs/engine/scenes.md): ninja -C build scenesdump
add_executable(scenesdump EXCLUDE_FROM_ALL tests/scenes_demo.c src/scenes.c src/credits.c src/text.c src/res.c src/video.c
    src/apd.c src/audio.c src/cue.c src/u8file.c src/clock.c src/dlog.c tests/scenes_stub.c)
target_include_directories(scenesdump PRIVATE src)
if(NOT MSVC)
    target_compile_options(scenesdump PRIVATE -include clock.h)
endif()
target_link_libraries(scenesdump PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF)
if(NOT WIN32)
    target_link_libraries(scenesdump PRIVATE m)
endif()
if(_audio STREQUAL "winmm")
    target_link_libraries(scenesdump PRIVATE winmm)
endif()

# Map draw order / occlusion invariant (coverage audit G1): map_draw() against an independent sorted painter on every map of both games
add_executable(draworder_test EXCLUDE_FROM_ALL tests/draworder_test.c ${FARLAND_CORE_SOURCES})
target_include_directories(draworder_test PRIVATE src ${CMAKE_BINARY_DIR}/generated)
add_dependencies(draworder_test farland_version)
if(MSVC)
    target_compile_options(draworder_test PRIVATE /FIclock.h)
else()
    target_compile_options(draworder_test PRIVATE -include clock.h -Wall -Wextra)
endif()
target_link_libraries(draworder_test PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF)
if(_audio STREQUAL "mixer")
    target_link_libraries(draworder_test PRIVATE PkgConfig::SDL2_MIXER)
    target_compile_definitions(draworder_test PRIVATE FARLAND_USE_MIXER=1)
elseif(_audio STREQUAL "winmm")
    target_link_libraries(draworder_test PRIVATE winmm)
endif()
if(NOT WIN32)
    target_link_libraries(draworder_test PRIVATE m)
endif()

# UI atom profiles (coverage audit G3): the whole engine except main.c, to draw the HUD, popup, dialogs and screens in-process
add_executable(ui_atom_test EXCLUDE_FROM_ALL tests/ui_atom_test.c ${FARLAND_CORE_SOURCES})
target_include_directories(ui_atom_test PRIVATE src ${CMAKE_BINARY_DIR}/generated)
add_dependencies(ui_atom_test farland_version)
if(MSVC)
    target_compile_options(ui_atom_test PRIVATE /FIclock.h)
else()
    target_compile_options(ui_atom_test PRIVATE -include clock.h -Wall -Wextra)
endif()
target_link_libraries(ui_atom_test PRIVATE PkgConfig::SDL2 PkgConfig::SDL2_TTF)
if(_audio STREQUAL "mixer")
    target_link_libraries(ui_atom_test PRIVATE PkgConfig::SDL2_MIXER)
    target_compile_definitions(ui_atom_test PRIVATE FARLAND_USE_MIXER=1)
elseif(_audio STREQUAL "winmm")
    target_link_libraries(ui_atom_test PRIVATE winmm)
endif()
if(NOT WIN32)
    target_link_libraries(ui_atom_test PRIVATE m)
endif()
