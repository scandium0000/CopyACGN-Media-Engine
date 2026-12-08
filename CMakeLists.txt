cmake_minimum_required(VERSION 3.24)

project(CopyACGNMediaEngine
    VERSION 0.10.0
    DESCRIPTION "Standalone media engine for CopyACGN and other applications"
    LANGUAGES C CXX
)

option(CME_BUILD_TESTS "Build CME tests" ON)
option(CME_BUILD_FUZZERS "Build libFuzzer targets (Clang only)" OFF)

add_library(cme_core SHARED
    src/cme.cpp
    src/input.cpp
    src/mp4.cpp
    src/mp4_movie.cpp
    src/mp4_metadata.cpp
    src/mp4_demux.cpp
    src/mp4_fragment.cpp
    src/mpegts.cpp
    src/mpegts_pes.cpp
)

add_library(CME::Core ALIAS cme_core)

target_compile_features(cme_core PUBLIC cxx_std_20)
target_compile_definitions(cme_core PRIVATE CME_BUILDING_LIBRARY)
target_include_directories(cme_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
set_target_properties(cme_core PROPERTIES
    CXX_EXTENSIONS OFF
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    OUTPUT_NAME cme
)

if(MSVC)
    target_compile_options(cme_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(cme_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
endif()

if(CME_BUILD_TESTS)
    include(CTest)
    enable_testing()

    add_executable(cme_test_version tests/test_version.cpp)
    target_compile_features(cme_test_version PRIVATE cxx_std_20)
    target_link_libraries(cme_test_version PRIVATE CME::Core)
    add_test(NAME cme.version COMMAND cme_test_version)

    add_executable(cme_test_c_api tests/test_c_api.c)
    set_target_properties(cme_test_c_api PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        LINKER_LANGUAGE CXX
    )
    target_link_libraries(cme_test_c_api PRIVATE CME::Core)
    add_test(NAME cme.c_api COMMAND cme_test_c_api)

    find_package(Threads REQUIRED)
    add_executable(cme_test_core tests/test_core.cpp)
    target_compile_features(cme_test_core PRIVATE cxx_std_20)
    target_link_libraries(cme_test_core PRIVATE CME::Core Threads::Threads)
    add_test(NAME cme.core COMMAND cme_test_core)

    add_executable(cme_test_buffer tests/test_buffer.cpp)
    target_compile_features(cme_test_buffer PRIVATE cxx_std_20)
    target_link_libraries(cme_test_buffer PRIVATE CME::Core)
    add_test(NAME cme.buffer COMMAND cme_test_buffer)

    add_executable(cme_test_types tests/test_types.cpp)
    target_compile_features(cme_test_types PRIVATE cxx_std_20)
    target_link_libraries(cme_test_types PRIVATE CME::Core)
    add_test(NAME cme.types COMMAND cme_test_types)

    add_executable(cme_test_readers tests/test_readers.cpp)
    target_compile_features(cme_test_readers PRIVATE cxx_std_20)
    target_include_directories(cme_test_readers PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    add_test(NAME cme.readers COMMAND cme_test_readers)

    add_executable(cme_test_checked_math tests/test_checked_math.cpp)
    target_compile_features(cme_test_checked_math PRIVATE cxx_std_20)
    target_include_directories(cme_test_checked_math PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    add_test(NAME cme.checked_math COMMAND cme_test_checked_math)

    add_executable(cme_test_input tests/test_input.cpp)
    target_compile_features(cme_test_input PRIVATE cxx_std_20)
    target_link_libraries(cme_test_input PRIVATE CME::Core Threads::Threads)
    add_test(NAME cme.input COMMAND cme_test_input)

    add_executable(cme_test_input_c tests/test_input_c.c)
    set_target_properties(cme_test_input_c PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        LINKER_LANGUAGE CXX
    )
    target_link_libraries(cme_test_input_c PRIVATE CME::Core)
    add_test(NAME cme.input_c_api COMMAND cme_test_input_c)

    add_executable(cme_test_mp4 tests/test_mp4.cpp)
    target_compile_features(cme_test_mp4 PRIVATE cxx_std_20)
    target_link_libraries(cme_test_mp4 PRIVATE CME::Core)
    add_test(NAME cme.mp4 COMMAND cme_test_mp4)

    add_executable(cme_test_mp4_c_api tests/test_mp4_c_api.c)
    set_target_properties(cme_test_mp4_c_api PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES LINKER_LANGUAGE CXX)
    target_link_libraries(cme_test_mp4_c_api PRIVATE CME::Core)
    add_test(NAME cme.mp4_c_api COMMAND cme_test_mp4_c_api)

    add_executable(cme_test_mp4_metadata tests/test_mp4_metadata.cpp)
    target_compile_features(cme_test_mp4_metadata PRIVATE cxx_std_20)
    target_link_libraries(cme_test_mp4_metadata PRIVATE CME::Core)
    add_test(NAME cme.mp4_metadata COMMAND cme_test_mp4_metadata)

    add_executable(cme_test_mp4_metadata_c tests/test_mp4_metadata_c.c)
    set_target_properties(cme_test_mp4_metadata_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES LINKER_LANGUAGE CXX)
    target_link_libraries(cme_test_mp4_metadata_c PRIVATE CME::Core)
    add_test(NAME cme.mp4_metadata_c_api COMMAND cme_test_mp4_metadata_c)

    add_executable(cme_test_mp4_demux tests/test_mp4_demux.cpp)
    target_compile_features(cme_test_mp4_demux PRIVATE cxx_std_20)
    target_link_libraries(cme_test_mp4_demux PRIVATE CME::Core)
    add_test(NAME cme.mp4_demux COMMAND cme_test_mp4_demux)

    add_executable(cme_test_mp4_demux_c tests/test_mp4_demux_c.c)
    set_target_properties(cme_test_mp4_demux_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES LINKER_LANGUAGE CXX)
    target_link_libraries(cme_test_mp4_demux_c PRIVATE CME::Core)
    add_test(NAME cme.mp4_demux_c_api COMMAND cme_test_mp4_demux_c)

    add_executable(cme_test_mp4_real_media tests/test_mp4_real_media.cpp)
    target_compile_features(cme_test_mp4_real_media PRIVATE cxx_std_20)
    target_compile_definitions(cme_test_mp4_real_media PRIVATE
        CME_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    )
    target_link_libraries(cme_test_mp4_real_media PRIVATE CME::Core)
    add_test(NAME cme.mp4_real_media COMMAND cme_test_mp4_real_media)

    add_executable(cme_test_mpegts tests/test_mpegts.cpp)
    target_compile_features(cme_test_mpegts PRIVATE cxx_std_20)
    target_link_libraries(cme_test_mpegts PRIVATE CME::Core)
    add_test(NAME cme.mpegts COMMAND cme_test_mpegts)

    add_executable(cme_test_mpegts_c tests/test_mpegts_c.c)
    set_target_properties(cme_test_mpegts_c PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        LINKER_LANGUAGE CXX
    )
    target_link_libraries(cme_test_mpegts_c PRIVATE CME::Core)
    add_test(NAME cme.mpegts_c_api COMMAND cme_test_mpegts_c)

    add_executable(cme_test_mpegts_pes tests/test_mpegts_pes.cpp)
    target_compile_features(cme_test_mpegts_pes PRIVATE cxx_std_20)
    target_link_libraries(cme_test_mpegts_pes PRIVATE CME::Core)
    add_test(NAME cme.mpegts_pes COMMAND cme_test_mpegts_pes)

    add_executable(cme_test_mpegts_pes_c tests/test_mpegts_pes_c.c)
    set_target_properties(cme_test_mpegts_pes_c PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        LINKER_LANGUAGE CXX
    )
    target_link_libraries(cme_test_mpegts_pes_c PRIVATE CME::Core)
    add_test(NAME cme.mpegts_pes_c_api COMMAND cme_test_mpegts_pes_c)

    add_executable(cme_test_mp4_fragment tests/test_mp4_fragment.cpp)
    target_compile_features(cme_test_mp4_fragment PRIVATE cxx_std_20)
    target_link_libraries(cme_test_mp4_fragment PRIVATE CME::Core)
    add_test(NAME cme.mp4_fragment COMMAND cme_test_mp4_fragment)

    add_executable(cme_test_mp4_fragment_c tests/test_mp4_fragment_c.c)
    set_target_properties(cme_test_mp4_fragment_c PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED YES
        LINKER_LANGUAGE CXX
    )
    target_link_libraries(cme_test_mp4_fragment_c PRIVATE CME::Core)
    add_test(NAME cme.mp4_fragment_c_api COMMAND cme_test_mp4_fragment_c)
endif()

if(CME_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR MSVC)
        message(FATAL_ERROR "CME_BUILD_FUZZERS requires Clang with the libFuzzer runtime (not clang-cl).")
    endif()

    add_executable(cme_fuzz_readers fuzz/fuzz_readers.cpp)
    target_compile_features(cme_fuzz_readers PRIVATE cxx_std_20)
    target_include_directories(cme_fuzz_readers PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_options(cme_fuzz_readers PRIVATE -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer)
    target_link_options(cme_fuzz_readers PRIVATE -fsanitize=fuzzer,address,undefined)
endif()
