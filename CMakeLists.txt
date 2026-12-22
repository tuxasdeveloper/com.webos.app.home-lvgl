# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.16)
project(home-lvgl VERSION 1.0.0 LANGUAGES C)

include(GNUInstallDirs)

add_executable(home-lvgl main.c)
set_property(TARGET home-lvgl PROPERTY C_STANDARD 11)
target_compile_options(home-lvgl PRIVATE -Wall -Wextra -D_GNU_SOURCE)

set(HOME_APP_ID "com.webos.app.home.lvgl" CACHE STRING "webOS app ID")
set(HOME_WINDOW_TYPE "_WEBOS_WINDOW_TYPE_CARD" CACHE STRING "webOS window type")
target_compile_definitions(home-lvgl PRIVATE
    APP_ID="${HOME_APP_ID}" WINDOW_TYPE="${HOME_WINDOW_TYPE}")

# Wallpapers that LVGL reads from the file instead of keeping in memory.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
foreach(name app_bg launchpad_bg)
    set(png ${CMAKE_CURRENT_SOURCE_DIR}/assets/${name}.png)
    set(bin ${CMAKE_CURRENT_BINARY_DIR}/${name}.bin)
    add_custom_command(OUTPUT ${bin}
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/png2bin.py ${png} ${bin}
        DEPENDS ${png} ${CMAKE_CURRENT_SOURCE_DIR}/png2bin.py VERBATIM)
    list(APPEND wallpapers ${bin})
endforeach()
add_custom_target(wallpapers ALL DEPENDS ${wallpapers})

# The desktop build takes the library as a CMake target of the parent project.
if(TARGET lvgl-webos)
    target_link_libraries(home-lvgl PRIVATE lvgl-webos)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LW REQUIRED IMPORTED_TARGET lvgl-webos)
    target_link_libraries(home-lvgl PRIVATE PkgConfig::LW)
    set(APP_DIR "" CACHE PATH "Install directory of the webOS app")
    install(TARGETS home-lvgl RUNTIME DESTINATION ${APP_DIR})
    install(DIRECTORY assets DESTINATION ${APP_DIR} PATTERN "*_bg.png" EXCLUDE)
    install(FILES ${wallpapers} DESTINATION ${APP_DIR}/assets)
endif()
