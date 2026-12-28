cmake_minimum_required(VERSION 3.28)
project(ColorPicker VERSION 0.5.0 LANGUAGES C RC)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build Color Picker for Windows x64 or ARM64.")
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Use the compiler target even for cross builds, independent of the host CPU.
include(CheckCSourceCompiles)
check_c_source_compiles("
    #if !defined(_M_ARM64) && !defined(__aarch64__)
    #error Not ARM64
    #endif
    int main(void) { return 0; }" PICKER_ARM64)
if(PICKER_ARM64)
    set(PICKER_ARCH arm64)
    set(MANIFEST_ARCH arm64)
else()
    set(PICKER_ARCH x64)
    set(MANIFEST_ARCH amd64)
endif()
set(PICKER_NAME "color-picker-${PICKER_ARCH}")

include(FetchContent)
set(CUI_WITH_APP OFF CACHE BOOL "" FORCE)
set(CUI_DEFAULT_FONTS OFF CACHE BOOL "" FORCE)
set(CUI_STB_IMAGE OFF CACHE BOOL "" FORCE)
# CUI v1.6.0
FetchContent_Declare(cui EXCLUDE_FROM_ALL
    URL https://codeload.github.com/yappologistic/CUI/zip/29d34e4ba6194511325eec8626993536b2118cc8
    URL_HASH SHA256=d40989e66f4d7394aa06acdb208314503594fa46601d2e24ebd5897aacec32ce)
FetchContent_Declare(updater EXCLUDE_FROM_ALL
    URL https://codeload.github.com/Hunlongyu/updater/zip/855d778732cfe09511e55297fc07bfd0093ecfe9
    URL_HASH SHA256=d314ef08eb64859a738adfa5804b43e3281adcf22698eaec20051853179ac123)
FetchContent_MakeAvailable(cui updater)

if(MINGW AND CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang)$")
    # Optimize for size except for CUI's per-pixel software renderer.
    target_compile_options(cui PRIVATE $<$<CONFIG:Release>:-Os>)
    set_property(SOURCE "${cui_SOURCE_DIR}/src/render/cui_render_sw.c" TARGET_DIRECTORY cui
        APPEND PROPERTY COMPILE_OPTIONS $<$<CONFIG:Release>:-O2>)
    target_compile_options(winautoupdate PRIVATE $<$<CONFIG:Release>:-Os>)
    # Avoid exporting the static JSON library from the EXE. Only its parser is needed.
    target_compile_definitions(wau_third_party PUBLIC $<$<CONFIG:Release>:CJSON_HIDE_SYMBOLS>)
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(wau_third_party PRIVATE "$<$<CONFIG:Release>:-Os;-flto;-ffat-lto-objects>")
    else()
        target_compile_options(wau_third_party PRIVATE "$<$<CONFIG:Release>:-Os;-flto>")
        target_compile_options(cui PRIVATE $<$<CONFIG:Release>:-flto>)
    endif()
endif()

configure_file(assets/app.manifest.in app.manifest @ONLY)
configure_file(assets/app.rc.in resources.rc @ONLY)
file(GLOB LUCIDE_SVG CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/lucide/*.svg")
set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/resources.rc" PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_BINARY_DIR}/app.manifest;${CMAKE_CURRENT_SOURCE_DIR}/assets/app.ico;${LUCIDE_SVG}")
function(configure_picker_target target)
    target_sources(${target} PRIVATE src/icons.c src/startup.c src/update_restart.c src/update_verify.c
        "${CMAKE_CURRENT_BINARY_DIR}/resources.rc")
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00
        APP_VERSION="${PROJECT_VERSION}" PICKER_ASSET_NAME="${PICKER_NAME}.exe")
    target_include_directories(${target} PRIVATE "${cui_SOURCE_DIR}/src" "${updater_SOURCE_DIR}/src")
    target_link_libraries(${target} PRIVATE cui::cui winautoupdate comctl32 shell32 gdi32 user32 imm32 advapi32 version)
    if(MINGW AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
        set(script "${CMAKE_CURRENT_SOURCE_DIR}/assets/manifest.ld")
        target_link_options(${target} PRIVATE "LINKER:-T,${script}")
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${script}")
    endif()
endfunction()

add_executable(color-picker WIN32 src/main.c src/state.c src/panel.c src/picker.c src/update.c)
configure_picker_target(color-picker)
set_target_properties(color-picker PROPERTIES OUTPUT_NAME "${PICKER_NAME}")
if(MSVC)
    target_compile_definitions(color-picker PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(color-picker PRIVATE $<$<COMPILE_LANGUAGE:C>:/utf-8> /W4)
    target_link_options(color-picker PRIVATE /MANIFEST:NO)
else()
    target_compile_options(color-picker PRIVATE -Wall -Wextra)
    # Keep the portable EXE small as CUI grows. Include our C sources in its link-time optimization.
    if(MINGW AND CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang)$")
        target_compile_options(color-picker PRIVATE "$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C>>:-Os;-flto>")
        target_link_options(color-picker PRIVATE $<$<CONFIG:Release>:-Os>)
    endif()
    target_link_options(color-picker PRIVATE -static -municode -Wl,--gc-sections $<$<CONFIG:Release>:-s> $<$<CONFIG:Release>:-flto>)
endif()

option(COLOR_PICKER_BUILD_TESTS "Build the picker and offline updater/UI integration tests (MinGW)" OFF)
if(COLOR_PICKER_BUILD_TESTS)
    if(NOT MINGW)
        message(FATAL_ERROR "The offline test's HTTP wrappers require MinGW-w64.")
    endif()
    add_executable(update-flow tests/update-flow.c)
    configure_picker_target(update-flow)
    target_include_directories(update-flow PRIVATE src)
    target_link_options(update-flow PRIVATE -static -municode -Wl,--wrap=au_http_get_mem,--wrap=au_http_get_file)
    math(EXPR TEST_PATCH "${PROJECT_VERSION_PATCH} + 1")
    configure_file(tests/payload.rc.in payload.rc @ONLY)
    add_executable(update-payload tests/update-payload.c src/update_restart.c "${CMAKE_CURRENT_BINARY_DIR}/payload.rc")
    target_include_directories(update-payload PRIVATE src)
    target_link_libraries(update-payload PRIVATE winautoupdate)
    target_link_options(update-payload PRIVATE -static -municode)
    enable_testing()
    add_executable(startup-flow tests/startup-flow.c src/startup.c)
    target_compile_definitions(startup-flow PRIVATE UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_link_libraries(startup-flow PRIVATE advapi32)
    target_link_options(startup-flow PRIVATE -static -municode)
    add_test(NAME startup-flow COMMAND startup-flow)
    add_executable(picker-flow tests/picker-flow.c)
    target_compile_definitions(picker-flow PRIVATE UNICODE _UNICODE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_link_libraries(picker-flow PRIVATE cui::cui gdi32 user32 imm32)
    target_link_options(picker-flow PRIVATE -static -municode)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/picker-qa")
    add_test(NAME picker-flow COMMAND picker-flow "${CMAKE_CURRENT_BINARY_DIR}/picker-qa")
    set_tests_properties(picker-flow PROPERTIES TIMEOUT 60)
    add_test(NAME update-flow COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/run-update-flow.ps1"
        -TestExe $<TARGET_FILE:update-flow> -PayloadExe $<TARGET_FILE:update-payload>
        -OutputDirectory "${CMAKE_CURRENT_BINARY_DIR}")
endif()
