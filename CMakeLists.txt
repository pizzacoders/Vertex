cmake_minimum_required(VERSION 3.16)
project(VertexOpenCode VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(CURL REQUIRED)
find_package(Threads REQUIRED)

include_directories(${CMAKE_SOURCE_DIR}/include)
include_directories(${CMAKE_SOURCE_DIR}/include/third_party)

add_library(vertex_core
    src/key_pool.cpp
    src/llm_client.cpp
    src/tools.cpp
    src/agent_loop.cpp
)

target_link_libraries(vertex_core PUBLIC
    CURL::libcurl
    Threads::Threads
)

add_executable(vertex
    src/main.cpp
)

target_link_libraries(vertex PRIVATE vertex_core)

# Tests
enable_testing()
add_executable(test_key_pool
    tests/test_key_pool.cpp
)
target_link_libraries(test_key_pool PRIVATE vertex_core)
add_test(NAME KeyPoolTests COMMAND test_key_pool)
