cmake_minimum_required(VERSION 3.24)

project(CopyACGNMediaEngine
    VERSION 0.1.0
    DESCRIPTION "Standalone media engine for CopyACGN and other applications"
    LANGUAGES C CXX
)

option(CME_BUILD_TESTS "Build CME tests" ON)

add_library(cme_core SHARED
    src/cme.cpp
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
    target_compile_options(cme_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion)
endif()

if(CME_BUILD_TESTS)
    include(CTest)
    enable_testing()

    add_executable(cme_test_version
        tests/test_version.cpp
    )
    target_compile_features(cme_test_version PRIVATE cxx_std_20)
    target_link_libraries(cme_test_version PRIVATE CME::Core)
    add_test(NAME cme.version COMMAND cme_test_version)
endif()
