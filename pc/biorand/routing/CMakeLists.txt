# BioRand key routing (biorand_routing): a standalone C++17 library, the port of BioRand common's Routing module
# (graph.h). Depends on nothing in the port (no port headers, no SDL); biorand_gen (../CMakeLists.txt) links it.
# Its test: ctest -R biorand_routing (the golden digests in tests/test_determinism.cpp prove equal output on every
# platform).
add_library(biorand_routing STATIC graph.cpp route_finder.cpp route_solver.cpp)
target_include_directories(biorand_routing PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(biorand_routing PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_compile_options(biorand_routing PRIVATE -Wall -Wextra)

add_executable(test_biorand_routing tests/main.cpp tests/test_routing.cpp tests/test_route_solving.cpp
    tests/test_routing_examples.cpp tests/test_determinism.cpp)
target_link_libraries(test_biorand_routing PRIVATE biorand_routing)
set_target_properties(test_biorand_routing PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_compile_options(test_biorand_routing PRIVATE -Wall)
target_compile_definitions(test_biorand_routing PRIVATE BIORAND_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
add_test(NAME biorand_routing COMMAND test_biorand_routing)
