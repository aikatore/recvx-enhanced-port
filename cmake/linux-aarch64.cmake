# Cross-build the 64-bit configuration (RECVX_64BIT) for Linux on arm64 (docs/BUILDING.md "arm64").
#   cmake -B build-arm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/linux-aarch64.cmake -DRECVX_64BIT=ON
# Debian/Ubuntu: gcc-aarch64-linux-gnu, g++-aarch64-linux-gnu and the :arm64 -dev packages (no sysroot).
# Otherwise a sysroot with the Debian/Ubuntu (multiarch) layout: -DCMAKE_SYSROOT=/path, and
# -DAARCH64_PREFIX for another cross compiler (e.g. Arm GNU Toolchain's aarch64-none-linux-gnu-).
# A native arm64 build needs no toolchain file.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(AARCH64_PREFIX "aarch64-linux-gnu-" CACHE STRING "cross compiler prefix (bin/<prefix>gcc)")
if(NOT CMAKE_C_COMPILER)   # (-DCMAKE_C_COMPILER=clang -DCMAKE_C_COMPILER_TARGET=aarch64-linux-gnu: clang)
    set(CMAKE_C_COMPILER   ${AARCH64_PREFIX}gcc)
    set(CMAKE_CXX_COMPILER ${AARCH64_PREFIX}g++)
endif()
set(CMAKE_LIBRARY_ARCHITECTURE aarch64-linux-gnu)
# a PIE, as the x86-64 build (distribution compilers default to it, Arm GNU Toolchain does not)
set(_ma "-fPIE")
set(_ml "")
set(_mroot "/")
if(CMAKE_SYSROOT)
    set(_mroot "${CMAKE_SYSROOT}/")
    # the multiarch directories, for a compiler not configured for them
    string(APPEND _ma " -isystem ${CMAKE_SYSROOT}/usr/include/aarch64-linux-gnu")
    string(APPEND _ml " -B${CMAKE_SYSROOT}/usr/lib/aarch64-linux-gnu -L${CMAKE_SYSROOT}/usr/lib/aarch64-linux-gnu -Wl,-rpath-link,${CMAKE_SYSROOT}/usr/lib/aarch64-linux-gnu")
    set(ENV{PKG_CONFIG_SYSROOT_DIR} "${CMAKE_SYSROOT}")
endif()
set(CMAKE_C_FLAGS_INIT "${_ma}")
set(CMAKE_CXX_FLAGS_INIT "${_ma}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-pie${_ml}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_ml}")   # (librecvx_biorand.so)
set(ENV{PKG_CONFIG_LIBDIR} "${_mroot}usr/lib/aarch64-linux-gnu/pkgconfig:${_mroot}usr/share/pkgconfig")
# ctest and the build's helper runs through qemu-user when there is one (no binfmt needed)
find_program(QEMU_AARCH64 NAMES qemu-aarch64 qemu-aarch64-static)
if(QEMU_AARCH64)
    set(CMAKE_CROSSCOMPILING_EMULATOR ${QEMU_AARCH64} -L ${_mroot})
endif()
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
