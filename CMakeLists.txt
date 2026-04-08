cmake_minimum_required(VERSION 3.25)
project(getfact VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GMP REQUIRED IMPORTED_TARGET gmp)

# Workaround: on MSYS2/MinGW, pkg-config reports mingw64/include which is
# already in the compiler's default search path. Passing it via -isystem
# reorders system paths and breaks `#include_next <stdlib.h>` in libstdc++.
if(MINGW)
    set_target_properties(PkgConfig::GMP PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "")
endif()

add_executable(
        getfact
        src/getfact.cc
        src/pollard_rho.cc
        src/pollard_rho128.cc
        src/trial_division.cc
)
target_include_directories(getfact PRIVATE include)
target_link_libraries(getfact PRIVATE PkgConfig::GMP Threads::Threads)
target_compile_options(getfact PRIVATE
    -Wall -Wextra -Wpedantic
    -Wshadow -Wconversion -Wsign-conversion
    -Wmissing-declarations
    -Werror=return-type
)
