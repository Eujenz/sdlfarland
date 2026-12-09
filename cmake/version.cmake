# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland>
# Run at every build (cmake -P): writes OUT (farland_version.h) with `git describe` of SRC, or FALLBACK outside a git checkout.
# The file is rewritten only when the text changes, so an unchanged tree does not rebuild.
execute_process(COMMAND git describe --tags --always --dirty WORKING_DIRECTORY "${SRC}"
                OUTPUT_VARIABLE v OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE rc)
if(NOT rc EQUAL 0 OR v STREQUAL "")
    set(v "v${FALLBACK}")
endif()
string(REGEX REPLACE "^v" "" v "${v}")
set(text "#define FARLAND_VERSION \"${v}\"\n")
if(EXISTS "${OUT}")
    file(READ "${OUT}" old)
endif()
if(NOT "${old}" STREQUAL "${text}")
    file(WRITE "${OUT}" "${text}")
endif()
