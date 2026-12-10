cmake_minimum_required(VERSION 3.16)
project(seele_hud VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4)
find_package(CURL REQUIRED)
find_package(Threads REQUIRED)

add_executable(seele-hud
  src/main.cpp
  src/sys_telemetry.cpp
)

target_include_directories(seele-hud PRIVATE src)

target_link_libraries(seele-hud PRIVATE
  PkgConfig::GTK4
  CURL::libcurl
  Threads::Threads
)

target_compile_options(seele-hud PRIVATE -Wall -Wextra -O2)

# Copy CSS stylesheet alongside binary for zero-install execution
configure_file(${CMAKE_SOURCE_DIR}/assets/seele.css ${CMAKE_BINARY_DIR}/assets/seele.css COPYONLY)
target_compile_definitions(seele-hud PRIVATE SEELE_ASSET_DIR="${CMAKE_BINARY_DIR}/assets")
