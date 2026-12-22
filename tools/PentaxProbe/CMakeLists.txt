cmake_minimum_required(VERSION 3.16)
project(PentaxProbe LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
find_package(Threads REQUIRED)

add_executable(PentaxProbe PentaxProbe.cpp)
target_compile_options(PentaxProbe PRIVATE -Wall -Wextra)
# libstdc++ built in, so the program needs only glibc 2.35+ and libusb-1.0, both on Ubuntu 22.04.
target_link_options(PentaxProbe PRIVATE -static-libstdc++ -static-libgcc)
target_link_libraries(PentaxProbe PRIVATE PkgConfig::LIBUSB Threads::Threads)
