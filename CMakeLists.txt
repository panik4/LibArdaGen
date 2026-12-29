cmake_minimum_required(VERSION 3.15)

project(LibArdaGen
    VERSION 1.0
    LANGUAGES CXX
)

if (CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    include(CTest)
endif()

# ------------------------------------------------------------
# C++ standard
# ------------------------------------------------------------
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ------------------------------------------------------------
# Sources
# ------------------------------------------------------------
file(GLOB_RECURSE LIBARDAGEN_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/source/*.cpp
)

file(GLOB_RECURSE LIBARDAGEN_HEADERS CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/include/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp
)

# ------------------------------------------------------------
# Library target
# ------------------------------------------------------------
add_library(LibArdaGen
    ${LIBARDAGEN_SOURCES}
    ${LIBARDAGEN_HEADERS}
)

add_library(LibArdaGen::LibArdaGen ALIAS LibArdaGen)

# ------------------------------------------------------------
# Include directories
# ------------------------------------------------------------
target_include_directories(LibArdaGen
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Vendor headers keep their upstream warning policy; project code retains /W4.
target_include_directories(LibArdaGen SYSTEM
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/external/gli
        ${CMAKE_CURRENT_SOURCE_DIR}/external/gli/external
        ${CMAKE_CURRENT_SOURCE_DIR}/external/stb
)

# ------------------------------------------------------------
# Compiler warnings & optimizations
# ------------------------------------------------------------
if (MSVC)
    target_compile_options(LibArdaGen PRIVATE
        /W4
        /MP
        /bigobj
        $<$<CONFIG:Release>:/O2>
    )
else()
    target_compile_options(LibArdaGen PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        $<$<CONFIG:Release>:-O3>
    )
endif()

# ------------------------------------------------------------
# Dependencies
# ------------------------------------------------------------
if (NOT TARGET FastWorldGenLib)
    message(STATUS "FastWorldGenLib not found — adding as subdirectory")
    add_subdirectory(
        ../FastWorldGen
        ${CMAKE_BINARY_DIR}/FastWorldGen_build
    )
endif()

target_link_libraries(LibArdaGen
    PUBLIC
        FastWorldGenLib
)

if (BUILD_TESTING)
    set(LIBARDAGEN_TEST_RESOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../resources"
        CACHE PATH "Resources used by LibArdaGen civilisation and flag tests")
    if (NOT IS_DIRECTORY "${LIBARDAGEN_TEST_RESOURCE_DIR}")
        message(FATAL_ERROR
            "LibArdaGen tests need resources. Set LIBARDAGEN_TEST_RESOURCE_DIR to the RandomParadox resources directory.")
    endif()
    add_executable(LibArdaGenCivilisationOperationTests tests/CivilisationOperationTests.cpp)
    target_link_libraries(LibArdaGenCivilisationOperationTests PRIVATE LibArdaGen)
    add_test(NAME LibArdaGenCivilisationOperationTests COMMAND LibArdaGenCivilisationOperationTests
        "${LIBARDAGEN_TEST_RESOURCE_DIR}"
        "${CMAKE_CURRENT_BINARY_DIR}/civilisation-test-work")
    add_executable(LibArdaGenSimulationOptimizationTests
        tests/SimulationOptimizationTests.cpp
        tests/SimulationWarfareTests.cpp
        tests/SimulationSetupTests.cpp
        tests/SimulationMaritimeTests.cpp
        tests/SimulationEventStoreTests.cpp
        tests/SimulationYearEndTests.cpp
        tests/SimulationAlgorithmTests.cpp
    )
    target_link_libraries(LibArdaGenSimulationOptimizationTests PRIVATE LibArdaGen)
    add_test(NAME LibArdaGenSimulationOptimizationTests
             COMMAND LibArdaGenSimulationOptimizationTests)
endif()

# ------------------------------------------------------------
# Diagnostics
# ------------------------------------------------------------
get_target_property(LibArdaGen_inc_dirs LibArdaGen INCLUDE_DIRECTORIES)
message(STATUS "LibArdaGen include directories: ${LibArdaGen_inc_dirs}")

if (BUILD_TESTING)
    add_executable(LibArdaGenCountryPlacementTests tests/CountryPlacementTests.cpp)
    target_link_libraries(LibArdaGenCountryPlacementTests PRIVATE LibArdaGen)
    add_test(NAME LibArdaGenCountryPlacementTests COMMAND LibArdaGenCountryPlacementTests)
    add_executable(LibArdaGenFlagTests tests/FlagTests.cpp)
    target_link_libraries(LibArdaGenFlagTests PRIVATE LibArdaGen)
    add_test(NAME LibArdaGenFlagTests COMMAND LibArdaGenFlagTests
        "${LIBARDAGEN_TEST_RESOURCE_DIR}"
        "${CMAKE_CURRENT_BINARY_DIR}/flag-test-work")
    foreach(mode preserve recolour empty neutral)
        add_test(NAME LibArdaGenFlagTests-${mode} COMMAND LibArdaGenFlagTests
            "${LIBARDAGEN_TEST_RESOURCE_DIR}"
            "${CMAKE_CURRENT_BINARY_DIR}/flag-test-work" "${mode}")
    endforeach()
    add_custom_target(LibArdaGenTests)
    add_dependencies(LibArdaGenTests
        LibArdaGenCountryPlacementTests
        LibArdaGenCivilisationOperationTests
        LibArdaGenSimulationOptimizationTests
        LibArdaGenFlagTests)
    set_tests_properties(
        LibArdaGenCountryPlacementTests
        LibArdaGenCivilisationOperationTests
        LibArdaGenSimulationOptimizationTests
        LibArdaGenFlagTests
        LibArdaGenFlagTests-preserve
        LibArdaGenFlagTests-recolour
        LibArdaGenFlagTests-empty
        LibArdaGenFlagTests-neutral
        PROPERTIES LABELS "LibArdaGen")
endif()
