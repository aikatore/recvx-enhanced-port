# Cross-build the 64-bit configuration (RECVX_64BIT) for Windows on Arm with llvm-mingw (docs/BUILDING.md "arm64").
#   cmake -B build-winarm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-aarch64.cmake -DRECVX_64BIT=ON -DLLVM_MINGW=/path/to/llvm-mingw
# clang, as there is no mingw-w64 GCC for arm64 here.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(LLVM_MINGW "$ENV{LLVM_MINGW}" CACHE PATH "llvm-mingw directory holding bin/aarch64-w64-mingw32-clang (empty: PATH)")
if(LLVM_MINGW)
    set(_p "${LLVM_MINGW}/bin/")
endif()
set(CMAKE_C_COMPILER   ${_p}aarch64-w64-mingw32-clang)
set(CMAKE_CXX_COMPILER ${_p}aarch64-w64-mingw32-clang++)
set(CMAKE_RC_COMPILER  ${_p}aarch64-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
