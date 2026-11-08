cmake_minimum_required(VERSION 3.24)

project(PrivateImePrototype VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets)

qt_standard_project_setup()

add_library(private_ime_core STATIC
    src/core/CandidateRepository.cpp
    src/core/CandidateRepository.h
    src/core/ContinuationStore.cpp
    src/core/ContinuationStore.h
    src/core/InputModes.h
    src/core/InputRuleStore.cpp
    src/core/InputRuleStore.h
    src/core/InputRouteStore.cpp
    src/core/InputRouteStore.h
    src/core/Models.h
    src/core/RankingEngine.cpp
    src/core/RankingEngine.h
    src/core/UserPreferenceStore.cpp
    src/core/UserPreferenceStore.h
    src/core/UserPhraseStore.cpp
    src/core/UserPhraseStore.h
)

target_include_directories(private_ime_core PUBLIC src)
target_link_libraries(private_ime_core PUBLIC Qt6::Core)

qt_add_executable(PrivateIme WIN32
    src/main.cpp
    src/AppController.cpp
    src/AppController.h
    src/platform/CaretLocator.cpp
    src/platform/CaretLocator.h
    src/platform/KeyboardCapture.cpp
    src/platform/KeyboardCapture.h
    src/platform/MouseCapture.cpp
    src/platform/MouseCapture.h
    src/platform/TextInjector.cpp
    src/platform/TextInjector.h
    src/ui/CandidateWindow.cpp
    src/ui/CandidateWindow.h
    src/ui/InputToolbarWindow.cpp
    src/ui/InputToolbarWindow.h
    src/ui/SettingsWindow.cpp
    src/ui/SettingsWindow.h
    src/ui/TrayController.cpp
    src/ui/TrayController.h
)

target_include_directories(PrivateIme PRIVATE src)
target_link_libraries(PrivateIme PRIVATE
    private_ime_core
    Qt6::Gui
    Qt6::Widgets
    user32
    ole32
    oleaut32
    uuid
    uiautomationcore
)

target_compile_definitions(PrivateIme PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

set_target_properties(PrivateIme PROPERTIES
    OUTPUT_NAME "PrivateIme"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

add_custom_command(TARGET PrivateIme POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        "-DSOURCE_FILE=${CMAKE_CURRENT_SOURCE_DIR}/data/candidates.json"
        "-DDEST_FILE=$<TARGET_FILE_DIR:PrivateIme>/data/candidates.json"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/ensure-runtime-data.cmake"
    COMMENT "Initializing candidate dictionary without overwriting user data"
)

enable_testing()

add_executable(private_ime_core_tests
    tests/core_tests.cpp
)

target_include_directories(private_ime_core_tests PRIVATE src)
target_link_libraries(private_ime_core_tests PRIVATE private_ime_core Qt6::Core)
target_compile_definitions(private_ime_core_tests PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

add_test(
    NAME private_ime_core_tests
    COMMAND private_ime_core_tests "${CMAKE_CURRENT_SOURCE_DIR}/data/candidates.json"
)

