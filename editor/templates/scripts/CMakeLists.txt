cmake_minimum_required(VERSION 3.24)

project(HykoGame LANGUAGES CXX)

if(NOT HYKO_INCLUDE_DIR)
    message(FATAL_ERROR "HYKO_INCLUDE_DIR is required")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(HYKO_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

file(GLOB_RECURSE HYKO_SCRIPT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cxx"
)

add_library(game SHARED ${HYKO_SCRIPT_SOURCES})
target_include_directories(game PRIVATE "${HYKO_INCLUDE_DIR}")
target_compile_features(game PRIVATE cxx_std_20)
set_target_properties(game PROPERTIES PREFIX "" OUTPUT_NAME "game")

if(HYKO_SANITIZE)
    target_compile_options(game PRIVATE -fsanitize=address,undefined)
    target_link_options(game PRIVATE -fsanitize=address,undefined)
endif()
