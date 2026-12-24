# recvx-hub: the co-op hub server (docs/HUB.md). No game, no SDL, no disc.
# Part of the game's build (pc/CMakeLists.txt adds it after pc/server), or on its own for a server machine:
#   cmake -S pc/hub -B build-hub -DCMAKE_BUILD_TYPE=Release && cmake --build build-hub
cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0135)   # Monocypher is a commit archive: its files dated when extracted
    cmake_policy(SET CMP0135 NEW)
endif()
if(NOT DEFINED PROJECT_NAME)
    # standalone: the release version of the top-level CMakeLists.txt
    file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/../../CMakeLists.txt _v REGEX "^project\\(recvx_pc VERSION")
    string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" _v "${_v}")
    project(recvx_hub VERSION ${_v} LANGUAGES C)
    enable_testing()
    include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/version.cmake)
    include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/hardening.cmake)
endif()

# Monocypher: the same pin as pc/server (declared there when this is part of the game's build)
if(NOT TARGET monocypher)
    include(FetchContent)
    FetchContent_Declare(monocypher URL https://github.com/LoupVaillant/Monocypher/archive/ab2b16dd619ad5f6979a4fbe69cfa324a6fcc35f.tar.gz   # 4.0.3
                         URL_HASH SHA256=60dda1114a817826a0c753275190968e1b4a2d9f7e31e3d6daa09272c4746f5f)
    FetchContent_MakeAvailable(monocypher)
    add_library(monocypher STATIC ${monocypher_SOURCE_DIR}/src/monocypher.c)
    target_include_directories(monocypher PUBLIC ${monocypher_SOURCE_DIR}/src)
    target_compile_options(monocypher PRIVATE -O2)
endif()

# the wire code the hub shares with the game (pure functions)
set(HUB_PROTO ${CMAKE_CURRENT_SOURCE_DIR}/../src/net/hub_proto.c ${CMAKE_CURRENT_SOURCE_DIR}/../src/net/rdv_proto.c)
add_library(recvx_hub_proto STATIC ${HUB_PROTO})
target_compile_options(recvx_hub_proto PRIVATE -std=gnu11 -Wall)
target_link_libraries(recvx_hub_proto PUBLIC monocypher)

# ctest hub: every message round trip and exact-size refusal, handshake, IDs, cards, handoff
add_executable(test_hub ${CMAKE_CURRENT_SOURCE_DIR}/../tests/test_hub.c)
target_compile_options(test_hub PRIVATE -std=gnu11 -Wall)
target_link_libraries(test_hub PRIVATE recvx_hub_proto)
add_test(NAME hub COMMAND test_hub)

# the core: no sockets, no clock, no files (main.c and the tests feed it)
add_library(recvx_hub_core STATIC hub_server.c config.c)
target_compile_options(recvx_hub_core PRIVATE -std=gnu11 -Wall)
target_link_libraries(recvx_hub_core PUBLIC recvx_hub_proto)

# ctest hub, second half (test_hub_server.c): the core on a fake network and clock (handshake, halls,
# interest, list, proposals, moderation, budgets, config, metrics, log privacy)
target_sources(test_hub PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../tests/test_hub_server.c)
target_link_libraries(test_hub PRIVATE recvx_hub_core)
target_compile_definitions(test_hub PRIVATE HUB_EXAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/recvx-hub.conf.example")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    option(RECVX_HUB_STATIC "Link recvx-hub statically" ON)
    add_executable(recvx-hub main.c)
    set_property(SOURCE main.c APPEND PROPERTY COMPILE_DEFINITIONS "RECVX_VERSION=\"${RECVX_VERSION}\"" "RECVX_RELEASE=\"${PROJECT_VERSION}\"")
    target_compile_options(recvx-hub PRIVATE -std=gnu11 -Wall)
    target_link_libraries(recvx-hub PRIVATE recvx_hub_core)
    if(RECVX_HUB_STATIC)
        recvx_static(recvx-hub)   # (a static PIE: cmake/hardening.cmake)
    endif()
    # the licence texts of what it links statically: build-hub/licenses/ (as recvx-server)
    include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/licenses.cmake)
    include(CheckSymbolExists)
    check_symbol_exists(__GLIBC__ features.h RECVX_HUB_GLIBC)
    FetchContent_GetProperties(monocypher)
    set(_hlic monocypher ${monocypher_SOURCE_DIR}/LICENCE.md)
    if(RECVX_HUB_STATIC AND RECVX_HUB_GLIBC)
        list(APPEND _hlic glibc-COPYING.LIB ${CMAKE_CURRENT_SOURCE_DIR}/../licenses/glibc-COPYING.LIB.txt
                          glibc-LICENSES ${CMAKE_CURRENT_SOURCE_DIR}/../licenses/glibc-LICENSES.txt)
    endif()
    recvx_licenses(recvx-hub ${CMAKE_CURRENT_BINARY_DIR}/licenses ${_hlic})

    # recvx-hub-client: status, status-json, oper, hello (health check), load N (the load test's fake players)
    add_executable(recvx-hub-client client.c)
    target_compile_options(recvx-hub-client PRIVATE -std=gnu11 -Wall)
    target_link_libraries(recvx-hub-client PRIVATE recvx_hub_proto m)

    # ctest hub_load: a local recvx-hub and 200 fake players at 15 Hz in 7 halls for 5 minutes, in a
    # rootless network namespace (unshare -rn): no session lost, CPU < 10 % of a core, RSS < 32 MB,
    # end-to-end pose age p99 < 100 ms, no drops (HUB_LOAD_SECS shortens it; skipped without namespaces)
    add_test(NAME hub_load COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/test_load.sh $<TARGET_FILE_DIR:recvx-hub>)
    set_tests_properties(hub_load PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    # ctest hub_cli: the binaries end to end: a key made at the first start (0600), refused with a readable
    # key, the example config, STATUS/status-json/OPER over localhost, the ban file written atomically
    add_test(NAME hub_cli COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/test_cli.sh $<TARGET_FILE_DIR:recvx-hub> ${CMAKE_CURRENT_SOURCE_DIR})
    set_tests_properties(hub_cli PROPERTIES SKIP_RETURN_CODE 77)

    # ctest hub_fuzz: hub_parse and the core under AddressSanitizer + UBSan, both directions (300,000 inputs)
    set(HUB_SAN -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -U_FORTIFY_SOURCE)
    add_executable(fuzz_hub ${CMAKE_CURRENT_SOURCE_DIR}/../tests/fuzz_hub.c hub_server.c config.c ${HUB_PROTO})
    target_compile_options(fuzz_hub PRIVATE -std=gnu11 -O1 -g ${HUB_SAN})
    target_link_options(fuzz_hub PRIVATE ${HUB_SAN})
    target_link_libraries(fuzz_hub PRIVATE monocypher)
    add_test(NAME hub_fuzz COMMAND fuzz_hub 300000)
    set_tests_properties(hub_fuzz PROPERTIES LABELS fuzz)
    # ctest hub_sim: the core's bookkeeping under 240 simulated clients doing everything at once (ASan + UBSan, ~10 s)
    add_executable(sim_hub ${CMAKE_CURRENT_SOURCE_DIR}/../tests/sim_hub.c config.c ${HUB_PROTO})
    target_compile_options(sim_hub PRIVATE -std=gnu11 -O1 -g ${HUB_SAN})
    target_link_options(sim_hub PRIVATE ${HUB_SAN})
    target_link_libraries(sim_hub PRIVATE monocypher m)
    add_test(NAME hub_sim COMMAND sim_hub 300000)
    set_tests_properties(hub_sim PROPERTIES LABELS fuzz)
endif()
