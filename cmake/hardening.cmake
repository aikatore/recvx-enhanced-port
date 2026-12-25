# Exploit mitigations for everything built here (the game, SDL and the other dependencies, the servers, the tests), stated
# instead of left to the build machine's compiler (Ubuntu's GCC turns most of them on, Arch's some, mingw-w64 none):
# docs/BUILDING.md "Hardening flags", checked in the built binaries by pc/tools/hardening_check.sh. include() after
# project(), before the targets. In CMAKE_<LANG>_FLAGS, so that a target's own options come after them (-fno-pie, -no-pie,
# --disable-dynamicbase: the 32-bit game at its fixed address; -U_FORTIFY_SOURCE: the sanitizer tests).
set(_c "-fstack-protector-strong")
set(_x "")
# fortified libc calls need the optimizer. Level 2, not 3: 3 also checks sizes known only at run time and cost about 8% of
# the render thread's CPU time. -U first: Ubuntu's GCC predefines 3 (checked below, once the flags are set)
if(CMAKE_BUILD_TYPE AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_f 2)
    string(APPEND _c " -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=${_f}")
endif()
if(WIN32)
    # The stack protector's and the fortified calls' functions come from the compiler's libssp.a (GCC links it by itself;
    # with -static, as every program and DLL we ship, no libssp-0.dll: hardening_check.sh reads the imports). DEP;
    # relocatable, with 64-bit ASLR on x64. The 32-bit game keeps its fixed base (pc/CMakeLists.txt:
    # --disable-dynamicbase, after these), its BioRand DLL is relocatable.
    set(_l "-Wl,--nxcompat -Wl,--dynamicbase")
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        string(APPEND _l " -Wl,--high-entropy-va")
    endif()
elseif(APPLE)   # (ld64: position-independent, no executable data and read-only GOT by default; no such options)
    set(_l "")
else()
    set(_l "-Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack")
    if(NOT ANDROID)   # (there the game is a library, position-independent by the NDK's defaults)
        set(_x " -pie")
        string(APPEND _c " -fPIE")   # (a shared library's -fPIC comes after it)
    endif()
endif()
string(APPEND CMAKE_C_FLAGS " ${_c}")
string(APPEND CMAKE_CXX_FLAGS " ${_c}")
string(APPEND CMAKE_EXE_LINKER_FLAGS " ${_l}${_x}")
string(APPEND CMAKE_SHARED_LINKER_FLAGS " ${_l}")
if(_f)   # the level the compiler ends up with, whatever it predefines or CFLAGS holds (a binary does not show it)
    include(CheckCSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS -O2)
    check_c_source_compiles("#include <stdio.h>
#if _FORTIFY_SOURCE != ${_f} || (defined __USE_FORTIFY_LEVEL && __USE_FORTIFY_LEVEL != ${_f})
#error another level
#endif
int main(void) { return 0; }" RECVX_FORTIFY_LEVEL_OK)
    unset(CMAKE_REQUIRED_FLAGS)
    if(NOT RECVX_FORTIFY_LEVEL_OK)
        message(WARNING "_FORTIFY_SOURCE is not ${_f} (cmake/hardening.cmake), another level is slower or checks nothing: look at CFLAGS (-Wp,-D_FORTIFY_SOURCE=...)")
    endif()
endif()

# recvx_static(TARGET): TARGET links statically, as a static PIE (loaded anywhere, needs no loader) where the C library
# has the start code for it (glibc 2.26, musl)
function(recvx_static target)
    include(CheckCSourceCompiles)
    set(CMAKE_REQUIRED_LINK_OPTIONS -static-pie)
    check_c_source_compiles("int main(void) { return 0; }" RECVX_STATIC_PIE)
    if(RECVX_STATIC_PIE)
        target_link_options(${target} PRIVATE -static-pie)
    else()
        target_link_options(${target} PRIVATE -static -no-pie)
    endif()
endfunction()
