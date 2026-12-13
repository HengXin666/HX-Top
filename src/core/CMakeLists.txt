# hxcore: everything the CLI and the GUI share; QtCore (plus DBus/Network where a module needs them), never Gui or Quick
configure_file(version.h.in ${CMAKE_CURRENT_BINARY_DIR}/hx_version.h @ONLY)

add_library(hxcore STATIC
    cli.cpp cli.h
    commands.cpp
    format.cpp format.h
    json.cpp json.h
    machine.cpp machine.h
)
target_include_directories(hxcore PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(hxcore PUBLIC Qt6::Core Qt6::DBus Qt6::Network)
target_compile_options(hxcore PRIVATE -Wall -Wextra)
