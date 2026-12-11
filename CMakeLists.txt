cmake_minimum_required(VERSION 3.21)

project(Vertexa VERSION 2.0.0 DESCRIPTION "2D vector animation studio" LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

if(NOT WIN32 AND NOT ANDROID)
    message(FATAL_ERROR "Vertexa v2 currently targets Windows (D3D11). Other platforms come later.")
endif()

set(VX_SOURCES
    src/main.c
    src/impl.c
    src/assets.c
    src/gfx/render.c
    src/gfx/font.c
    src/gfx/logo.c
    src/gfx/cursors.c
    src/ui/ui.c
    src/doc/text.c
    src/doc/doc.c
    src/doc/rig_demo.c
    src/doc/io.c
    src/doc/bitmap.c
    src/geom/geom.c
    src/geom/cutter.c
    src/render/scene.c
    src/brush/brush.c
    src/brush/smart_shape.c
    src/app/app.c
    src/app/stage.c
    src/app/text.c
    src/app/timeline.c
    src/app/panels.c
    src/app/trim.c
    src/app/rig.c
    src/app/select.c
    src/app/shapes.c
    src/app/export.c
    src/app/settings.c
    src/app/textures.c
    src/app/keys.c
    src/app/home.c
    src/app/exporter.c
    src/io/fla.c
    src/io/xml.c
    src/io/sut.c
    src/audio/audio.c
    src/audio/decoders.c
)

# Fonts/icons are embedded in both targets.
file(GLOB VX_FONT_FILES ${CMAKE_SOURCE_DIR}/assets/fonts/*.ttf ${CMAKE_SOURCE_DIR}/assets/icons/*.ttf ${CMAKE_SOURCE_DIR}/assets/brand/*.png)
set_source_files_properties(src/assets.c PROPERTIES OBJECT_DEPENDS "${VX_FONT_FILES}")
set_source_files_properties(src/audio/decoders.c PROPERTIES COMPILE_OPTIONS "-w")

if(ANDROID)
    list(REMOVE_ITEM VX_SOURCES src/io/fla.c src/io/sut.c)
    add_library(vertexa SHARED ${VX_SOURCES} src/app/android_workspace.c src/platform/android.c src/platform/android_input.c src/platform/capture_gles.c)
    target_include_directories(vertexa PRIVATE src third_party)
    target_compile_definitions(vertexa PRIVATE SOKOL_GLES3
        _stricmp=strcasecmp _strnicmp=strncasecmp
        VX_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")
    target_link_libraries(vertexa PRIVATE android log EGL GLESv3 aaudio m)
    target_link_options(vertexa PRIVATE "-Wl,--no-undefined" "-Wl,-z,max-page-size=16384")
    return()
endif()
enable_language(RC)
list(APPEND VX_SOURCES src/platform/win32.c src/platform/capture_win32.c)

# the exe icon Explorer shows (the window icon is set at run time from the embedded PNG)
file(WRITE ${CMAKE_BINARY_DIR}/vertexa.rc "1 ICON \"${CMAKE_SOURCE_DIR}/assets/brand/vertexa.ico\"\n")
list(APPEND VX_SOURCES ${CMAKE_BINARY_DIR}/vertexa.rc)

add_executable(vertexa ${VX_SOURCES})
set_source_files_properties(src/audio/decoders.c PROPERTIES COMPILE_OPTIONS "-w")   # third-party decoders
target_include_directories(vertexa PRIVATE src third_party)
target_compile_definitions(vertexa PRIVATE
    SOKOL_D3D11
    _CRT_SECURE_NO_WARNINGS
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    VX_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets"
)
target_compile_options(vertexa PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-unused-function -Wno-sign-compare -Wno-type-limits)
target_link_libraries(vertexa PRIVATE kernel32 user32 shell32 gdi32 ole32 dxgi d3d11 dxguid dwmapi comdlg32 advapi32 m)

# fonts and icons are embedded into the executable (see src/assets.c)
file(GLOB VX_FONT_FILES ${CMAKE_SOURCE_DIR}/assets/fonts/*.ttf ${CMAKE_SOURCE_DIR}/assets/icons/*.ttf ${CMAKE_SOURCE_DIR}/assets/brand/*.png)
set_source_files_properties(src/assets.c PROPERTIES OBJECT_DEPENDS "${VX_FONT_FILES}")

# Debug and RelWithDebInfo keep a console for logs; Release is a pure GUI app.
target_link_options(vertexa PRIVATE $<IF:$<CONFIG:Release>,-mwindows,-mconsole> -static)   # no MinGW DLLs next to the exe

# Deterministic editor regressions; no window, GPU or tablet is required.
option(VX_INPUT_TESTS "Build the native pen input regression test" OFF)
if(VX_INPUT_TESTS)
    enable_testing()
    add_executable(pen_input_test tests/pen_input.c src/brush/brush.c src/brush/smart_shape.c src/doc/doc.c)
    target_include_directories(pen_input_test PRIVATE src third_party)
    target_compile_definitions(pen_input_test PRIVATE _WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX)
    # The harness includes production translation units to reach their private input handlers.
    # Drop unrelated rendering/UI functions, which are deliberately not linked into this test.
    target_compile_options(pen_input_test PRIVATE -O2 -flto -fwhole-program)
    target_link_options(pen_input_test PRIVATE -flto -static)
    target_link_libraries(pen_input_test PRIVATE user32 shell32 dwmapi ole32 comdlg32 advapi32 m)
    add_test(NAME pen_input COMMAND pen_input_test)

    add_executable(editor_regression_test tests/editor_regression.c
        src/doc/doc.c src/doc/bitmap.c src/io/fla.c src/io/xml.c)
    target_include_directories(editor_regression_test PRIVATE src third_party)
    target_compile_definitions(editor_regression_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_options(editor_regression_test PRIVATE -static)
    target_link_libraries(editor_regression_test PRIVATE m)
    add_test(NAME editor_regression COMMAND editor_regression_test)
    set_tests_properties(editor_regression PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/xfl-audio")

    add_executable(audio_preview_test tests/audio_preview.c src/audio/audio.c src/doc/doc.c)
    target_include_directories(audio_preview_test PRIVATE src third_party)
    target_compile_definitions(audio_preview_test PRIVATE _WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_options(audio_preview_test PRIVATE -static)
    target_link_libraries(audio_preview_test PRIVATE m)
    add_test(NAME audio_preview COMMAND audio_preview_test)

    add_executable(cutter_test tests/cutter.c src/app/trim.c src/geom/cutter.c src/geom/geom.c src/brush/brush.c src/doc/doc.c)
    target_include_directories(cutter_test PRIVATE src third_party)
    target_compile_options(cutter_test PRIVATE -O2 -flto -fwhole-program)
    target_link_options(cutter_test PRIVATE -flto -static)
    target_link_libraries(cutter_test PRIVATE m)
    add_test(NAME cutter COMMAND cutter_test)

    add_executable(sut_import_test tests/sut_import.c)
    target_include_directories(sut_import_test PRIVATE src third_party)
    target_compile_definitions(sut_import_test PRIVATE _WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_options(sut_import_test PRIVATE -static)
    target_link_libraries(sut_import_test PRIVATE m)
    add_test(NAME sut_import COMMAND sut_import_test)

    add_executable(rig_test tests/rig.c src/doc/doc.c src/doc/io.c src/doc/rig_demo.c src/doc/bitmap.c
        src/doc/text.c src/assets.c)
    target_include_directories(rig_test PRIVATE src third_party)
    target_compile_definitions(rig_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
        VX_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
    target_link_options(rig_test PRIVATE -static)
    target_link_libraries(rig_test PRIVATE m)
    add_test(NAME character_rig COMMAND rig_test)

    add_executable(rig_editor_test tests/rig_editor.c src/app/rig.c src/app/trim.c
        src/app/export.c src/render/scene.c src/doc/doc.c src/geom/geom.c src/geom/cutter.c src/brush/brush.c)
    target_include_directories(rig_editor_test PRIVATE src third_party)
    target_compile_definitions(rig_editor_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(rig_editor_test PRIVATE -O2 -flto -fwhole-program)
    target_link_options(rig_editor_test PRIVATE -flto -static)
    target_link_libraries(rig_editor_test PRIVATE m)
    add_test(NAME rig_editor COMMAND rig_editor_test)

    add_executable(text_test tests/text.c src/app/text.c src/doc/text.c src/doc/doc.c
        src/doc/io.c src/doc/bitmap.c src/assets.c)
    target_include_directories(text_test PRIVATE src third_party)
    target_compile_definitions(text_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
        VX_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
    # The harness includes app.c to exercise the save prompt; discard unused UI paths.
    target_compile_options(text_test PRIVATE -O2 -flto -fwhole-program)
    target_link_options(text_test PRIVATE -flto -static)
    target_link_libraries(text_test PRIVATE m)
    add_test(NAME editable_text COMMAND text_test)

    add_executable(smart_shape_test tests/smart_shape.c src/brush/smart_shape.c src/brush/brush.c src/doc/doc.c)
    target_include_directories(smart_shape_test PRIVATE src third_party)
    target_compile_options(smart_shape_test PRIVATE -O2 -flto -fwhole-program)
    target_link_options(smart_shape_test PRIVATE -flto -static)
    target_link_libraries(smart_shape_test PRIVATE m)
    add_test(NAME smart_shape COMMAND smart_shape_test)

    add_executable(pen_stage_test tests/pen_stage.c src/brush/smart_shape.c src/brush/brush.c src/doc/doc.c)
    target_include_directories(pen_stage_test PRIVATE src third_party)
    target_compile_options(pen_stage_test PRIVATE -O2 -flto -fwhole-program)
    target_link_options(pen_stage_test PRIVATE -flto -static)
    target_link_libraries(pen_stage_test PRIVATE m)
    add_test(NAME pen_stage COMMAND pen_stage_test)
endif()
