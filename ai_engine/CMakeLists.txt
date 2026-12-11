cmake_minimum_required(VERSION 3.16)
project(GomokuAI LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(gomoku_ai STATIC
    gomoku_ai.cpp
    gomoku_ai.h
    alpha_beta_search.cpp
    alpha_beta_search.h
)
target_include_directories(gomoku_ai PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# 自动检测 ONNX Runtime（若未安装则自动回退到纯 C++ 启发式基线）
find_package(onnxruntime QUIET)
if(onnxruntime_FOUND)
    find_package(Threads REQUIRED)
    target_compile_definitions(gomoku_ai PRIVATE USE_ONNXRUNTIME)
    target_link_libraries(gomoku_ai PRIVATE onnxruntime::onnxruntime Threads::Threads)
    message(STATUS "GomokuAI: ONNX Runtime found, policy-guided Alpha-Beta enabled.")
else()
    message(STATUS "GomokuAI: ONNX Runtime not found, using heuristic fallback.")
endif()

add_executable(demo_test demo_test.cpp)
target_link_libraries(demo_test PRIVATE gomoku_ai)
