cmake_minimum_required(VERSION 3.16)
project(GomokuAI LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(gomoku_ai STATIC
    gomoku_ai.cpp
    gomoku_ai.h
)
target_include_directories(gomoku_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(demo_test demo_test.cpp)
target_link_libraries(demo_test PRIVATE gomoku_ai)
