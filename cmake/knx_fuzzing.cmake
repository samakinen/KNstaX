# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Sami Mäkinen
#
# Fuzz targets (fuzz/README.md).
#
#   knx_add_fuzz_target(<name> <source>)
#
# With KNX_BUILD_FUZZERS=ON (Clang), builds libFuzzer executable <name>.
# Otherwise builds <name> with the plain replay main and registers it as a test
# over fuzz/corpus/<name>, so any compiler and any sanitizer runs the corpus.

option(KNX_BUILD_FUZZERS "Build the libFuzzer targets of fuzz/, with ASan and UBSan (needs Clang)" OFF)

if(KNX_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "KNX_BUILD_FUZZERS needs Clang: configure with -DCMAKE_CXX_COMPILER=clang++")
    endif()
    # The library itself has to be instrumented, so this comes before it.
    add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=undefined
        -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
endif()

function(knx_add_fuzz_target name source)
    set(corpus ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/${name})
    if(KNX_BUILD_FUZZERS)
        add_executable(${name} ${source})
        target_link_options(${name} PRIVATE -fsanitize=fuzzer)
    else()
        add_executable(${name} ${source} fuzz/replay_main.cpp)
        add_test(NAME ${name} COMMAND ${name} ${corpus})
        set_tests_properties(${name} PROPERTIES LABELS "fuzz-corpus")
    endif()
    target_link_libraries(${name} PRIVATE knx_core)
    set_property(GLOBAL APPEND PROPERTY KNX_FUZZ_TARGETS ${name})
endfunction()
