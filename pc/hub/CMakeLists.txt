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
endif()

# Monocypher: the same pin as pc/server (declared there when this is part of the game's build)
if(NOT TARGET monocypher)
    include(FetchContent)
    FetchContent_Declare(monocypher URL https://github.com/LoupVaillant/Monocypher/archive/0d85f98c9d9b0227e42cf795cb527dff372b40a4.tar.gz   # 4.0.2
                         URL_HASH SHA256=7339f8a4729d5339ad6df61ba11937f8d5d163ba5a49edf5fdf3d8717b73d1a9)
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
