# Native BioRand (docs/BIORAND_INGAME.md "Native BioRand"):
#   biorand_routing   routing/: the key route finder (standalone, its own CMakeLists)
#   biorand_gen       core/ (game-independent: JSON, configuration, RNG, log, decisions, the pipeline) + cvx/ (the disc,
#                     the mod folder) + capi.cpp; static, position-independent; C++17, integer only
#   recvx_biorand     the module the game loads at runtime (host/brn.c): librecvx_biorand.so, recvx_biorand.dll; its own
#                     copy of the C++ runtime, nothing exported but capi.h, so it never sits in the i686 image's window
#   recvx-biorand     the standalone tool: disc + seed + config -> a run folder (tool/main.cpp), the same code linked in
add_subdirectory(routing)
set_target_properties(biorand_routing PROPERTIES POSITION_INDEPENDENT_CODE ON)   # (also in the module)

# the option definition and the CVX map, embedded as bytes (written only when they changed; a change configures again)
foreach(f brn_options:cvx_options.json cvx_map:cvx_map.json)
    string(REPLACE ":" ";" f ${f})
    list(GET f 0 inc)
    list(GET f 1 json)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/${json})
    file(READ ${CMAKE_CURRENT_SOURCE_DIR}/data/${json} hex HEX)
    string(REGEX REPLACE "(..)" "0x\\1," hex "${hex}")
    file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/${inc}.inc CONTENT "${hex}0x00\n")
endforeach()

set(BRN_CXX CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON
            C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
add_library(biorand_gen STATIC core/brn_json.c core/brn_config.c core/gen_log.cpp core/mod_builder.cpp
            core/classic_randomizer.cpp cvx/disc.cpp cvx/mod_writer.cpp ../src/host/parse.c)
set_target_properties(biorand_gen PROPERTIES ${BRN_CXX})
target_include_directories(biorand_gen PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core ${CMAKE_CURRENT_SOURCE_DIR}/../include)
target_link_libraries(biorand_gen PUBLIC biorand_routing)
target_compile_options(biorand_gen PRIVATE -fsigned-char -Wall)   # (char as on every other platform: the JSON reader)
# capi.cpp, compiled into each of the module, the tool and the test (in the module only, its functions are exported)
add_library(biorand_capi INTERFACE)
target_sources(biorand_capi INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/capi.cpp)
target_include_directories(biorand_capi INTERFACE ${CMAKE_CURRENT_BINARY_DIR}/gen)
target_compile_definitions(biorand_capi INTERFACE "RECVX_VERSION=\"${RECVX_VERSION}\"")
target_link_libraries(biorand_capi INTERFACE biorand_gen)

# the module: libstdc++/libgcc (Linux, Windows; Android: c++_static) inside and hidden, only capi.h exported
add_library(recvx_biorand SHARED $<$<TARGET_EXISTS:glibc_compat>:$<TARGET_OBJECTS:glibc_compat>>)
target_link_libraries(recvx_biorand PRIVATE biorand_capi)
set_target_properties(recvx_biorand PROPERTIES ${BRN_CXX})
target_compile_definitions(recvx_biorand PRIVATE BRN_BUILDING_MODULE)
target_compile_options(recvx_biorand PRIVATE -fsigned-char -Wall)
if(WIN32)
    target_link_options(recvx_biorand PRIVATE -static)
    set_target_properties(recvx_biorand PROPERTIES PREFIX "")   # recvx_biorand.dll
else()
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/recvx_biorand.map "{ global: brn_*; local: *; };\n")   # (also glibc_compat's)
    target_link_options(recvx_biorand PRIVATE -Wl,--exclude-libs,ALL -Wl,--version-script=${CMAKE_CURRENT_BINARY_DIR}/recvx_biorand.map)
    if(NOT ANDROID)
        target_link_options(recvx_biorand PRIVATE -static-libgcc -static-libstdc++)
    else()
        target_link_options(recvx_biorand PRIVATE -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384)
    endif()
endif()
if(NOT ANDROID)   # next to the game (Android: where the app's build wants it)
    set_target_properties(recvx_biorand PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/..
                          RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/..)
endif()

if(NOT ANDROID)
    add_executable(recvx-biorand tool/main.cpp ../src/import/chd.c ../src/host/fileio.c
                   $<$<TARGET_EXISTS:glibc_compat>:$<TARGET_OBJECTS:glibc_compat>>)
    set_target_properties(recvx-biorand PROPERTIES ${BRN_CXX} RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/..)
    target_compile_options(recvx-biorand PRIVATE -Wall $<$<COMPILE_LANGUAGE:C>:-std=gnu11>)
    target_link_libraries(recvx-biorand PRIVATE biorand_capi zstd_dec)
    target_compile_options(recvx-biorand PRIVATE -fsigned-char)
    if(WIN32)
        target_link_options(recvx-biorand PRIVATE -static)
    else()
        target_link_options(recvx-biorand PRIVATE -static-libgcc -static-libstdc++)
    endif()

    # the generator's tests (no disc): golden run.json digests, retries, cancel, the mod folder, pruning
    add_executable(test_biorand_gen tests/test_biorand_gen.cpp)
    set_target_properties(test_biorand_gen PROPERTIES ${BRN_CXX})
    target_link_libraries(test_biorand_gen PRIVATE biorand_capi)
    target_compile_options(test_biorand_gen PRIVATE -Wall)
    add_test(NAME biorand_golden COMMAND test_biorand_gen ${CMAKE_CURRENT_BINARY_DIR}/gen_test)
    # the tool: exit codes, the failure's log (a missing disc image); with RECVX_ISO a vanilla-equivalent run from the disc
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND)
        add_test(NAME biorand_tool COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_biorand_tool.py
                 $<TARGET_FILE:recvx-biorand> ${CMAKE_CURRENT_BINARY_DIR}/tool_test ${CMAKE_CROSSCOMPILING_EMULATOR})
        set_tests_properties(biorand_tool PROPERTIES TIMEOUT 300)
        # no float, double, <random>, unordered containers, clocks or std::hash in decision code (plan §3.6)
        add_test(NAME biorand_lint COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_biorand_lint.py ${CMAKE_CURRENT_SOURCE_DIR})
    endif()
endif()
