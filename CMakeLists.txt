cmake_minimum_required(VERSION 3.24)

project(FlexIme VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets)

qt_standard_project_setup()

add_library(flex_ime_core STATIC
    src/core/CandidateRepository.cpp
    src/core/CandidateRepository.h
    src/core/ContinuationStore.cpp
    src/core/ContinuationStore.h
    src/core/CustomLanguageStore.cpp
    src/core/CustomLanguageStore.h
    src/core/InputModes.h
    src/core/InputRuleStore.cpp
    src/core/InputRuleStore.h
    src/core/InputRouteStore.cpp
    src/core/InputRouteStore.h
    src/core/Models.h
    src/core/PunctuationRuleStore.cpp
    src/core/PunctuationRuleStore.h
    src/core/RankingEngine.cpp
    src/core/RankingEngine.h
    src/core/UserPreferenceStore.cpp
    src/core/UserPreferenceStore.h
    src/core/UserPhraseStore.cpp
    src/core/UserPhraseStore.h
)

target_include_directories(flex_ime_core PUBLIC src)
target_link_libraries(flex_ime_core PUBLIC Qt6::Core)

qt_add_executable(FlexIme WIN32
    src/main.cpp
    src/AppController.cpp
    src/AppController.h
    src/platform/CaretLocator.cpp
    src/platform/CaretLocator.h
    src/platform/FocusCapture.cpp
    src/platform/FocusCapture.h
    src/platform/KeyboardCapture.cpp
    src/platform/KeyboardCapture.h
    src/platform/MouseCapture.cpp
    src/platform/MouseCapture.h
    src/platform/TextInjector.cpp
    src/platform/TextInjector.h
    src/ui/CandidateWindow.cpp
    src/ui/CandidateWindow.h
    src/ui/DisplayStability.cpp
    src/ui/DisplayStability.h
    src/ui/InputToolbarWindow.cpp
    src/ui/InputToolbarWindow.h
    src/ui/SettingsWindow.cpp
    src/ui/SettingsWindow.h
    src/ui/TrayController.cpp
    src/ui/TrayController.h
)

target_include_directories(FlexIme PRIVATE src)
target_link_libraries(FlexIme PRIVATE
    flex_ime_core
    Qt6::Gui
    Qt6::Widgets
    user32
    ole32
    oleaut32
    uuid
    uiautomationcore
)

target_compile_definitions(FlexIme PRIVATE
    FLEX_IME_VERSION="${PROJECT_VERSION}"
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

set_target_properties(FlexIme PROPERTIES
    OUTPUT_NAME "FlexIme"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

add_custom_command(TARGET FlexIme POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        "-DSOURCE_FILE=${CMAKE_CURRENT_SOURCE_DIR}/data/candidates.json"
        "-DDEST_FILE=$<TARGET_FILE_DIR:FlexIme>/data/candidates.json"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/ensure-runtime-data.cmake"
    COMMENT "Initializing candidate dictionary without overwriting user data"
)

enable_testing()

add_executable(flex_ime_core_tests
    tests/core_tests.cpp
)

target_include_directories(flex_ime_core_tests PRIVATE src)
target_link_libraries(flex_ime_core_tests PRIVATE flex_ime_core Qt6::Core)
target_compile_definitions(flex_ime_core_tests PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

add_test(
    NAME flex_ime_core_tests
    COMMAND flex_ime_core_tests "${CMAKE_CURRENT_SOURCE_DIR}/data/candidates.json"
)

