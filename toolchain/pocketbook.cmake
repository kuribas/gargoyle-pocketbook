# KOReader's PocketBook toolchain (GCC 14, glibc 2.9 sysroot) plus the
# InkView library and headers from the PocketBook SDK. The SDK's own
# compiler is GCC 6, which lacks the C++17 library Gargoyle needs.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR armv7a)
get_filename_component(PB_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(_kox ${PB_ROOT}/sdk/kox/x-tools/arm-pocketbook-linux-gnueabi)
set(_cross ${_kox}/bin/arm-pocketbook-linux-gnueabi-)
set(CMAKE_C_COMPILER ${_cross}gcc)
set(CMAKE_CXX_COMPILER ${_cross}g++)
set(PB_DEPS ${PB_ROOT}/build/deps)
set(PB_INKVIEW ${PB_ROOT}/sdk/SDK-B288/usr/arm-obreey-linux-gnueabi/sysroot/usr/local)
set(CMAKE_FIND_ROOT_PATH ${PB_DEPS} ${_kox}/arm-pocketbook-linux-gnueabi/sysroot)
set(CMAKE_PREFIX_PATH ${PB_DEPS})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(ENV{PKG_CONFIG_DIR} "")
set(ENV{PKG_CONFIG_PATH} "")
set(ENV{PKG_CONFIG_LIBDIR} ${PB_DEPS}/lib/pkgconfig)
# The prefix map keeps this computer's paths out of assertion messages.
set(CMAKE_C_FLAGS_INIT "-march=armv7-a -mtune=cortex-a7 -mfpu=neon -mfloat-abi=softfp -fsigned-char -ffile-prefix-map=${PB_ROOT}/=")
set(CMAKE_CXX_FLAGS_INIT "${CMAKE_C_FLAGS_INIT}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static-libstdc++ -static-libgcc")
# clock_gettime() lives in librt in glibc 2.9.
set(CMAKE_C_STANDARD_LIBRARIES "-lrt" CACHE STRING "")
set(CMAKE_CXX_STANDARD_LIBRARIES "-lrt" CACHE STRING "")
# Don't record this computer's paths in the programs.
set(CMAKE_SKIP_RPATH ON CACHE BOOL "")
