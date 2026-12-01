cmake_minimum_required(VERSION 3.16)
project(gdigi LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(GDIGI_STRICT "Enable strict compiler warnings" OFF)
if(GDIGI_STRICT)
    add_compile_options(-Wextra -Wpedantic -Werror)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)
pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET glib-2.0 gio-2.0 gthread-2.0)
pkg_check_modules(LIBXML2 REQUIRED IMPORTED_TARGET libxml-2.0)

# Generated icon header
set(ICON_PNG "${CMAKE_CURRENT_SOURCE_DIR}/images/icon.png")
set(ICON_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/images/gdigi_icon.h")
add_custom_command(
    OUTPUT "${ICON_HEADER}"
    COMMAND gdk-pixbuf-csource --raw --name=gdigi_icon "${ICON_PNG}" > "${ICON_HEADER}"
    DEPENDS "${ICON_PNG}"
    VERBATIM
)
add_custom_target(gdigi_icon_header DEPENDS "${ICON_HEADER}")

set(SOURCES
    src/gdigi.c
    src/gui.c
    src/effects.c
    src/preset.c
    src/preset_xml.c
    src/gtkknob.c
    src/midi.c
)

add_executable(gdigi ${SOURCES})
add_dependencies(gdigi gdigi_icon_header)

target_include_directories(gdigi PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_options(gdigi PRIVATE -Wall)

target_link_libraries(gdigi PRIVATE
    PkgConfig::GTK3
    PkgConfig::GLIB
    PkgConfig::LIBXML2
    expat
    m
)

if(APPLE)
    target_link_libraries(gdigi PRIVATE "-framework CoreMIDI" "-framework CoreFoundation")
else()
    target_link_libraries(gdigi PRIVATE asound)
    target_link_options(gdigi PRIVATE -Wl,--as-needed)
endif()

install(TARGETS gdigi RUNTIME DESTINATION bin)
install(FILES data/gdigi.desktop DESTINATION share/applications)
install(FILES images/gdigi.png DESTINATION share/icons)
install(FILES docs/man/gdigi.1 DESTINATION share/man/man1)