cmake_minimum_required(VERSION 3.27)

project(hyprsmoke
    DESCRIPTION "Smoke-trail cursor for Hyprland"
    VERSION 0.1.0
)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

file(GLOB SRC CONFIGURE_DEPENDS "src/*.cpp")
add_library(hyprsmoke SHARED ${SRC})
set_target_properties(hyprsmoke PROPERTIES PREFIX "")

find_package(PkgConfig REQUIRED)
pkg_check_modules(deps REQUIRED IMPORTED_TARGET
    hyprland
    libdrm
    libinput
    libudev
    pixman-1
    wayland-server
    xkbcommon
)
target_link_libraries(hyprsmoke PRIVATE rt PkgConfig::deps)
target_compile_options(hyprsmoke PRIVATE -Wall -Wno-unused-parameter)
