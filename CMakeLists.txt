cmake_minimum_required(VERSION 3.21)
project(Gomoku VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options($<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

option(GOMOKU_USE_MOCK "Link the built-in Gomoku demo engine" ON)
option(GOMOKU_BUILD_DESKTOP "Build the Qt desktop application" ON)
option(GOMOKU_DIAGNOSTIC_BUILD "Identify a desktop build containing a synthetic model" OFF)
set(GOMOKU_ENGINE_SOURCES "" CACHE STRING "Semicolon-separated paths to formal engine sources")
set(GOMOKU_ENGINE_LIBRARIES "" CACHE STRING "Semicolon-separated paths to formal engine and runtime libraries")
set(GOMOKU_ENGINE_INCLUDE_DIRS "" CACHE STRING "Semicolon-separated formal engine include directories")
set(GOMOKU_ENGINE_RUNTIME_FILES "" CACHE STRING "Semicolon-separated formal runtime files to stage")
set(GOMOKU_ONNXRUNTIME_ROOT "" CACHE PATH "Root of a CPU ONNX Runtime C/C++ SDK")
set(default_model "")
if(NOT GOMOKU_ENGINE_SOURCES AND NOT GOMOKU_ENGINE_LIBRARIES AND NOT GOMOKU_DIAGNOSTIC_BUILD
        AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ai_engine/gomoku_model.onnx")
    set(default_model "${CMAKE_CURRENT_SOURCE_DIR}/ai_engine/gomoku_model.onnx")
endif()
set(GOMOKU_MODEL_FILE "${default_model}" CACHE FILEPATH "ONNX model to stage next to the app")
set(GOMOKU_TEST_FIXTURE_DIR "" CACHE PATH "Optional directory from tests/fixtures/make_onnx_fixtures.py")

include(CTest)
set(gomoku_engine_has_ort OFF)
set(engine_deps ${GOMOKU_ENGINE_LIBRARIES})
set(engine_headers ${GOMOKU_ENGINE_INCLUDE_DIRS})
set(engine_runtime ${GOMOKU_ENGINE_RUNTIME_FILES})

if(GOMOKU_USE_MOCK)
    add_library(gomoku_engine STATIC external/gomoku_ai/mock_gomoku_ai.cpp)
    set(engine_visibility PUBLIC)
elseif(GOMOKU_ENGINE_SOURCES)
    add_library(gomoku_engine STATIC ${GOMOKU_ENGINE_SOURCES})
    set(engine_visibility PUBLIC)
elseif(GOMOKU_ENGINE_LIBRARIES)
    add_library(gomoku_engine INTERFACE)
    set(engine_visibility INTERFACE)
elseif(GOMOKU_ONNXRUNTIME_ROOT)
    find_path(GOMOKU_ORT_INCLUDE_DIR onnxruntime_cxx_api.h
        PATHS "${GOMOKU_ONNXRUNTIME_ROOT}/include" NO_DEFAULT_PATH REQUIRED)
    find_library(GOMOKU_ORT_LIBRARY NAMES onnxruntime onnxruntime.lib
        PATHS "${GOMOKU_ONNXRUNTIME_ROOT}/lib" NO_DEFAULT_PATH REQUIRED)
    add_library(gomoku_engine STATIC
        external/gomoku_ai/onnx_gomoku_ai.cpp
        ai_engine/alpha_beta_search.cpp
    )
    set(gomoku_engine_has_ort ON)
    find_package(Threads REQUIRED)
    target_link_libraries(gomoku_engine PRIVATE Threads::Threads)
    set(engine_visibility PUBLIC)
    list(APPEND engine_headers "${GOMOKU_ORT_INCLUDE_DIR}")
    list(APPEND engine_deps "${GOMOKU_ORT_LIBRARY}")
    if(WIN32)
        find_file(GOMOKU_ORT_DLL onnxruntime.dll
            PATHS "${GOMOKU_ONNXRUNTIME_ROOT}/lib" "${GOMOKU_ONNXRUNTIME_ROOT}/bin" NO_DEFAULT_PATH REQUIRED)
        list(APPEND engine_runtime "${GOMOKU_ORT_DLL}")
        get_filename_component(ort_runtime_dir "${GOMOKU_ORT_DLL}" DIRECTORY)
        if(EXISTS "${ort_runtime_dir}/onnxruntime_providers_shared.dll")
            list(APPEND engine_runtime "${ort_runtime_dir}/onnxruntime_providers_shared.dll")
        endif()
    endif()
else()
    message(FATAL_ERROR "Set GOMOKU_ONNXRUNTIME_ROOT or provide the formal engine sources/library.")
endif()

target_include_directories(gomoku_engine ${engine_visibility}
    "${CMAKE_CURRENT_SOURCE_DIR}/external/gomoku_ai"
)
if(gomoku_engine_has_ort)
    target_include_directories(gomoku_engine PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/ai_engine")
endif()

if(NOT GOMOKU_USE_MOCK)
    if(engine_headers)
        target_include_directories(gomoku_engine SYSTEM ${engine_visibility} ${engine_headers})
    endif()
    if(engine_deps)
        target_link_libraries(gomoku_engine ${engine_visibility} ${engine_deps})
    endif()
endif()

add_executable(gomoku_demo external/gomoku_ai/demo_test.cpp)
target_link_libraries(gomoku_demo PRIVATE gomoku_engine)
if(NOT GOMOKU_USE_MOCK)
    if(engine_runtime)
        add_custom_target(gomoku_runtime_files ALL
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${engine_runtime} "$<TARGET_FILE_DIR:gomoku_demo>"
            DEPENDS ${engine_runtime} VERBATIM)
        add_dependencies(gomoku_demo gomoku_runtime_files)
        install(FILES ${engine_runtime} DESTINATION .)
    endif()
    if(GOMOKU_MODEL_FILE)
        if(NOT EXISTS "${GOMOKU_MODEL_FILE}")
            message(FATAL_ERROR "GOMOKU_MODEL_FILE does not exist: ${GOMOKU_MODEL_FILE}")
        endif()
        add_custom_target(gomoku_model ALL
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:gomoku_demo>/models"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${GOMOKU_MODEL_FILE}"
                "$<TARGET_FILE_DIR:gomoku_demo>/models/gomoku_model.onnx"
            DEPENDS "${GOMOKU_MODEL_FILE}" VERBATIM)
        add_dependencies(gomoku_demo gomoku_model)
        install(FILES "${GOMOKU_MODEL_FILE}" DESTINATION models RENAME gomoku_model.onnx)
    endif()
endif()
if(BUILD_TESTING)
    if(GOMOKU_USE_MOCK)
        add_test(NAME engine_demo COMMAND gomoku_demo)
    elseif(GOMOKU_MODEL_FILE)
        add_test(NAME engine_demo COMMAND gomoku_demo "$<TARGET_FILE_DIR:gomoku_demo>/models/gomoku_model.onnx")
    endif()
    add_executable(gomoku_acceptance
        tests/engine_acceptance.cpp
        src/core/GameState.cpp
        src/core/RulesEngine.cpp
    )
    target_include_directories(gomoku_acceptance PRIVATE src)
    target_link_libraries(gomoku_acceptance PRIVATE gomoku_engine)
    target_compile_definitions(gomoku_acceptance PRIVATE GOMOKU_USE_MOCK=$<BOOL:${GOMOKU_USE_MOCK}>)
    if(MINGW)
        target_link_options(gomoku_acceptance PRIVATE -municode)
    endif()
    foreach(asset_target IN ITEMS gomoku_runtime_files gomoku_model)
        if(TARGET ${asset_target})
            add_dependencies(gomoku_acceptance ${asset_target})
        endif()
    endforeach()
    if(GOMOKU_USE_MOCK)
        add_test(NAME engine_acceptance_smoke COMMAND gomoku_acceptance --model mock --smoke
            --hard-budget 20 --hard-budget 50)
    elseif(GOMOKU_MODEL_FILE)
        add_test(NAME engine_acceptance_smoke COMMAND gomoku_acceptance --model
            "$<TARGET_FILE_DIR:gomoku_demo>/models/gomoku_model.onnx" --smoke --hard-budget 500 --hard-budget 1000)
    endif()
    if(gomoku_engine_has_ort)
        add_executable(gomoku_strength_engine EXCLUDE_FROM_ALL tests/strength_benchmark_engine.cpp)
        target_link_libraries(gomoku_strength_engine PRIVATE gomoku_engine)
        if(MINGW)
            target_link_options(gomoku_strength_engine PRIVATE -municode)
        endif()
        if(TARGET gomoku_runtime_files)
            add_dependencies(gomoku_strength_engine gomoku_runtime_files)
        endif()
        add_executable(verify_onnx_outputs tests/verify_onnx_outputs.cpp)
        target_link_libraries(verify_onnx_outputs PRIVATE gomoku_engine)
        if(MINGW)
            target_link_options(verify_onnx_outputs PRIVATE -municode)
        endif()
        if(TARGET gomoku_runtime_files)
            add_dependencies(verify_onnx_outputs gomoku_runtime_files)
        endif()
        if(GOMOKU_TEST_FIXTURE_DIR AND EXISTS "${GOMOKU_TEST_FIXTURE_DIR}/reference-ok.gmkref")
            add_test(NAME onnx_reference_matching COMMAND verify_onnx_outputs
                "${GOMOKU_TEST_FIXTURE_DIR}/canonical.onnx" "${GOMOKU_TEST_FIXTURE_DIR}/reference-ok.gmkref")
            foreach(tensor IN ITEMS policy value)
                add_test(NAME onnx_reference_reject_${tensor} COMMAND "${CMAKE_COMMAND}"
                    "-DCHECKER=$<TARGET_FILE:verify_onnx_outputs>"
                    "-DMODEL=${GOMOKU_TEST_FIXTURE_DIR}/canonical.onnx"
                    "-DREFERENCE=${GOMOKU_TEST_FIXTURE_DIR}/reference-${tensor}-fail.gmkref"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_reference_exit.cmake")
            endforeach()
        endif()
    endif()
    if(NOT GOMOKU_USE_MOCK AND GOMOKU_TEST_FIXTURE_DIR)
        add_executable(tst_onnx_contract tests/tst_onnx_contract.cpp)
        target_link_libraries(tst_onnx_contract PRIVATE gomoku_engine)
        if(TARGET gomoku_runtime_files)
            add_dependencies(tst_onnx_contract gomoku_runtime_files)
        endif()
        add_test(NAME tst_onnx_contract COMMAND tst_onnx_contract "${GOMOKU_TEST_FIXTURE_DIR}")
        if(gomoku_engine_has_ort AND EXISTS "${GOMOKU_TEST_FIXTURE_DIR}/deadline_loop.onnx")
            add_executable(tst_onnx_deadline tests/tst_onnx_deadline.cpp)
            target_link_libraries(tst_onnx_deadline PRIVATE gomoku_engine)
            if(MINGW)
                target_link_options(tst_onnx_deadline PRIVATE -municode)
            endif()
            if(TARGET gomoku_runtime_files)
                add_dependencies(tst_onnx_deadline gomoku_runtime_files)
            endif()
            add_test(NAME tst_onnx_deadline COMMAND tst_onnx_deadline "${GOMOKU_TEST_FIXTURE_DIR}")
            set_tests_properties(tst_onnx_deadline PROPERTIES TIMEOUT 30)
        endif()
    endif()
endif()

if(NOT GOMOKU_BUILD_DESKTOP)
    return()
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

add_library(gomoku_logic STATIC
    src/core/GameState.cpp
    src/core/RulesEngine.cpp
    src/controller/GameController.cpp
    src/ai/AIService.cpp
    src/services/RecordService.cpp
    src/services/SettingsService.cpp
)
target_include_directories(gomoku_logic PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(gomoku_logic PUBLIC Qt6::Core gomoku_engine)

add_library(gomoku_widgets STATIC
    src/ui/BoardWidget.cpp
    src/ui/MainWindow.cpp
    src/ui/MascotReactions.cpp
    src/ui/MascotAssets.cpp
    src/ui/MascotFinale.cpp
    src/ui/MascotPortrait.cpp
    src/ui/MascotPanel.cpp
)
target_link_libraries(gomoku_widgets PUBLIC Qt6::Widgets gomoku_logic)
if(WIN32)
    target_link_libraries(gomoku_widgets PRIVATE winmm)
endif()

qt_add_executable(gomoku WIN32 src/main.cpp)
target_link_libraries(gomoku PRIVATE gomoku_widgets)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/gomoku.qrc")
    target_sources(gomoku PRIVATE resources/gomoku.qrc)
endif()
target_compile_definitions(gomoku PRIVATE
    GOMOKU_USE_MOCK=$<BOOL:${GOMOKU_USE_MOCK}>
    GOMOKU_DIAGNOSTIC_BUILD=$<BOOL:${GOMOKU_DIAGNOSTIC_BUILD}>
    GOMOKU_VERSION="${PROJECT_VERSION}"
)

foreach(asset_target IN ITEMS gomoku_runtime_files gomoku_model)
    if(TARGET ${asset_target})
        add_dependencies(gomoku ${asset_target})
    endif()
endforeach()

install(TARGETS gomoku RUNTIME DESTINATION . BUNDLE DESTINATION .)

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    if(GOMOKU_USE_MOCK OR GOMOKU_MODEL_FILE)
        add_test(NAME packaged_path_smoke COMMAND gomoku --smoke-test -platform offscreen)
        set_tests_properties(packaged_path_smoke PROPERTIES TIMEOUT 20)
    endif()
    add_executable(tst_game tests/tst_game.cpp)
    add_executable(tst_record tests/tst_record.cpp)
    add_executable(tst_ui tests/tst_ui.cpp)
    add_executable(tst_mascot tests/tst_mascot.cpp)
    foreach(test_target IN ITEMS tst_game tst_record)
        target_link_libraries(${test_target} PRIVATE gomoku_logic Qt6::Test)
        add_test(NAME ${test_target} COMMAND ${test_target})
    endforeach()
    target_link_libraries(tst_ui PRIVATE Qt6::Test gomoku_widgets)
    add_test(NAME tst_ui COMMAND tst_ui -o -,txt)
    target_link_libraries(tst_mascot PRIVATE Qt6::Test gomoku_widgets)
    add_test(NAME tst_mascot COMMAND tst_mascot)
    set_tests_properties(tst_mascot PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    target_compile_definitions(tst_ui PRIVATE GOMOKU_USE_MOCK=$<BOOL:${GOMOKU_USE_MOCK}>)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/gomoku.qrc")
        target_sources(tst_ui PRIVATE resources/gomoku.qrc)
    endif()
    set_tests_properties(tst_ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(NOT GOMOKU_USE_MOCK AND GOMOKU_MODEL_FILE)
        set_property(TEST tst_ui APPEND PROPERTY ENVIRONMENT "GOMOKU_UI_TEST_MODEL=$<TARGET_FILE_DIR:gomoku>/models/gomoku_model.onnx")
    endif()
    add_executable(tst_ai_timeout tests/tst_ai_timeout.cpp src/ai/AIService.cpp)
    target_include_directories(tst_ai_timeout PRIVATE src external/gomoku_ai)
    target_link_libraries(tst_ai_timeout PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME tst_ai_timeout COMMAND tst_ai_timeout)
    if(GOMOKU_USE_MOCK)
        add_executable(tst_ai tests/tst_ai.cpp)
        target_link_libraries(tst_ai PRIVATE gomoku_logic Qt6::Test)
        add_test(NAME tst_ai COMMAND tst_ai)
    endif()
endif()
