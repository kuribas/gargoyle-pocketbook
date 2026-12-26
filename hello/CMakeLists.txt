cmake_minimum_required(VERSION 3.16)
project(ifhello C)

find_package(ZLIB REQUIRED) # inkview.h includes zlib.h
add_executable(ifhello hello.c)
set_target_properties(ifhello PROPERTIES SUFFIX ".app")
target_compile_options(ifhello PRIVATE -Wall -Wextra)
target_include_directories(ifhello SYSTEM PRIVATE ${PB_INKVIEW}/include ${ZLIB_INCLUDE_DIRS})
target_link_libraries(ifhello PRIVATE ${PB_INKVIEW}/lib/libinkview.so -Wl,--allow-shlib-undefined)
