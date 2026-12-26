# PC port build.
#
#   recvx_game     : the original game + platform code from the decomp, compiled
#                    unmodified except for '#ifdef TARGET_PC' asm replacements.
#   recvx_platform : the new PC abstraction layer (PS2 hardware/IOP emulation at
#                    library boundaries, renderer, audio, input, overlay).
#   recvx          : the executable.

set(DECOMP ${RECVX_DECOMP_DIR})
# Floating point and char as on the reference build (Linux i686) on every architecture (docs/ARCHITECTURE.md
# "Determinism across architectures"): no fused multiply-add (GCC and Clang fuse a * b + c where the target has FMA,
# e.g. arm64), char signed (arm64's is unsigned); on x86 SSE arithmetic, not the x87's extended precision.
# Every build computes the libm's float functions with pc/src/host/pc_math.c (pc_math.h). RECVX_VU_PORTABLE: the VU's
# plain C path in place of SSE2 / NEON (a test of that path: identity_check against the i686 build).
include(CheckSymbolExists)
check_symbol_exists(__i386__ "" RECVX_X86_32)
check_symbol_exists(__x86_64__ "" RECVX_X86_64)
set(RECVX_FP_FLAGS -ffp-contract=off -fsigned-char)
if(RECVX_X86_32 OR RECVX_X86_64)
    list(APPEND RECVX_FP_FLAGS -msse2 -mfpmath=sse)
endif()
option(RECVX_VU_PORTABLE "the VU's plain C path in place of SSE2 / NEON (test)" OFF)
if(RECVX_VU_PORTABLE)
    add_compile_definitions(RECVX_VU_PORTABLE)
endif()
option(RECVX_TEST_OVERRIDES "test aids that weaken a player's game: RECVX_COOP_E2E, the update and BioRand redirects (src/host/test_env.h; OFF: CI's builds)" ON)
if(RECVX_TEST_OVERRIDES)
    add_compile_definitions(RECVX_TEST_OVERRIDES)
endif()
add_compile_definitions(_FILE_OFFSET_BITS=64)   # disc images over 2 GB (cdvd.c fseeko); mingw-w64 honours it too
if(WIN32)
    # the crash log walks the EBP frame chain (host/log.c); measured on Linux: +1..5% game logic
    add_compile_options(-fno-omit-frame-pointer)
endif()
set(PROG ${DECOMP}/src/ps2/veronica/prog)
set(KATANA_INC ${DECOMP}/include/recvx-decomp-katana/KATANA/Include)

# SDL3 is built from source and linked statically by default, so the binary does not
# depend on a (32-bit) SDL3 package being installed. SDL still dlopen()s the system's
# X11/Wayland/audio libraries at runtime.
option(RECVX_VENDORED_SDL "Build SDL3 from source and link it statically" ON)
if(RECVX_VENDORED_SDL)
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3 URL https://github.com/libsdl-org/SDL/archive/4efb4a0d95e8187a77f2574d197e6843e483c5bf.tar.gz   # release-3.4.22
                         URL_HASH SHA256=712c9ca459f1becf42fd141c5544f0ddb88050187430716049ea0c5d2cfb375e)
    FetchContent_MakeAvailable(SDL3)
else()
    find_package(SDL3 REQUIRED CONFIG)
endif()

# Dear ImGui (MIT) for the F1 overlay, with its SDL3 + OpenGL3 backends.
include(FetchContent)
FetchContent_Declare(imgui URL https://github.com/ocornut/imgui/archive/1ddd7ee13d12cf2663ca175141e38398fab39711.tar.gz   # v1.93.1
                     URL_HASH SHA256=746b8d9c2e5c636cb539b5495db4085b58bf724ec6d3f91d4a2dd2e02780196f)
FetchContent_MakeAvailable(imgui)
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC SDL3::SDL3)
target_compile_options(imgui PRIVATE -ffp-contract=off)   # (the menus' layout as on x86)

# Co-op host port mapping (src/net/portmap.c): miniupnpc (UPnP IGD) and libnatpmp (NAT-PMP),
# both BSD, static, Winsock on Windows.
set(UPNPC_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(UPNPC_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(UPNPC_BUILD_SAMPLE OFF CACHE BOOL "" FORCE)
set(UPNPC_NO_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(miniupnpc URL https://github.com/miniupnp/miniupnp/archive/e1db7c47295d38b2b416c892779dae9afa434016.tar.gz   # miniupnpc_2_3_5
                     URL_HASH SHA256=0ef406e3d0b4a922100719a4f3457a055a1476d906779901c9ff9f46cf1b827f SOURCE_SUBDIR miniupnpc EXCLUDE_FROM_ALL)
FetchContent_Declare(libnatpmp URL https://github.com/miniupnp/libnatpmp/archive/134fc89e2781e154e40042641f4d8bcbe42579f1.tar.gz   # master of 2025-04-03 (no release tags)
                     URL_HASH SHA256=be1864ed4e54a122590fd2de3824b085386b6e4aa9a91738c277c280ab8bf188 EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(miniupnpc libnatpmp)
if(APPLE)   # libnatpmp's folder has a file "version", which libc++'s <version> would find first
    set_property(TARGET natpmp PROPERTY INTERFACE_INCLUDE_DIRECTORIES "$<$<COMPILE_LANGUAGE:C>:${libnatpmp_SOURCE_DIR}>")
endif()

if(IOS)   # libnatpmp reads the gateway from the routing table; the iOS SDK leaves the header out, the kernel's is macOS's
    execute_process(COMMAND xcrun --sdk macosx --show-sdk-path OUTPUT_VARIABLE MACOS_SDK OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    file(COPY ${MACOS_SDK}/usr/include/net/route.h DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/macos_include/net)
    target_include_directories(natpmp PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/macos_include)
endif()

# zstd (BSD-3-Clause): only its decompressor, for Wii disc images in Dolphin's RVZ format (src/import/rvz.c) and CHD images (src/import/chd.c)
FetchContent_Declare(zstd URL https://github.com/facebook/zstd/archive/916e8e70b33317d469a41ee837e47317807815c8.tar.gz   # v1.6.0
                    URL_HASH SHA256=c6fef18ad5398c2d09fdacc58955ba5e8a088494b876aad9d8bb4d7258ead641 SOURCE_SUBDIR none)
FetchContent_MakeAvailable(zstd)
add_library(zstd_dec STATIC
    ${zstd_SOURCE_DIR}/lib/common/debug.c ${zstd_SOURCE_DIR}/lib/common/entropy_common.c ${zstd_SOURCE_DIR}/lib/common/error_private.c
    ${zstd_SOURCE_DIR}/lib/common/fse_decompress.c ${zstd_SOURCE_DIR}/lib/common/xxhash.c ${zstd_SOURCE_DIR}/lib/common/zstd_common.c
    ${zstd_SOURCE_DIR}/lib/decompress/huf_decompress.c ${zstd_SOURCE_DIR}/lib/decompress/zstd_ddict.c
    ${zstd_SOURCE_DIR}/lib/decompress/zstd_decompress.c ${zstd_SOURCE_DIR}/lib/decompress/zstd_decompress_block.c)
target_include_directories(zstd_dec PUBLIC ${zstd_SOURCE_DIR}/lib)
target_compile_definitions(zstd_dec PRIVATE ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0 XXH_NAMESPACE=ZSTD_)

# Co-op server (pc/server: recvx-server) and Monocypher, which the game shares for the
# end-to-end encryption of server sessions (src/net/rdv_proto.c)
add_subdirectory(server)
# Co-op hub server (pc/hub: recvx-hub) and the hub protocol it shares with the game (src/net/hub_proto.c)
add_subdirectory(hub)
# native BioRand (pc/biorand: the key routing library, the generator, its module recvx_biorand and tool recvx-biorand;
# integer only, so it needs none of the flags below; its targets set -fsigned-char themselves)
add_subdirectory(biorand)

# everything from here on (the game, the platform layer, the tests): RECVX_FP_FLAGS
add_compile_options(${RECVX_FP_FLAGS})
# OpenGL ES 3.0 in place of desktop OpenGL 3.3 core by default (Android: always): host.c asks SDL for an ES context;
# elsewhere RECVX_GLES=0/1 or --gles choose at run time (gs_gl.c gs_gl_es_wanted, docs/ARCHITECTURE.md "OpenGL ES")
set(RECVX_MOBILE OFF)
if(ANDROID OR IOS)   # the phone and tablet apps: src/host/mobile.h
    set(RECVX_MOBILE ON)
    add_compile_definitions(RECVX_MOBILE)
endif()
if(IOS)
    add_compile_definitions(RECVX_IOS GLES_SILENCE_DEPRECATION)
endif()
option(RECVX_GLES "OpenGL ES 3.0 (Android, iOS)" ${RECVX_MOBILE})
if(RECVX_GLES)
    add_compile_definitions(RECVX_GLES)
endif()
if(ANDROID)
    add_compile_options(-Wno-error=format-security)   # (the NDK's default -Werror: our texts' translations are formats, tr())
endif()

# ---------------------------------------------------------------- headers
# The Katana SDK headers are included with inconsistent case (SG_MWPLY.H vs
# sg_mwply.h). Mirror them under both spellings for case-sensitive filesystems.
set(CASEFOLD_DIR ${CMAKE_BINARY_DIR}/katana_casefold)
file(GLOB KATANA_HEADERS RELATIVE ${KATANA_INC} ${KATANA_INC}/*)
foreach(h ${KATANA_HEADERS})
    string(TOLOWER ${h} lo)
    string(TOUPPER ${h} up)
    foreach(n ${lo} ${up})
        if(NOT n STREQUAL h AND NOT EXISTS ${KATANA_INC}/${n} AND NOT EXISTS ${CASEFOLD_DIR}/${n})
            file(MAKE_DIRECTORY ${CASEFOLD_DIR})
            file(CREATE_LINK ${KATANA_INC}/${h} ${CASEFOLD_DIR}/${n} COPY_ON_ERROR SYMBOLIC)
        endif()
    endforeach()
endforeach()

# ---------------------------------------------------------------- game (decomp)
file(GLOB GAME_SOURCES ${PROG}/*.c)
set(GAME_EXCLUDE
    gcc_wrapper.c        # ee-gcc soft-float/int64 runtime helpers
    ps2_MovieFunc.c      # libmpeg/IPU movie player -> pc/src/movie
    ps2_MovieWork.c
    ps2_Vu1Scissor2.c    # #included by ps2_Vu1Strip.c
)
foreach(x ${GAME_EXCLUDE})
    list(REMOVE_ITEM GAME_SOURCES ${PROG}/${x})
endforeach()

# PC implementations of decomp-declared APIs that need the decomp's types
file(GLOB GLUE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/glue/*.c)

add_library(recvx_game OBJECT ${GAME_SOURCES} ${GLUE_SOURCES})
# native BioRand's option definition (pc/biorand/data/cvx_options.json) and its ready-made profiles (cvx_presets.json),
# embedded as bytes for EXTRA > BIORAND (glue/brn_menu.c); written only when they changed, and a change configures again
set(BRN_OPTIONS ${CMAKE_CURRENT_SOURCE_DIR}/biorand/data/cvx_options.json)
set(BRN_PRESETS ${CMAKE_CURRENT_SOURCE_DIR}/biorand/data/cvx_presets.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${BRN_OPTIONS} ${BRN_PRESETS})
foreach(f OPTIONS PRESETS)
    file(READ ${BRN_${f}} brn_hex HEX)
    string(REGEX REPLACE "(..)" "0x\\1," brn_hex "${brn_hex}")
    string(TOLOWER ${f} f)
    file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/brn_${f}.inc CONTENT "${brn_hex}0x00\n")
endforeach()
target_include_directories(recvx_game PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_compile_definitions(recvx_game PRIVATE main=recvx_game_main)
target_include_directories(recvx_game PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include/sdk
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ps2
    ${DECOMP}/src/cri/mwlib/ee/lib/libadxe
    ${PROG}
)
# Katana/CRI dirs ship libc-named headers (math.h, stddef.h, ...); search them
# after the host's system headers.
target_compile_options(recvx_game PRIVATE
    "SHELL:-idirafter ${KATANA_INC}"
    "SHELL:-idirafter ${CASEFOLD_DIR}"
    "SHELL:-idirafter ${DECOMP}/include/recvx-decomp-cri/cri/mwlib/include"
    "SHELL:-idirafter ${DECOMP}/include/recvx-decomp-cri/cri/mwlib/ee/include"
    "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/include/pc_prelude.h"
    -std=gnu11
    -fno-strict-aliasing
    -fwrapv
    ${RECVX_FP_FLAGS}         # EE char is signed; no FMA fusion: the PS2's operation order; x86: IEEE single precision, no x87 extended intermediates
    -fno-tree-vectorize
    -ftrivial-auto-var-init=zero  # deterministic stand-in for MWCC's stale registers (docs/dev/uninitialized-locals.txt)
)
# the decomp is compiled as is, without warnings (-w), but a call to an undeclared function stays an
# error: without a prototype a float argument goes as a double and a char/float return is read as an
# int. -w also hides -Werror=..., so this relies on GCC 14's permerror (no -fpermissive here; the other
# permerrors the decomp needs are switched off one by one). GCC 13 (CI) only warns: the ctest
# decomp_declarations checks it there. Missing returns and uninitialized locals are listed by
# pc/tools/decomp_warnings.py. The port's own glue gets warnings.
set_source_files_properties(${GAME_SOURCES} PROPERTIES COMPILE_OPTIONS
    "-w;-Wno-incompatible-pointer-types;-Wno-int-conversion;-Wno-return-mismatch")
set_source_files_properties(${GLUE_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wall;-Wno-unused-function")
# the spoiler log screen for size, not speed: a menu, and the i686 image (code and all) must end below 0x40000000
# (docs/ARCHITECTURE.md "The window is 256 MB")
set_source_files_properties(glue/spoiler_menu.c PROPERTIES COMPILE_OPTIONS "-Wall;-Wno-unused-function;-Os")
set_source_files_properties(src/host/spoiler.c PROPERTIES COMPILE_OPTIONS "-Os")   # (its door map layout: once per log)
set_source_files_properties(glue/brn_menu.c glue/ui_case.c PROPERTIES COMPILE_OPTIONS "-Wall;-Wno-unused-function;-Os")   # (EXTRA > BIORAND: a menu)
set_source_files_properties(src/host/brn.c src/host/brn_ui.c PROPERTIES COMPILE_OPTIONS "-Os")   # (... its generator's job and its profiles)
if(WIN32)
    # GCC (not MSVC) bitfield layout, as on Linux and the EE
    target_compile_options(recvx_game PRIVATE -mno-ms-bitfields)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT RECVX_64BIT)
    # the executable is non-PIE (fixed address window); position-independent code only costs
    # get_pc_thunk calls on x86-32. 64-bit: no window, the default PIE
    target_compile_options(recvx_game PRIVATE -fno-pie)
endif()

# ---------------------------------------------------------------- platform layer
file(GLOB_RECURSE PLATFORM_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
if(NOT ANDROID)   # (the Android app's glue: lifecycle, the disc image through the system's file picker, logcat)
    list(FILTER PLATFORM_SOURCES EXCLUDE REGEX "/src/host/android\\.c$")
endif()
if(NOT RECVX_MOBILE)   # (mobile.c; and Import BioRand Pack: the desktop generates packs)
    list(FILTER PLATFORM_SOURCES EXCLUDE REGEX "/src/host/(mobile|biorand_zip)\\.c$")
endif()
if(IOS)
    enable_language(OBJC)
    list(APPEND PLATFORM_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/host/ios.m ${CMAKE_CURRENT_SOURCE_DIR}/src/host/ios_haptic.m)
    set_source_files_properties(src/host/ios.m src/host/ios_haptic.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
# native BioRand's core (pc/biorand/core: the JSON reader, the option definition and configurations; plain C, no float)
list(APPEND PLATFORM_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/biorand/core/brn_json.c ${CMAKE_CURRENT_SOURCE_DIR}/biorand/core/brn_config.c ${CMAKE_CURRENT_SOURCE_DIR}/biorand/core/brn_looks.c)
set_source_files_properties(biorand/core/brn_json.c biorand/core/brn_config.c biorand/core/brn_looks.c PROPERTIES COMPILE_OPTIONS "-Os")   # (read once per screen)
add_library(recvx_platform OBJECT ${PLATFORM_SOURCES})
# xxHash (BSD-2-Clause, header only): XXH3, the hash PCSX2 names its texture replacements by (src/gs/hdpack.c)
include(FetchContent)
FetchContent_Declare(xxhash URL https://github.com/Cyan4973/xxHash/archive/c87183a77d67f7d37e3d2d1b7eaac5e7c695e4f0.tar.gz   # v0.8.4
                      URL_HASH SHA256=ed9fa05b338a5b308eca0c25e93fe4ba8e3adfaa6f94bedf1f39b0a0d1010751 SOURCE_SUBDIR none)
# bcdec (MIT / Unlicense, header only): BC1-BC7 decoding for the replacements' content check
FetchContent_Declare(bcdec URL https://github.com/iOrange/bcdec/archive/80859ed3b7afb1c527a2a99d70c61457bea72d0c.tar.gz   # main of 2026-09-02 (no release tags)
                     URL_HASH SHA256=c54b589fd1db768994c8bb4bbe9dbd658fb9401ce56cb7a1c544cb1ca2c0a033 SOURCE_SUBDIR none)
FetchContent_MakeAvailable(xxhash bcdec)
target_include_directories(recvx_platform PRIVATE ${xxhash_SOURCE_DIR} ${bcdec_SOURCE_DIR})
# the render thread's per-vertex loops (GS emulation, native strips, interpolation): -O3 (IEEE as at
# -O2: no fast-math, -ffp-contract=off)
set_property(SOURCE src/gs/gs_gl.c src/gs/stream.c src/gs/gs_mem.c src/gs/textures.c APPEND PROPERTY COMPILE_OPTIONS -O3)
# Android (the NDK's clang): the game thread's hottest files too (transform and lighting, the native strips, the texture
# identities): 3 % of its cycles on a Cortex-A78; -O3 for the whole game gave no more, ThinLTO and -mtune nothing
if(ANDROID)
    set_property(SOURCE src/ps2/vu.c glue/native_glue.c glue/texture_glue.c APPEND PROPERTY COMPILE_OPTIONS -O3)
endif()
if(IOS)
    target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES3)
endif()
# Android: ImGui's GL backend without its desktop loader (imgl3w opens libGL/libEGL.so.1): it calls libGLESv3
if(ANDROID)
    target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES3)
    target_link_libraries(imgui PUBLIC GLESv3)
endif()
set_property(SOURCE src/host/host.c src/host/overlay.cpp src/net/update.c src/gs/gpu_probe.c glue/bench_glue.c APPEND PROPERTY COMPILE_DEFINITIONS "RECVX_VERSION=\"${RECVX_VERSION}\"")
# our texts' table: its text goes into the executable as it is, outside the address window (tr.c, res/recvx.rc)
set_property(SOURCE src/host/tr.c APPEND PROPERTY COMPILE_DEFINITIONS "TR_TABLE_INC=\"${CMAKE_CURRENT_SOURCE_DIR}/src/host/tr_table.inc\"")
set_property(SOURCE src/host/tr.c APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/host/tr_table.inc)
# the changelog the build carries (WHAT'S NEW at the title: changelog.c beside the table; Windows: res/recvx.rc)
set_property(SOURCE src/host/changelog.c APPEND PROPERTY COMPILE_DEFINITIONS "CHANGELOG_MD=\"${PROJECT_SOURCE_DIR}/CHANGELOG.md\"")
set_property(SOURCE src/host/changelog.c APPEND PROPERTY OBJECT_DEPENDS ${PROJECT_SOURCE_DIR}/CHANGELOG.md)
target_include_directories(recvx_platform PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include/sdk
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ps2
)
target_compile_options(recvx_platform PRIVATE
    $<$<COMPILE_LANGUAGE:C>:-std=gnu11>
    -fno-strict-aliasing -fwrapv ${RECVX_FP_FLAGS}
    -Wall -Wno-unused-function
)
target_link_libraries(recvx_platform PRIVATE SDL3::SDL3 imgui miniupnpc::miniupnpc natpmp monocypher zstd_dec)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT RECVX_64BIT)
    target_compile_options(recvx_platform PRIVATE -fno-pie)
endif()
if(WIN32)
    target_compile_options(recvx_platform PRIVATE $<$<COMPILE_LANGUAGE:C>:-mno-ms-bitfields>)
endif()

# ---------------------------------------------------------------- executable
set(RECVX_LAYOUT_PAD 0 CACHE STRING "test aid: bytes of padding before all code, data and bss (pc/tools/layout_check.sh)")
if(RECVX_LAYOUT_PAD)
    set(LAYOUT_PAD_SRC tests/layout_pad.c)
    set_source_files_properties(tests/layout_pad.c PROPERTIES COMPILE_DEFINITIONS RECVX_LAYOUT_PAD=${RECVX_LAYOUT_PAD})
endif()
if(WIN32)
    enable_language(RC)
    set(RECVX_RES res/recvx.rc)   # the program icon, our texts' table, the changelog
    set_source_files_properties(res/recvx.rc PROPERTIES OBJECT_DEPENDS
                                "${CMAKE_CURRENT_SOURCE_DIR}/res/recvx-enhanced.ico;${CMAKE_CURRENT_SOURCE_DIR}/src/host/tr_table.inc;${PROJECT_SOURCE_DIR}/CHANGELOG.md")
endif()
if(ANDROID)   # the game is libmain.so, which SDL's Java activity loads and calls SDL_main in (android/, docs/ANDROID.md)
    add_library(recvx SHARED $<TARGET_OBJECTS:recvx_game> $<TARGET_OBJECTS:recvx_platform>)
    set_target_properties(recvx PROPERTIES OUTPUT_NAME main)
    target_link_libraries(recvx PRIVATE log android GLESv3)   # logcat (log.c), the window (SDL), the overlay's GL (ImGui: ES 3 on Android)
    # 16 KB pages (Android 15 devices): every segment aligned for them (NDK r28's default, stated). The read-only data
    # in a segment of its own, which memory.c makes writable (the game writes into it): the NDK links below API 30
    # with --no-rosegment (read-only data in the code's segment; only the system unwinder of Android 10 cared)
    target_link_options(recvx PRIVATE -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -Wl,--rosegment)
    # the library's own functions and data are its own: calls and accesses go straight there, not through the PLT and
    # GOT as a shared library's could be replaced ones (nothing replaces any; the names stay for the crash log's backtrace)
    target_link_options(recvx PRIVATE -Wl,-Bsymbolic)
else()
add_executable(recvx ${LAYOUT_PAD_SRC} ${RECVX_RES} $<TARGET_OBJECTS:recvx_game> $<TARGET_OBJECTS:recvx_platform>
               $<$<TARGET_EXISTS:glibc_compat>:$<TARGET_OBJECTS:glibc_compat>>)
endif()
target_link_libraries(recvx PRIVATE imgui SDL3::SDL3 miniupnpc::miniupnpc natpmp monocypher zstd_dec m)
if(APPLE)
    # The game writes into its string literals and constants. Pages of a signed image that are not data can't be made
    # writable at run time (memory.c does that elsewhere): these sections go into the data segment here
    target_link_options(recvx PRIVATE -Wl,-rename_section,__TEXT,__cstring,__DATA,__cstring_rw -Wl,-rename_section,__TEXT,__const,__DATA,__const_rw
                        -Wl,-no_data_const)
    target_link_libraries(recvx PRIVATE "-framework CoreText")   # (overlay.cpp apple_font)
endif()
if(IOS)
    target_link_libraries(recvx PRIVATE biorand_capi "-framework OpenGLES" "-framework UniformTypeIdentifiers")   # (native BioRand linked in; the rest SDL names)
    set_target_properties(recvx PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)   # (biorand_capi's file)
else()
    add_dependencies(recvx recvx_biorand)   # native BioRand's generator module, loaded at run time (src/host/brn.c): built with the game
endif()
if(WIN32)
    target_link_libraries(recvx PRIVATE ws2_32 pthread shell32 dwmapi)   # co-op UDP (src/net); clock_gettime (winpthreads); borderless corners (settings.c)
    target_link_libraries(recvx PRIVATE winhttp)   # the BioRand CLI download (src/net/biorand_dl.c), a system DLL
    # Same address window as Linux: fixed image base, no ASLR relocation; large-address-aware
    # gives the 32-bit exe 4 GB on 64-bit Windows (Linux already uses addresses above 2 GB). -static: libstdc++,
    # libgcc and winpthread go into the exe, only system DLLs (UCRT, opengl32, ...) remain.
    if(RECVX_64BIT)   # no window on 64-bit: a relocatable image anywhere
        target_link_options(recvx PRIVATE -static -Wl,--stack,8388608)
    else()
        target_link_options(recvx PRIVATE -static -Wl,--image-base,0x30000000 -Wl,--disable-dynamicbase -Wl,--large-address-aware
                            -Wl,--stack,8388608)
    endif()
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND RECVX_64BIT)
    # no window on 64-bit (docs/ARCHITECTURE.md "64-bit: pointers in the game's data"): a PIE anywhere
    target_link_options(recvx PRIVATE -static-libgcc -static-libstdc++)
    if(NOT RECVX_X86_32 AND NOT RECVX_X86_64)   # the read-only data in a segment of its own (binutils' default on x86 only): memory.c makes it writable
        target_link_options(recvx PRIVATE -Wl,-z,separate-code)
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Place the image inside the PS2 address window (see docs/ARCHITECTURE.md, "Data model and memory").
    # Our texts' table (tr.c, section .trtab) right above the window: not game memory.
    target_link_options(recvx PRIVATE -no-pie -Wl,-Ttext-segment=0x30000000 -Wl,--section-start=.trtab=0x40000000 -static-libgcc -static-libstdc++)
    set_target_properties(recvx PROPERTIES POSITION_INDEPENDENT_CODE OFF)
endif()

# --profile's game steps (glue/game_prof.c): the game's per-frame functions wrapped at link time, each timed as its
# own category. GNU ld / lld on Linux and Android (elsewhere the CSV has the columns, at 0).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID)
    set_source_files_properties(glue/game_prof.c PROPERTIES COMPILE_DEFINITIONS RECVX_PROF_WRAP)
    foreach(fn bhMainSequence bhControlEnemy bhControlPlayer bhControlEffect bhControlObjItm bhControlCamera bhControlLight
               bhControlEvent bhDrawEnemy bhDrawEneObject bhDrawEffect bhDrawObjItm bhDrawGeneralPurposeWater bhCheckCut)
        target_link_options(recvx PRIVATE -Wl,--wrap=${fn})
    endforeach()
endif()

# ---------------------------------------------------------------- tests
add_executable(test_vu tests/test_vu.c src/ps2/vu.c)
target_compile_options(test_vu PRIVATE -std=gnu11 ${RECVX_FP_FLAGS})
target_link_libraries(test_vu PRIVATE m)
add_test(NAME vu COMMAND test_vu)
# the same against the plain C (non-SSE) native paths, as an arm64 build would compile them
add_executable(test_vu_portable tests/test_vu.c src/ps2/vu.c)
target_compile_definitions(test_vu_portable PRIVATE RECVX_VU_PORTABLE)
target_compile_options(test_vu_portable PRIVATE -std=gnu11 ${RECVX_FP_FLAGS})
target_link_libraries(test_vu_portable PRIVATE m)
add_test(NAME vu_portable COMMAND test_vu_portable)

# PC_SLOT's side table (64-bit: pc/src/ps2/memory.c): NULL cells dropped by a rebuild, the frame-start rebuild's threshold
if(RECVX_64BIT)
    add_executable(test_slot tests/test_slot.c)
    target_include_directories(test_slot PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/include/sdk
                               ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/src/ps2)
    target_compile_options(test_slot PRIVATE -std=gnu11)
    if(NOT WIN32)
        target_link_libraries(test_slot PRIVATE pthread)
    endif()
    add_test(NAME slot COMMAND test_slot)
endif()

# pc/src/host/pc_math.c, the libm's float functions in plain C: the i686 libm's bits on any architecture
# (docs/ARCHITECTURE.md "Determinism across architectures"; also run under the CMAKE_CROSSCOMPILING_EMULATOR)
add_executable(test_pc_math tests/test_pc_math.c src/host/pc_math.c)
target_include_directories(test_pc_math PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(test_pc_math PRIVATE -std=gnu11 -fno-builtin)
target_link_libraries(test_pc_math PRIVATE m)
add_test(NAME pc_math COMMAND test_pc_math)

# decodes every movie on the disc (needs RECVX_ISO; skipped otherwise)
add_executable(test_movies tests/test_movies.c src/movie/mpeg2.c src/movie/pss.c src/host/pc_math.c)
target_compile_options(test_movies PRIVATE -std=gnu11 -O2)
target_link_libraries(test_movies PRIVATE m)
add_test(NAME movies COMMAND test_movies)
set_tests_properties(movies PROPERTIES SKIP_RETURN_CODE 77)

# calls to undeclared functions in the decomp: GCC 14+ stops the build on them, GCC 13 only warns (and -w hides it)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND AND CMAKE_GENERATOR STREQUAL "Ninja")
    add_test(NAME decomp_declarations COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/decomp_warnings.py --declarations ${CMAKE_BINARY_DIR})
endif()
# asm2c's operand registers as C pointers (tools/asm2c_ptr.py)
if(Python3_FOUND)
    add_test(NAME asm2c_ptr COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/asm2c_ptr.py --selftest)
endif()

# control bindings (pc/src/input/bindings.c): defaults, rebinding, ini, a virtual SDL gamepad
add_executable(test_bindings tests/test_bindings.c src/input/bindings.c src/input/weapons.c)
target_compile_options(test_bindings PRIVATE $<$<COMPILE_LANGUAGE:C>:-std=gnu11>)
target_link_libraries(test_bindings PRIVATE SDL3::SDL3)
add_test(NAME bindings COMMAND test_bindings)

# the touch d-pad's 8 directions (src/host/touch.h touch_dpad_dir) near and far past the stick's travel
add_executable(test_touch_dpad tests/test_touch_dpad.c)
target_link_libraries(test_touch_dpad PRIVATE m)
add_test(NAME touch_dpad COMMAND test_touch_dpad)
# the touch controls over the menus: none lies over a row, a touch does one thing (src/input/touch.c itself, on fifteen screen shapes, sideways and upright)
add_executable(test_touch_menus tests/test_touch_menus.c)
target_link_libraries(test_touch_menus PRIVATE SDL3::SDL3 m)
target_include_directories(test_touch_menus PRIVATE include/sdk)
add_test(NAME touch_menus COMMAND test_touch_menus)
if(APPLE AND NOT IOS)
    enable_language(OBJC)
    add_executable(test_ios_haptic tests/test_ios_haptic.m)
    target_compile_options(test_ios_haptic PRIVATE -fobjc-arc)
    target_link_libraries(test_ios_haptic PRIVATE "-framework Foundation")
    add_test(NAME ios_haptic COMMAND test_ios_haptic)
endif()

# modern controls' direction math (pc/src/input/modern.c): camera + stick -> angle, the cut hold
add_executable(test_modern tests/test_modern.c src/input/modern.c src/host/pc_math.c)
target_compile_options(test_modern PRIVATE -std=gnu11)
target_link_libraries(test_modern PRIVATE m)
add_test(NAME modern COMMAND test_modern)

# pure rules of the PC hooks (pc/include/pc_rules.h, src/gs/native.h): added enemies' helper code and holders,
# dual weapons' second target, hor+ margin meshes and clipping, warp music, "Unlock all", co-op inventory blocks;
# with the game's flags and types
add_executable(test_rules tests/test_rules.c)
target_include_directories(test_rules PRIVATE $<TARGET_PROPERTY:recvx_game,INCLUDE_DIRECTORIES>)
target_compile_options(test_rules PRIVATE $<TARGET_PROPERTY:recvx_game,COMPILE_OPTIONS>)
target_link_libraries(test_rules PRIVATE m)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT RECVX_64BIT)
    target_link_options(test_rules PRIVATE -no-pie)   # (the game's flags include -fno-pie)
endif()
add_test(NAME rules COMMAND test_rules)

# the new menu's character grid for text fields (src/host/textgrid.h): its keys, moves, field rules, the lobby's READY note
add_executable(test_textgrid tests/test_textgrid.c)
add_test(NAME textgrid COMMAND test_textgrid)

# every recvx.ini key has a row in the settings table (F1 and OPTION > ENHANCED SETTINGS) or is listed
add_test(NAME settings COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_settings.cmake)
# the new menu's tree (src/host/menu_layout.c): every settings-table row placed exactly once; and that the check catches a broken one
add_test(NAME menu_layout COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_menu_layout.cmake)
add_test(NAME menu_layout_selftest COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DSELFTEST=1 -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_menu_layout.cmake)

# native texture queue (pc/src/gs/textures.c): superseded uploads never written, the rest only when read
add_executable(test_ntex tests/test_ntex.c src/gs/textures.c)
target_compile_options(test_ntex PRIVATE -std=gnu11)
add_test(NAME ntex COMMAND test_ntex)

# the hub room (src/host/hub_room.c, docs/HUB.md 6): the hub version of a room file (scripts, records) on a synthetic room,
# and its saved copy (made, loaded, refused when outdated, of another source, short or damaged, a folder not writable)
add_executable(test_hub_room tests/test_hub_room.c src/host/hub_room.c src/host/fileio.c src/host/parse.c src/net/coop_proto.c src/net/rdv_proto.c)
target_include_directories(test_hub_room PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(test_hub_room PRIVATE SDL3::SDL3 monocypher m)
add_test(NAME hub_room COMMAND test_hub_room)

# HD textures decoded on the CPU (pc/src/gs/hdpack.c, OpenGL ES without S3TC / BPTC): capped at CPU_MAX_TEXELS
add_executable(test_hdpack tests/test_hdpack.c src/host/parse.c)
target_compile_options(test_hdpack PRIVATE -std=gnu11)
target_include_directories(test_hdpack PRIVATE ${xxhash_SOURCE_DIR} ${bcdec_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/include/sdk)
target_link_libraries(test_hdpack PRIVATE SDL3::SDL3)
add_test(NAME hdpack COMMAND test_hdpack)
# HD texture census (pc/src/gs/hdcensus.c): keys of synthetic TIM2 pictures against make_key after the game's upload
add_executable(test_hdcensus tests/test_hdcensus.c src/host/parse.c)
target_compile_options(test_hdcensus PRIVATE -std=gnu11 -fno-strict-aliasing -fwrapv)
target_include_directories(test_hdcensus PRIVATE ${xxhash_SOURCE_DIR} ${bcdec_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/include/sdk ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(test_hdcensus PRIVATE SDL3::SDL3)
add_test(NAME hdcensus COMMAND test_hdcensus)

# GS memory (pc/src/gs/gs_mem.c): texture decodes and CLUT loads against per-pixel reads
# (it #includes gs_mem.c: built with the game's flags for it, -O3 as above)
add_executable(test_gsmem tests/test_gsmem.c)
target_compile_options(test_gsmem PRIVATE -std=gnu11 -fno-strict-aliasing -fwrapv ${RECVX_FP_FLAGS} -O3)
target_include_directories(test_gsmem PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/sdk ${CMAKE_CURRENT_SOURCE_DIR}/src)
add_test(NAME gsmem COMMAND test_gsmem)

# SMAA's lookup textures computed at start (src/gs/smaa_tables.h): the bytes of SMAA's own tables
add_executable(test_aa_tables tests/test_aa_tables.c)
target_compile_options(test_aa_tables PRIVATE -std=gnu11 ${RECVX_FP_FLAGS})
target_link_libraries(test_aa_tables PRIVATE m)
add_test(NAME aa_tables COMMAND test_aa_tables)

# --- review 8 batch D (renderer) ---
# native 3D strips as triangles (src/gs/native.h native_triangles): no strip, widescreen margin parts included, gives
# more vertices than NATIVE_DRAW_MAX, the size of stream.c native_draw's and gs_gl.c gs_draw_native's buffers
add_executable(test_native_clip tests/test_native_clip.c)
target_compile_options(test_native_clip PRIVATE -std=gnu11 ${RECVX_FP_FLAGS})
add_test(NAME native_clip COMMAND test_native_clip)
add_executable(test_bigcores tests/test_bigcores.c)
target_compile_options(test_bigcores PRIVATE -std=gnu11)
add_test(NAME bigcores COMMAND test_bigcores)
# --- end batch D ---

# "You appear as" list (pc/src/host/actors.c): event doubles hidden, indices kept
add_executable(test_appear tests/test_appear.c src/host/actors.c)
add_test(NAME appear COMMAND test_appear)

# imports (src/import): SLD, TIM2, the glTF and .cvxm writers on a synthetic model
add_executable(test_import tests/test_import.c src/import/impmodel.c src/import/gdrom.c src/import/chd.c src/import/dc.c src/import/ob2.c src/import/uc.c src/import/uc_voice.c src/import/dsc.c src/import/dsc_voice.c src/import/rvz.c src/import/import.c src/import/lang.c src/host/glyphs.c src/host/actors.c src/host/fileio.c src/host/parse.c src/host/pc_math.c)
target_link_libraries(test_import PRIVATE SDL3::SDL3 zstd_dec m)
add_test(NAME import COMMAND test_import ${CMAKE_CURRENT_BINARY_DIR})

# CHD images as the game's disc (src/import/chd.c): chdman's DVD and CD codecs on synthetic discs; chd_disc: every sector
# of RECVX_CHD against RECVX_ISO, and their read speed (skipped without them)
add_executable(test_chd tests/test_chd.c src/import/chd.c src/import/chd_iso.c src/host/fileio.c)
target_compile_options(test_chd PRIVATE -std=gnu11 -Wall)
target_include_directories(test_chd PRIVATE ${xxhash_SOURCE_DIR})
target_link_libraries(test_chd PRIVATE SDL3::SDL3 zstd_dec)
add_test(NAME chd COMMAND test_chd ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME chd_disc COMMAND test_chd ${CMAKE_CURRENT_BINARY_DIR} disc)
set_tests_properties(chd_disc PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 1200)
# chd_iso_disc: RECVX_CHD converted to an ISO (src/import/chd_iso.c) is RECVX_ISO byte for byte (a folder of its own, deleted after)
add_test(NAME chd_iso_disc COMMAND test_chd ${CMAKE_CURRENT_BINARY_DIR} iso)
set_tests_properties(chd_iso_disc PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 1200)

# our translations (src/host/tr_table.inc) against their languages' game fonts (src/host/glyphs.c): no missing letter
# ... and tr() reads them from the executable as the game does (src/host/tr.c: the same rows)
add_executable(test_lang tests/test_lang.c src/host/glyphs.c src/host/tr.c ${RECVX_RES})
add_test(NAME lang COMMAND test_lang)

# checked file reading (include/pc_parse.h): PRS against the game's decoder, crafted AFS tables, .cvxm
# models, DDS / PNG headers and BioRand start-kit scripts
add_executable(test_parsers tests/test_parsers.c src/host/parse.c src/net/coop_proto.c src/net/rdv_proto.c)
target_compile_options(test_parsers PRIVATE -std=gnu11)
target_link_libraries(test_parsers PRIVATE monocypher m)
add_test(NAME parsers COMMAND test_parsers)

# enemy variants (pc/src/host/variants.c): the built-in table, the mods/enemies.ini reader
add_executable(test_variants tests/test_variants.c src/host/variants.c src/host/actors.c src/host/fileio.c)
add_test(NAME variants COMMAND test_variants)
# the cutscene cast randomizer's picks (pc/src/host/cast.c): deterministic, never the model itself, distinct per room; the voice lines (voices.c)
# "Enemy Models" (pc/src/host/enemymdl.c): categories, choices, picks, recvx.ini keys
add_executable(test_emodel tests/test_emodel.c src/host/enemymdl.c src/host/actors.c)
add_test(NAME emodel COMMAND test_emodel)
add_executable(test_cast tests/test_cast.c src/host/cast.c src/host/actors.c src/host/voices.c src/net/coop_proto.c src/net/rdv_proto.c src/host/pc_math.c)
target_link_libraries(test_cast PRIVATE monocypher m)
add_test(NAME cast COMMAND test_cast)
# the model catalog (pc/src/host/catalog.h, docs/MODEL_CATALOG.md): the table, ID <-> chr with any imports; its export for the
# website (recvx-model-catalog) against the frozen list and the importers' tables (RECVX_TEST_MODS: and the imported models)
add_executable(test_catalog tests/test_catalog.c src/host/catalog.c src/host/cast.c src/host/actors.c src/host/voices.c src/net/coop_proto.c src/net/rdv_proto.c src/host/pc_math.c)
target_link_libraries(test_catalog PRIVATE monocypher m)
add_test(NAME catalog COMMAND test_catalog)
add_executable(recvx-model-catalog tools/model_catalog.c src/host/catalog.c src/host/actors.c)
if(Python3_FOUND)
    add_test(NAME catalog_list COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_catalog_list.py ${CMAKE_CROSSCOMPILING_EMULATOR} $<TARGET_FILE:recvx-model-catalog>)
endif()
# pc/tools/voice_curation.py (the voice tool's JSON -> voice_curation.inc) on a made-up file: flags, groups (lines said as one)
if(Python3_FOUND)
    add_test(NAME voice_curation COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_voice_curation.py)
    # recvx --voice-plan (cast_glue.c voice_plan_export): refused without a disc; with RECVX_ISO the JSON's shape and the joined sets said
    # as one line (seeds, casts; RECVX_TEST_MODS: with imports) (skipped otherwise)
    add_test(NAME voice_plan COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_voice_plan.py ${CMAKE_CROSSCOMPILING_EMULATOR} $<TARGET_FILE:recvx>)
    set_tests_properties(voice_plan PROPERTIES SKIP_RETURN_CODE 77)
    # ... against the game itself: a few scenes run headless with the cast and the voice lines on, each line as the plan has it
    add_test(NAME voice_plan_game COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_voice_plan_game.py ${CMAKE_CROSSCOMPILING_EMULATOR} $<TARGET_FILE:recvx>)
    set_tests_properties(voice_plan_game PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1200)
    # the new menu (src/host/menu_layout.c): every row it shows has a help line
    add_test(NAME menu_help COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_menu_help.py ${CMAKE_CURRENT_SOURCE_DIR})
    # ... and every text it shows is translated into every language (src/host/tr_table.inc)
    add_test(NAME menu_tr COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_menu_tr.py ${CMAKE_CURRENT_SOURCE_DIR})
    # the native BioRand's CVX map (pc/biorand/data/cvx_map.json, made by tools/biorand_cvx_map.py): its schema; and
    # against the disc (RECVX_ISO; skipped without): every exit of a door-randomized room claimed, every door, entrance
    # and item binding as the room files have it
    add_test(NAME cvx_map COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cvx_map.py ${CMAKE_CURRENT_SOURCE_DIR}/..)
    add_test(NAME cvx_map_disc COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cvx_map.py ${CMAKE_CURRENT_SOURCE_DIR}/.. disc)
    set_tests_properties(cvx_map_disc PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 900)
    # recomplauncher.json against the sources (options, recvx.ini keys, paths under {data}) and at the top of every
    # archive package.sh makes (made-up builds)
    if(NOT WIN32 AND NOT APPLE)   # (package.sh needs GNU tar)
        add_test(NAME launcher_manifest COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_launcher_manifest.py ${PROJECT_SOURCE_DIR})
    endif()
endif()
# the --dev object placer's file (pc/src/host/placer.c): written and read back
add_executable(test_placer tests/test_placer.c src/host/placer.c src/host/extras.c src/host/fileio.c src/host/pc_math.c)
target_link_libraries(test_placer PRIVATE m)
add_test(NAME placer COMMAND test_placer ${CMAKE_CURRENT_BINARY_DIR})
# the --dev cutscene log's list (pc/src/host/devcine.c): repeats, the oldest dropped, clear, text and export; the scene list's room reading
add_executable(test_devcine tests/test_devcine.c src/host/devcine.c src/host/fileio.c src/net/coop_proto.c src/net/rdv_proto.c)
target_link_libraries(test_devcine PRIVATE monocypher m)
add_test(NAME devcine COMMAND test_devcine ${CMAKE_CURRENT_BINARY_DIR})

# co-op networking (pc/src/net): a busy port, the port mapping started and stopped again
add_executable(test_net tests/test_net.c src/net/net.c src/net/portmap.c)
target_compile_options(test_net PRIVATE $<$<COMPILE_LANGUAGE:C>:-std=gnu11>)
target_link_libraries(test_net PRIVATE SDL3::SDL3 miniupnpc::miniupnpc natpmp $<$<BOOL:${WIN32}>:ws2_32>)
add_test(NAME net COMMAND test_net)

# update check (pc/src/net/update.h): the URL, the server's answer (status, body, junk), version comparison, each build's archive
add_executable(test_update tests/test_update.c)
add_test(NAME update COMMAND test_update ${PROJECT_SOURCE_DIR})   # (+ package.sh and CI name the same archives)

# BioRand CLI download (pc/src/net/biorand_dl.h): SHA-256 vectors, the release JSON scan, the URL allowlist;
# biorand_dl_install (Linux, curl and tar): the whole install from a made-up release over file://
add_executable(test_biorand_dl tests/test_biorand_dl.c src/net/biorand_dl.c src/net/sha256.c)
target_compile_options(test_biorand_dl PRIVATE -std=gnu11 -Wall)
target_compile_definitions(test_biorand_dl PRIVATE RECVX_TEST_OVERRIDES)   # (its made-up releases: also in a build without them)
target_link_libraries(test_biorand_dl PRIVATE SDL3::SDL3 $<$<BOOL:${WIN32}>:winhttp>)
add_test(NAME biorand_dl COMMAND test_biorand_dl)
# a BioRand pack from a ZIP (pc/src/host/biorand_zip.c, Android's Import BioRand Pack): made-up ZIPs imported and refused
add_executable(test_biorand_zip tests/test_biorand_zip.c src/host/biorand_zip.c src/import/chd.c src/host/fileio.c src/net/biorand_dl.c src/net/sha256.c)
target_compile_options(test_biorand_zip PRIVATE -std=gnu11 -Wall)
target_link_libraries(test_biorand_zip PRIVATE SDL3::SDL3 zstd_dec $<$<BOOL:${WIN32}>:winhttp>)
add_test(NAME biorand_zip COMMAND test_biorand_zip ${CMAKE_CURRENT_BINARY_DIR}/biorand_zip_test)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME biorand_dl_install COMMAND test_biorand_dl ${CMAKE_CURRENT_BINARY_DIR}/biorand_dl_test)
    set_tests_properties(biorand_dl_install PROPERTIES SKIP_RETURN_CODE 77)   # no curl or tar
endif()

# BioRand's CVX options (pc/src/host/biorand_opts.c): the golden seed strings, every row round-trips,
# malformed strings rejected, the item and enemy distributions, the ini key
add_executable(test_biorand_opts tests/test_biorand_opts.c src/host/biorand_opts.c)
target_compile_options(test_biorand_opts PRIVATE -std=gnu11 -Wall)
target_link_libraries(test_biorand_opts PRIVATE m)
add_test(NAME biorand_opts COMMAND test_biorand_opts)
# native BioRand (pc/biorand/core): the JSON reader (BOM, comments, trailing commas, refusals), fixed-point numbers, the
# canonical configuration, and the shipped option definition (pc/biorand/data/cvx_options.json) loads
add_executable(test_brn_config biorand/tests/test_brn_config.c biorand/core/brn_json.c biorand/core/brn_config.c biorand/core/brn_looks.c)
target_compile_options(test_brn_config PRIVATE -std=gnu11 -Wall -Wextra)
add_test(NAME brn_config COMMAND test_brn_config ${BRN_OPTIONS})
# its screen's logic (pc/src/host/brn_ui.c): every option on exactly one tab, the Simple view, the pairs, the item shares
# (the map's items), the profile files (names, broken and huge files)
add_executable(test_brn_ui tests/test_brn_ui.c src/host/brn_ui.c src/host/fileio.c biorand/core/brn_json.c biorand/core/brn_config.c biorand/core/brn_looks.c)
target_compile_options(test_brn_ui PRIVATE $<$<COMPILE_LANGUAGE:C>:-std=gnu11 -Wall -Wextra>)
set_target_properties(test_brn_ui PROPERTIES CXX_STANDARD 17)
target_link_libraries(test_brn_ui PRIVATE biorand_capi SDL3::SDL3)   # (the generator: what a run of its options holds)
add_test(NAME brn_ui COMMAND test_brn_ui ${BRN_OPTIONS} ${CMAKE_CURRENT_SOURCE_DIR}/biorand/data/cvx_map.json ${CMAKE_CURRENT_BINARY_DIR}/brn_ui_test ${BRN_PRESETS})
# which generated runs a GENERATE deletes (pc/src/host/brn.c keep_list, the module's brn_prune_runs): one a save names stays
# and plays although another generator version made it, one nothing needs goes, a damaged save deletes nothing
add_executable(test_brn_keep tests/test_brn_keep.c src/host/modpack.c src/host/savestore.c src/host/fileio.c)
target_include_directories(test_brn_keep PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/sdk ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(test_brn_keep PRIVATE $<$<COMPILE_LANGUAGE:C>:-std=gnu11 -Wall -Wno-format-truncation>)
set_target_properties(test_brn_keep PROPERTIES CXX_STANDARD 17)
target_link_libraries(test_brn_keep PRIVATE biorand_capi SDL3::SDL3)
add_test(NAME brn_keep COMMAND test_brn_keep ${CMAKE_CURRENT_BINARY_DIR}/brn_keep_test)
# BioRand's spoiler log (pc/src/host/spoiler.c): a made-up log's segments, keys, spots and start items; odd input
add_executable(test_spoiler tests/test_spoiler.c src/host/spoiler.c)
target_compile_options(test_spoiler PRIVATE -std=gnu11 -Wall)
add_test(NAME spoiler COMMAND test_spoiler)
# mod packs (pc/src/host/modpack.c): mod.ini parsing (malformed lines), the behaviours only while a game plays the pack,
# BioRand's legacy defaults, a hand-made [behaviours]-only pack, the ignore list
add_executable(test_modpack tests/test_modpack.c src/host/modpack.c src/host/fileio.c biorand/core/brn_looks.c)
target_compile_options(test_modpack PRIVATE -std=gnu11 -Wall)
target_link_libraries(test_modpack PRIVATE SDL3::SDL3)
add_test(NAME modpack COMMAND test_modpack ${CMAKE_CURRENT_BINARY_DIR}/modpack_test)
# WHAT'S NEW's lines (pc/src/host/changelog.c): a made-up changelog and the real one, nothing the game's font cannot draw
add_executable(test_recommend tests/test_recommend.c src/host/recommend.c)
target_compile_options(test_recommend PRIVATE -std=gnu11 -Wall)
target_link_libraries(test_recommend PRIVATE m)
add_test(NAME recommend COMMAND test_recommend)   # first-start detection: existing installs untouched, launcher keys kept (recommend.h)
if(NOT WIN32)   # the same with the game (RECVX_ISO; skipped without): 64 existing recvx.ini byte for byte, the benchmark's save folder too
    add_test(NAME recommend_check COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/recommend_check.sh $<TARGET_FILE_DIR:recvx>)
    set_tests_properties(recommend_check PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 1800)
    # recvx.key (an older recvx.ini's two secrets moved out, mode 600) and the crash report without the user's folders
    add_test(NAME privacy_check COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/privacy_check.sh $<TARGET_FILE_DIR:recvx>)
    set_tests_properties(privacy_check PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 900)
    # the crashes found by the playtests with a random player (tools/playtest.py), as short scripted games
    add_test(NAME crash_cases COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tools/crash_cases_check.sh ${CMAKE_CURRENT_BINARY_DIR}/crash_cases)
    set_tests_properties(crash_cases PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 600 ENVIRONMENT RECVX_BIN=$<TARGET_FILE:recvx>)
    # the touch controls on a document read page by page and on a close-up that waits for cancel (docs/ANDROID.md)
    add_test(NAME touch_doc_check COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tools/touch_doc_check.sh)
    set_tests_properties(touch_doc_check PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 600
                         ENVIRONMENT "RECVX_BIN=$<TARGET_FILE:recvx>")
    # the touch controls' aim button as a toggle: on and off, changed weapons, and every moment that lets go of it (docs/ANDROID.md)
    add_test(NAME touch_aim_check COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tools/touch_aim_check.sh)
    set_tests_properties(touch_aim_check PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 600
                         ENVIRONMENT "RECVX_BIN=$<TARGET_FILE:recvx>")
    # a full analog stick (which runs) turns the statue of 0/15 and pushes a box, and so does Classic's run button (modern_glue.c push_pad)
    add_test(NAME push_check COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tools/push_check.sh)
    set_tests_properties(push_check PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 600
                         ENVIRONMENT "RECVX_BIN=$<TARGET_FILE:recvx>")
    # a room's background SE starts although the room before still faded its own out (sdfunc.c PcStopFadingBgSe):
    # Chris's airport office -> submarine dock, the palace passage's stairs -> the residence's front garden
    add_test(NAME room_ambience_check COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/room_ambience_check.sh $<TARGET_FILE_DIR:recvx>)
    set_tests_properties(room_ambience_check PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 1200)
    # where an HD pack is found: beside the program, and under RecompLauncher (its data folder, else beside the program)
    add_test(NAME hd_pack_dir_check COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/hd_pack_dir_check.sh $<TARGET_FILE_DIR:recvx>)
    set_tests_properties(hd_pack_dir_check PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 900)
endif()
add_executable(test_changelog tests/test_changelog.c src/host/changelog.c)
target_compile_options(test_changelog PRIVATE -std=gnu11 -Wall)
add_test(NAME changelog COMMAND test_changelog ${PROJECT_SOURCE_DIR}/CHANGELOG.md ${PROJECT_VERSION})   # (+ the version's section)

# co-op packets (pc/src/net/coop_proto.c): malformed events of every type, transfers, the event
# ring, the join code, world event actions, and a fuzz loop
add_executable(test_coop tests/test_coop.c src/net/coop_proto.c src/net/rdv_proto.c)
target_compile_options(test_coop PRIVATE -std=gnu11)
target_link_libraries(test_coop PRIVATE monocypher m)
add_test(NAME coop COMMAND test_coop)
add_test(NAME coop_playout COMMAND test_coop playout)   # the enemy playout on synthetic jitter, loss, drift, stall traces

# UTF-8 file paths and replace-on-rename saving (pc/src/host/fileio.c)
add_executable(test_fileio tests/test_fileio.c src/host/fileio.c)
target_compile_options(test_fileio PRIVATE -std=gnu11)
add_test(NAME fileio COMMAND test_fileio)

# native save files (pc/src/host/savestore.c)
add_executable(test_savestore tests/test_savestore.c src/host/savestore.c src/host/fileio.c)
target_compile_options(test_savestore PRIVATE -std=gnu11)
target_link_libraries(test_savestore PRIVATE SDL3::SDL3)
add_test(NAME savestore COMMAND test_savestore)
# review 8 batch E: Memory Card mode saves through a temporary file (pc/src/ps2/mc.c): killed mid-save, a failed write,
# a save naming no room
if(NOT WIN32 AND NOT ANDROID)
    add_executable(test_mc tests/test_mc.c src/ps2/mc.c src/host/savestore.c src/host/fileio.c)
    target_include_directories(test_mc PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/sdk ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_options(test_mc PRIVATE -std=gnu11)
    target_link_libraries(test_mc PRIVATE SDL3::SDL3)
    add_test(NAME mc COMMAND test_mc ${CMAKE_CURRENT_BINARY_DIR}/mc_test)
endif()

# co-op server protocol and server core (src/net/rdv_proto.c, server/server.c): messages, malformed
# input and fuzz, the end-to-end encryption, room codes (unique, collisions, grace period), hijacks,
# CREATE retries, passwords, relay limits
add_executable(test_rdv tests/test_rdv.c)
target_compile_options(test_rdv PRIVATE -std=gnu11)
target_link_libraries(test_rdv PRIVATE recvx_server_core)
target_compile_definitions(test_rdv PRIVATE RECVX_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
add_test(NAME rdv COMMAND test_rdv)
# the rendezvous client state machine against the server core on a fake network (deterministic)
add_executable(test_rdv_client tests/test_rdv_client.c src/net/rendezvous.c)
target_compile_options(test_rdv_client PRIVATE -std=gnu11)
target_link_libraries(test_rdv_client PRIVATE recvx_server_core)
if(WIN32)
    target_link_libraries(test_rdv_client PRIVATE ws2_32)
endif()
add_test(NAME rdv_client COMMAND test_rdv_client)
# the hub client (src/net/hub_client.c, docs/HUB.md) against an in-test hub on a fake network and clock: hub_client
# (loss, reorder, duplicates, hub restart, NAT rebinding, stale session, version mismatch, hostile values),
# hub_handoff (two clients: join request and invite end to end, a tampering hub)
add_executable(test_hub_client tests/test_hub_client.c src/net/hub_client.c)
target_compile_options(test_hub_client PRIVATE -std=gnu11)
target_link_libraries(test_hub_client PRIVATE recvx_hub_core m)   # (the honest paths run against the real hub core)
if(WIN32)
    target_link_libraries(test_hub_client PRIVATE ws2_32)
endif()
add_test(NAME hub_client COMMAND test_hub_client)
add_test(NAME hub_handoff COMMAND test_hub_client handoff)
# hub_privacy (docs/HUB.md 5.2b): three clients with the real hub core; nothing the hub sends to one carries another's
# address (every sealed frame's plaintext and every unsealed datagram scanned), and no datagram goes between clients
add_test(NAME hub_privacy COMMAND test_hub_client privacy)
# hub_sandbox (docs/HUB.md 5.2): the hub's sandbox rules in game, each tried and refused, the save folder unchanged,
# back into the hub after a game from it; a local recvx-hub in a namespace and the disc (RECVX_ISO; skipped without)
if(TARGET recvx-hub)
    add_test(NAME hub_sandbox COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/hub_sandbox_check.sh $<TARGET_FILE_DIR:recvx>)
    # (alone: ten headless games with a hub and fakes, which ran late under a parallel ctest's load; its games end at a
    #  frame, not by the clock, so the time limit is only a net)
    set_tests_properties(hub_sandbox PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 2400 RUN_SERIAL TRUE)
    # hub_walk (docs/HUB.md 6.4): the hall's walkable floor against its bounds: walks that must get where the floor lets
    # them (no invisible wall) and never be put back on a spawn point (no walkable spot outside hub_hall.h's boxes)
    add_test(NAME hub_walk COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/hub_walk_check.sh $<TARGET_FILE_DIR:recvx>)
    set_tests_properties(hub_walk PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 1200 RUN_SERIAL TRUE)
    # hub_locker (HUB.md 5.14): the locker's 3D picker; browsing announces nothing, a confirmed look once, cancel nothing,
    # MODEL at most once in 3 s
    add_test(NAME hub_locker COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/hub_locker_check.sh $<TARGET_FILE_DIR:recvx>)
    set_tests_properties(hub_locker PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 1200 RUN_SERIAL TRUE)
endif()
# hub_check (docs/HUB.md 7.2 M4): join requests, invites, declines, timeouts, the re-handoff, the way back into the hub,
# the listing and the IP privacy end to end: two games per case with a local recvx-hub and recvx-server in a namespace
if(TARGET recvx-hub AND TARGET recvx-server)
    add_test(NAME hub_check COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/hub_check.sh $<TARGET_FILE_DIR:recvx>)
    set_tests_properties(hub_check PROPERTIES SKIP_RETURN_CODE 77 LABELS disc TIMEOUT 2400 RUN_SERIAL TRUE)
endif()
# fuzzing under AddressSanitizer + UBSan: parser, server and client state machines (Linux, GCC/Clang)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(RDV_SAN -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -U_FORTIFY_SOURCE)   # (its checked calls would hide the overflow from ASan)
    add_executable(fuzz_rdv tests/fuzz_rdv.c src/net/rendezvous.c ${CMAKE_CURRENT_SOURCE_DIR}/server/server.c
                   ${CMAKE_CURRENT_SOURCE_DIR}/server/config.c src/net/rdv_proto.c)
    target_compile_options(fuzz_rdv PRIVATE -std=gnu11 -O1 -g ${RDV_SAN})
    target_link_options(fuzz_rdv PRIVATE ${RDV_SAN})
    target_link_libraries(fuzz_rdv PRIVATE monocypher)
    add_test(NAME rdv_fuzz COMMAND fuzz_rdv 300000)
    # coop_proto.c's receive side (review 8): 3M mutated datagrams, a few seconds
    add_executable(fuzz_coop tests/fuzz_coop.c src/net/coop_proto.c src/net/rdv_proto.c)
    target_compile_options(fuzz_coop PRIVATE -std=gnu11 -O1 -g ${RDV_SAN})
    target_link_options(fuzz_coop PRIVATE ${RDV_SAN})
    target_link_libraries(fuzz_coop PRIVATE monocypher m)
    add_test(NAME coop_fuzz COMMAND fuzz_coop 3000000)
endif()
# file parsers and data-sized copies under AddressSanitizer + UBSan (review 8 batch B; ctest -L fuzz): hand-built
# regressions, then a fixed number of mutations of synthetic seeds (Linux, GCC/Clang). movie_fuzz_disc mutates
# MV_004.PSS from RECVX_ISO (77 without)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(PARSE_SAN -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -U_FORTIFY_SOURCE)   # (its checked calls would hide the overflow from ASan)
    set(PARSE_CFLAGS -std=gnu11 -fno-strict-aliasing -fwrapv ${RECVX_FP_FLAGS})   # the game's semantics (signed char on arm64, wrapping shifts in bcdec)
    add_executable(fuzz_movie tests/fuzz_movie.c src/movie/mpeg2.c src/movie/pss.c src/host/pc_math.c)
    target_compile_options(fuzz_movie PRIVATE ${PARSE_CFLAGS} -O1 -g ${PARSE_SAN})
    target_link_options(fuzz_movie PRIVATE ${PARSE_SAN})
    target_link_libraries(fuzz_movie PRIVATE m)
    add_test(NAME movie_fuzz COMMAND fuzz_movie 10000)
    add_test(NAME movie_fuzz_disc COMMAND fuzz_movie 20 disc)
    set_tests_properties(movie_fuzz movie_fuzz_disc PROPERTIES LABELS fuzz)
    set_tests_properties(movie_fuzz_disc PROPERTIES SKIP_RETURN_CODE 77 LABELS "fuzz;disc")
    add_executable(test_ps2_bounds tests/test_ps2_bounds.c)   # (vif.c xgkick, sif.c IOP copies: sizes from data)
    target_include_directories(test_ps2_bounds PRIVATE src src/ps2 include include/sdk)
    target_compile_options(test_ps2_bounds PRIVATE ${PARSE_CFLAGS} -g ${PARSE_SAN})
    target_link_options(test_ps2_bounds PRIVATE ${PARSE_SAN})
    add_test(NAME ps2_bounds COMMAND test_ps2_bounds)
    add_executable(fuzz_parsers tests/fuzz_parsers.c src/import/impmodel.c src/import/gdrom.c src/import/chd.c src/import/dc.c src/import/ob2.c
                   src/import/uc.c src/import/dsc.c src/import/dsc_voice.c src/import/rvz.c src/import/import.c src/import/lang.c
                   src/host/glyphs.c src/host/actors.c src/host/fileio.c src/host/parse.c src/host/pc_math.c src/host/biorand_zip.c
                   src/net/biorand_dl.c src/net/sha256.c)   # (uc_voice.c: #included, its BRSTM reader is static)
    target_compile_options(fuzz_parsers PRIVATE ${PARSE_CFLAGS} -O1 -g ${PARSE_SAN})
    target_link_options(fuzz_parsers PRIVATE ${PARSE_SAN})
    target_link_libraries(fuzz_parsers PRIVATE SDL3::SDL3 zstd_dec m)
    foreach(t chd:20000 chddisc:20000 inflate:200000 brstm:200000 cvxm:200000 zip:20000)
        string(REPLACE ":" ";" t ${t})
        list(GET t 0 name)
        list(GET t 1 iters)
        add_test(NAME ${name}_fuzz COMMAND fuzz_parsers ${name} ${iters} ${CMAKE_CURRENT_BINARY_DIR})
        set_tests_properties(${name}_fuzz PROPERTIES LABELS fuzz)
    endforeach()
    add_executable(fuzz_dds tests/fuzz_dds.c src/host/parse.c)   # (hdpack.c #included, GL stubbed)
    target_include_directories(fuzz_dds PRIVATE ${xxhash_SOURCE_DIR} ${bcdec_SOURCE_DIR} include/sdk)
    target_compile_options(fuzz_dds PRIVATE ${PARSE_CFLAGS} -O1 -g ${PARSE_SAN})
    target_link_options(fuzz_dds PRIVATE ${PARSE_SAN})
    target_link_libraries(fuzz_dds PRIVATE SDL3::SDL3)
    add_test(NAME dds_fuzz COMMAND fuzz_dds 1000)
    set_tests_properties(dds_fuzz PROPERTIES LABELS fuzz)
    # room files (parse.c pc_room_check) against a loader that reads them as the game does, with the game's array
    # sizes; room_fuzz_disc: every room of RECVX_ISO must pass, then mutations of them (77 without). The spoiler log
    add_executable(fuzz_room tests/fuzz_room.c src/host/parse.c)
    add_executable(fuzz_spoiler tests/fuzz_spoiler.c src/host/spoiler.c)
    foreach(t fuzz_room fuzz_spoiler)
        target_compile_options(${t} PRIVATE ${PARSE_CFLAGS} -O1 -g ${PARSE_SAN})
        target_link_options(${t} PRIVATE ${PARSE_SAN})
    endforeach()
    add_test(NAME room_fuzz COMMAND fuzz_room 300000)
    add_test(NAME room_fuzz_disc COMMAND fuzz_room 300 disc)
    add_test(NAME spoiler_fuzz COMMAND fuzz_spoiler 10000)
    set_tests_properties(room_fuzz spoiler_fuzz PROPERTIES LABELS fuzz)
    set_tests_properties(room_fuzz_disc PROPERTIES SKIP_RETURN_CODE 77 LABELS "fuzz;disc")
endif()

# ---------------------------------------------------------------- licence texts, SDL's Java, the Python tool tests
# The licence texts of everything recvx links statically (THIRD_PARTY_NOTICES.md), from the fetched sources and
# pc/licenses/: build/licenses/, which pc/tools/package.sh ships as licenses/; the Android build points this at the
# APK's assets (android/app/build.gradle). ctest licenses: every FetchContent dependency has its text here.
include(${PROJECT_SOURCE_DIR}/cmake/licenses.cmake)
set(RECVX_LICENSES_DIR "${CMAKE_BINARY_DIR}/licenses" CACHE PATH "where the build puts the licence texts")
FetchContent_GetProperties(monocypher)   # (declared in server/)
set(RECVX_LICENSES
    recvx-decomp ${DECOMP}/LICENSE
    imgui ${imgui_SOURCE_DIR}/LICENSE.txt
    miniupnpc ${miniupnpc_SOURCE_DIR}/miniupnpc/LICENSE
    libnatpmp ${libnatpmp_SOURCE_DIR}/LICENSE
    monocypher ${monocypher_SOURCE_DIR}/LICENCE.md
    zstd ${zstd_SOURCE_DIR}/LICENSE
    xxhash ${xxhash_SOURCE_DIR}/LICENSE
    bcdec ${bcdec_SOURCE_DIR}/LICENSE
    SMAA ${CMAKE_CURRENT_SOURCE_DIR}/licenses/SMAA.txt
    BioRand ${CMAKE_CURRENT_SOURCE_DIR}/licenses/BioRand.txt
    BioRand-common ${CMAKE_CURRENT_SOURCE_DIR}/biorand/routing/LICENSE
    Arm-optimized-routines ${CMAKE_CURRENT_SOURCE_DIR}/licenses/Arm-optimized-routines.txt)
if(RECVX_VENDORED_SDL)   # SDL and what it bundles under a licence of its own
    list(APPEND RECVX_LICENSES SDL3 ${sdl3_SOURCE_DIR}/LICENSE.txt SDL3-yuv2rgb ${sdl3_SOURCE_DIR}/src/video/yuv2rgb/LICENSE)
    if(SDL_HIDAPI)
        list(APPEND RECVX_LICENSES SDL3-hidapi ${sdl3_SOURCE_DIR}/src/hidapi/LICENSE.txt
                                   SDL3-hidapi-bsd ${sdl3_SOURCE_DIR}/src/hidapi/LICENSE-bsd.txt)
    endif()
endif()
if(WIN32)   # -static: mingw-w64's runtime and winpthreads are in the exe (libstdc++, libgcc: GCC's runtime exception)
    list(APPEND RECVX_LICENSES winpthreads ${CMAKE_CURRENT_SOURCE_DIR}/licenses/winpthreads.txt
                               mingw-w64-runtime ${CMAKE_CURRENT_SOURCE_DIR}/licenses/mingw-w64-runtime.txt)
endif()
recvx_licenses(recvx "${RECVX_LICENSES_DIR}" ${RECVX_LICENSES})
if(RECVX_VENDORED_SDL)
    if(Python3_FOUND)
        add_test(NAME licenses COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_licenses.py ${PROJECT_SOURCE_DIR} ${RECVX_LICENSES_DIR})
    endif()
    # SDL's Java in android/ against this SDL: the version (SDLActivity refuses a mismatch) and our recvx: lines. The
    # Android build stops on a mismatch, ctest sdl_java reports it on every build
    set(SDL_SRC ${sdl3_SOURCE_DIR})
    if(ANDROID)
        include(${PROJECT_SOURCE_DIR}/cmake/sdl_java_check.cmake)
    endif()
    add_test(NAME sdl_java COMMAND ${CMAKE_COMMAND} -DSDL_SRC=${SDL_SRC} -P ${PROJECT_SOURCE_DIR}/cmake/sdl_java_check.cmake)
endif()
# the map tools' own tests (pc/tools, pc/tools/re4; no disc). re4's need numpy and Pillow
if(Python3_FOUND)
    add_test(NAME tools_py COMMAND ${Python3_EXECUTABLE} -m unittest discover -s pc/tools -p "test_*.py" WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
    execute_process(COMMAND ${Python3_EXECUTABLE} -c "import numpy, PIL" RESULT_VARIABLE _np OUTPUT_QUIET ERROR_QUIET)
    if(_np EQUAL 0)
        add_test(NAME tools_re4 COMMAND ${Python3_EXECUTABLE} -m unittest discover -s pc/tools/re4 -p "test_*.py" WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
    else()
        message(STATUS "ctest tools_re4 left out: no numpy or Pillow for ${Python3_EXECUTABLE}")
    endif()
endif()
