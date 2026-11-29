cmake_minimum_required(VERSION 3.16)
project(farland C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)

add_executable(farland
    src/main.c
    src/res.c
    src/video.c
)
target_include_directories(farland PRIVATE src)
target_link_libraries(farland PRIVATE PkgConfig::SDL2)

if(MSVC)
    target_compile_options(farland PRIVATE /W4)
else()
    target_compile_options(farland PRIVATE -Wall -Wextra)
endif()
