cmake_minimum_required(VERSION 3.20)
# Studio and exported games support macOS 12 and later, whichever macOS builds them.
# (Must be set before project(); other platforms ignore it.)
if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS version")
endif()
project(EveNGINESDK VERSION 1.1.0 LANGUAGES CXX)
add_subdirectory(engine)
# Folder with Emscripten's evengine.js and evengine.wasm (see web/CMakeLists.txt). When set,
# Studio carries them so it can export web games.
set(EVE_WEB_RUNTIME_DIR "" CACHE PATH "Folder with the web runtime (evengine.js, evengine.wasm)")
set(EVE_WEB_RUNTIME_COPY "")
if(EVE_WEB_RUNTIME_DIR)
  if(NOT EXISTS "${EVE_WEB_RUNTIME_DIR}/evengine.wasm" OR NOT EXISTS "${EVE_WEB_RUNTIME_DIR}/evengine.js")
    message(FATAL_ERROR "EVE_WEB_RUNTIME_DIR must hold evengine.js and evengine.wasm")
  endif()
  set(EVE_WEB_RUNTIME_COPY "${EVE_WEB_RUNTIME_DIR}/evengine.js" "${EVE_WEB_RUNTIME_DIR}/evengine.wasm")
endif()
# Game exporters shared by Studio on Linux and on a Mac (Linux and web games).
add_library(eve-export STATIC editor/export/linux_export.cpp editor/export/web_export.cpp editor/export/common.cpp editor/export/archive.cpp editor/export/png.cpp)
target_link_libraries(eve-export PUBLIC LotA::Core)
add_executable(my-game starter/main.cpp)
target_link_libraries(my-game PRIVATE LotA::Core LotA::Platform)
add_custom_command(TARGET my-game POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/starter/content" "$<TARGET_FILE_DIR:my-game>/starter/content")
enable_testing()
add_test(NAME starter-smoke COMMAND my-game --project "${CMAKE_CURRENT_SOURCE_DIR}/starter/content/game.project" --smoke --ticks 30 --save "${CMAKE_CURRENT_BINARY_DIR}/smoke-save.dat" --capture "${CMAKE_CURRENT_BINARY_DIR}/smoke-preview.ppm")

add_executable(lota-studio-runtime editor/runtime/main.cpp)
target_link_libraries(lota-studio-runtime PRIVATE LotA::Studio LotA::Platform)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # Exported games and the Linux Studio package keep libSDL3.so.0 in a lib folder beside it.
  set_target_properties(lota-studio-runtime PROPERTIES BUILD_RPATH_USE_ORIGIN ON BUILD_RPATH "$ORIGIN/lib")
  # Exported games should not depend on the build machine's C++ runtime version.
  target_link_options(lota-studio-runtime PRIVATE -static-libstdc++ -static-libgcc)
endif()
add_test(NAME studio-template-validation COMMAND lota-studio-runtime --project "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Mosslight.lota" --validate)
add_executable(lota-studio-tests editor/tests/runtime_test.cpp)
target_link_libraries(lota-studio-tests PRIVATE LotA::Studio)
add_test(NAME studio-runtime-regression COMMAND lota-studio-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Mosslight.lota" "${CMAKE_CURRENT_BINARY_DIR}")
if(APPLE)
  enable_language(OBJC)
  add_executable(LotAStudio MACOSX_BUNDLE editor/native/main.m editor/native/GameAppearance.m)
  target_compile_options(LotAStudio PRIVATE $<$<COMPILE_LANGUAGE:OBJC>:-fobjc-arc -fblocks>)
  target_link_libraries(LotAStudio PRIVATE "-framework Cocoa" "-framework WebKit" eve-export)
  set_target_properties(LotAStudio PROPERTIES OUTPUT_NAME "EveNGINE-Studio" MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/editor/native/Info.plist")
  add_dependencies(LotAStudio lota-studio-runtime)
  add_executable(evengine-export-tests editor/tests/export_test.m editor/native/GameAppearance.m)
  target_compile_options(evengine-export-tests PRIVATE -fobjc-arc)
  target_link_libraries(evengine-export-tests PRIVATE "-framework Cocoa")
  add_test(NAME studio-export-icon COMMAND evengine-export-tests "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/export-checks")
  add_custom_target(evengine-studio-resources ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/editor/ui" "$<TARGET_BUNDLE_DIR:LotAStudio>/Contents/Resources/ui"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/native/Studio.icns" "$<TARGET_BUNDLE_DIR:LotAStudio>/Contents/Resources/Studio.icns"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/native/Studio.png" "$<TARGET_BUNDLE_DIR:LotAStudio>/Contents/Resources/studio.png"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/font.pam" "$<TARGET_BUNDLE_DIR:LotAStudio>/Contents/Resources/font.pam"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:lota-studio-runtime>" "$<TARGET_BUNDLE_DIR:LotAStudio>/Contents/Resources/Runtime"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/engine/vendor/SDL3.framework" "$<TARGET_BUNDLE_DIR:LotAStudio>/Contents/Frameworks/SDL3.framework"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:LotAStudio>/Contents/Resources/web"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/web/index.html" ${EVE_WEB_RUNTIME_COPY} "$<TARGET_BUNDLE_DIR:LotAStudio>/Contents/Resources/web/"
    DEPENDS LotAStudio lota-studio-runtime)
endif()

if(LOTA_DESKTOP AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
 option(EVE_LINUX_STUDIO "Build EveNGINE Studio for Linux (needs GTK 3 and WebKitGTK 4.1)" ON)
 if(EVE_LINUX_STUDIO)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
   pkg_check_modules(EVE_GTK IMPORTED_TARGET gtk+-3.0 webkit2gtk-4.1)
  endif()
  if(EVE_GTK_FOUND)
   add_executable(evengine-studio editor/linux/main.cpp)
   target_link_libraries(evengine-studio PRIVATE PkgConfig::EVE_GTK eve-export)
   target_link_options(evengine-studio PRIVATE -static-libstdc++ -static-libgcc)
   set(EVE_STUDIO_RESOURCES "$<TARGET_FILE_DIR:evengine-studio>/resources")
   add_custom_target(evengine-studio-resources ALL
     COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/editor/ui" "${EVE_STUDIO_RESOURCES}/ui"
     COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/font.pam" "${EVE_STUDIO_RESOURCES}/font.pam"
     COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/native/Studio.png" "${EVE_STUDIO_RESOURCES}/studio.png"
     COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:lota-studio-runtime>" "${EVE_STUDIO_RESOURCES}/runtime"
     COMMAND ${CMAKE_COMMAND} -E make_directory "${EVE_STUDIO_RESOURCES}/lib"
     COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:SDL3::SDL3>" "${EVE_STUDIO_RESOURCES}/lib/libSDL3.so.0"
     COMMAND ${CMAKE_COMMAND} -E make_directory "${EVE_STUDIO_RESOURCES}/web"
     COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/web/index.html" ${EVE_WEB_RUNTIME_COPY} "${EVE_STUDIO_RESOURCES}/web/"
     DEPENDS evengine-studio lota-studio-runtime)
  else()
   message(WARNING "GTK 3 or WebKitGTK 4.1 not found; skipping EveNGINE Studio for Linux. Install libgtk-3-dev and libwebkit2gtk-4.1-dev, or set -DEVE_LINUX_STUDIO=OFF.")
  endif()
 endif()
endif()

add_executable(evengine-audio-tests editor/tests/audio_runtime_test.cpp)
target_link_libraries(evengine-audio-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-audio-regression COMMAND evengine-audio-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Mosslight.eve" "${CMAKE_CURRENT_BINARY_DIR}/bad-audio.eve")
if(LOTA_DESKTOP AND NOT APPLE)
 if(NOT TARGET SDL3::SDL3)
  find_package(SDL3 3.2 CONFIG REQUIRED)
 endif()
 add_executable(evengine-audio-platform-tests editor/tests/audio_platform_test.cpp)
 target_link_libraries(evengine-audio-platform-tests PRIVATE EveNGINE::Studio EveNGINE::Platform SDL3::SDL3)
 add_test(NAME studio-audio-platform COMMAND evengine-audio-platform-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Mosslight.eve")
 set_tests_properties(studio-audio-platform PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software")
endif()
add_executable(evengine-interaction-tests editor/tests/interactions_runtime_test.cpp)
target_link_libraries(evengine-interaction-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-interactions COMMAND evengine-interaction-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Keys-and-Gates.eve" "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(evengine-story-tests editor/tests/story_runtime_test.cpp)
target_link_libraries(evengine-story-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-story COMMAND evengine-story-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Keepers-Errand.eve" "${CMAKE_CURRENT_BINARY_DIR}")

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
 add_test(NAME studio-story-loader COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/tests/story_loader_test.py" "$<TARGET_FILE:lota-studio-runtime>" "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Keepers-Errand.eve")
endif()

add_executable(evengine-appearance-tests editor/tests/appearance_runtime_test.cpp)
target_link_libraries(evengine-appearance-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-appearance COMMAND evengine-appearance-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Branded-Errand.eve" "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(evengine-rc-tests editor/tests/rc_runtime_test.cpp)
target_link_libraries(evengine-rc-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-release-candidate COMMAND evengine-rc-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Release-Candidate.eve" "${CMAKE_CURRENT_BINARY_DIR}")
if(LOTA_DESKTOP)
 add_executable(evengine-rc-platform-tests editor/tests/rc_platform_test.cpp)
 target_link_libraries(evengine-rc-platform-tests PRIVATE EveNGINE::Studio EveNGINE::Platform)
 if(APPLE)
  target_include_directories(evengine-rc-platform-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/engine/vendor/include")
 endif()
 add_test(NAME studio-rc-input-platform COMMAND evengine-rc-platform-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Release-Candidate.eve")
 set_tests_properties(studio-rc-input-platform PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software;SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1")
endif()
if(Python3_Interpreter_FOUND)
 add_test(NAME studio-rc-loader COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/tests/rc_loader_test.py" "$<TARGET_FILE:lota-studio-runtime>" "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Release-Candidate.eve")
endif()

add_executable(evengine-adventure-tests editor/tests/adventure_runtime_test.cpp)
target_link_libraries(evengine-adventure-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-adventure COMMAND evengine-adventure-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Adventure-Candidate.eve" "${CMAKE_CURRENT_BINARY_DIR}")
# The shared Linux exporter, used by Studio on Linux and on a Mac. Desktop Linux runtimes need the
# real SDL3 to run; on a Mac the test runtime isn't a Linux program, so exported games aren't run.
set(EVE_LINUX_EXPORT_TEST_MODE "")
if(APPLE)
 set(EVE_LINUX_EXPORT_TEST_MODE "--no-run")
elseif(LOTA_DESKTOP AND TARGET SDL3::SDL3)
 set(EVE_LINUX_EXPORT_TEST_MODE "$<TARGET_FILE:SDL3::SDL3>")
endif()
add_executable(evengine-linux-export-cli editor/tests/linux_export_cli.cpp)
target_link_libraries(evengine-linux-export-cli PRIVATE eve-export)
if(Python3_Interpreter_FOUND AND NOT WIN32)
 add_test(NAME studio-linux-export COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/tests/linux_export_test.py" "$<TARGET_FILE:evengine-linux-export-cli>" "$<TARGET_FILE:lota-studio-runtime>" "${CMAKE_CURRENT_SOURCE_DIR}" ${EVE_LINUX_EXPORT_TEST_MODE})
endif()
add_executable(evengine-web-export-cli editor/tests/web_export_cli.cpp)
target_link_libraries(evengine-web-export-cli PRIVATE eve-export)
if(Python3_Interpreter_FOUND)
 add_test(NAME studio-web-export COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/tests/web_export_test.py" "$<TARGET_FILE:evengine-web-export-cli>" "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
add_executable(evengine-world-tests editor/tests/world_runtime_test.cpp)
target_link_libraries(evengine-world-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-world COMMAND evengine-world-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Lantern-Isles.eve" "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Frontier-Watch.eve" "${CMAKE_CURRENT_BINARY_DIR}")
add_executable(evengine-style-tests editor/tests/styles_runtime_test.cpp)
target_link_libraries(evengine-style-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-styles COMMAND evengine-style-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Lantern-Isles.eve" "${CMAKE_CURRENT_BINARY_DIR}")
add_executable(evengine-sector3d-tests editor/tests/sector3d_runtime_test.cpp)
target_link_libraries(evengine-sector3d-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-sector3d COMMAND evengine-sector3d-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Sector-Keep.eve" "${CMAKE_CURRENT_BINARY_DIR}")
if(Python3_Interpreter_FOUND)
 add_test(NAME studio-world-loader COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/tests/world_loader_test.py" "$<TARGET_FILE:lota-studio-runtime>" "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Lantern-Isles.eve")
endif()
add_executable(evengine-export-settings-tests editor/tests/export_settings_runtime_test.cpp)
target_link_libraries(evengine-export-settings-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-export-settings COMMAND evengine-export-settings-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Frontier-Watch.eve" "${CMAKE_CURRENT_BINARY_DIR}")
add_executable(evengine-expansion-tests editor/tests/expansion_runtime_test.cpp)
target_link_libraries(evengine-expansion-tests PRIVATE EveNGINE::Studio)
add_test(NAME studio-expansion COMMAND evengine-expansion-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Frontier-Watch.eve" "${CMAKE_CURRENT_BINARY_DIR}")
if(Python3_Interpreter_FOUND)
 add_test(NAME studio-expansion-loader COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/tests/expansion_loader_test.py" "$<TARGET_FILE:lota-studio-runtime>" "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Frontier-Watch.eve")
endif()
if(Python3_Interpreter_FOUND)
 add_test(NAME studio-adventure-loader COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/tests/adventure_loader_test.py" "$<TARGET_FILE:lota-studio-runtime>" "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Adventure-Candidate.eve")
endif()

if(TARGET evengine-studio AND Python3_Interpreter_FOUND)
 find_program(EVE_XVFB_RUN xvfb-run)
 if(EVE_XVFB_RUN OR DEFINED ENV{DISPLAY} OR DEFINED ENV{WAYLAND_DISPLAY})
  add_test(NAME linux-studio COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/tests/linux_studio_test.py" "$<TARGET_FILE:evengine-studio>" "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Frontier-Watch.eve")
  set_tests_properties(linux-studio PROPERTIES TIMEOUT 240 ENVIRONMENT "SDL_AUDIODRIVER=dummy")
 endif()
endif()

# ---- EveNGINE Studio 3D (standalone native SDL3 + Dear ImGui sector editor) ----
add_library(eve-studio3d-model STATIC studio3d/project3d.cpp studio3d/assets3d.cpp)
target_include_directories(eve-studio3d-model PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/studio3d")
target_link_libraries(eve-studio3d-model PUBLIC EveNGINE::Studio)

add_executable(evengine-studio3d-model-tests editor/tests/studio3d_model_test.cpp)
target_link_libraries(evengine-studio3d-model-tests PRIVATE eve-studio3d-model)
add_test(NAME studio-3d-model COMMAND evengine-studio3d-model-tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Sector-Keep.eve" "${CMAKE_CURRENT_BINARY_DIR}")

if(LOTA_DESKTOP)
 option(EVE_STUDIO_3D "Build standalone EveNGINE Studio 3D (native SDL3 + Dear ImGui)" ON)
 if(EVE_STUDIO_3D)
  include(FetchContent)
  FetchContent_Declare(dear_imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9.tar.gz
    URL_HASH SHA256=3872a5f90df78fced023c1945f4466b654fd74573370b77b17742149763a7a7c
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(dear_imgui)
  add_library(eve-imgui STATIC
    ${dear_imgui_SOURCE_DIR}/imgui.cpp
    ${dear_imgui_SOURCE_DIR}/imgui_draw.cpp
    ${dear_imgui_SOURCE_DIR}/imgui_tables.cpp
    ${dear_imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${dear_imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${dear_imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
  target_include_directories(eve-imgui PUBLIC ${dear_imgui_SOURCE_DIR} ${dear_imgui_SOURCE_DIR}/backends)
  target_link_libraries(eve-imgui PUBLIC LotA::Platform)
  if(APPLE)
   target_include_directories(eve-imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/engine/vendor/include")
  endif()

  if(APPLE)
   add_executable(EveNGINEStudio3D MACOSX_BUNDLE studio3d/main.cpp)
   target_link_libraries(EveNGINEStudio3D PRIVATE eve-studio3d-model eve-imgui LotA::Platform)
   set_target_properties(EveNGINEStudio3D PROPERTIES
     OUTPUT_NAME "EveNGINE-Studio-3D"
     MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/studio3d/Info.plist")
   add_dependencies(EveNGINEStudio3D lota-studio-runtime)
   add_custom_target(evengine-studio3d-resources ALL
     COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/native/Studio.icns" "$<TARGET_BUNDLE_DIR:EveNGINEStudio3D>/Contents/Resources/Studio.icns"
     COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/font.pam" "$<TARGET_BUNDLE_DIR:EveNGINEStudio3D>/Contents/Resources/font.pam"
     COMMAND ${CMAKE_COMMAND} -E copy "${dear_imgui_SOURCE_DIR}/misc/fonts/DroidSans.ttf" "$<TARGET_BUNDLE_DIR:EveNGINEStudio3D>/Contents/Resources/DroidSans.ttf"
     COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Sector-Keep.eve" "$<TARGET_BUNDLE_DIR:EveNGINEStudio3D>/Contents/Resources/Sector-Keep.eve"
     COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:lota-studio-runtime>" "$<TARGET_BUNDLE_DIR:EveNGINEStudio3D>/Contents/Resources/Runtime"
     COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/engine/vendor/SDL3.framework" "$<TARGET_BUNDLE_DIR:EveNGINEStudio3D>/Contents/Frameworks/SDL3.framework"
     DEPENDS EveNGINEStudio3D lota-studio-runtime)
   set(EVE_STUDIO_3D_BIN "$<TARGET_FILE:EveNGINEStudio3D>")
  else()
   add_executable(evengine-studio-3d studio3d/main.cpp)
   target_link_libraries(evengine-studio-3d PRIVATE eve-studio3d-model eve-imgui LotA::Platform)
   if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set_target_properties(evengine-studio-3d PROPERTIES BUILD_RPATH_USE_ORIGIN ON BUILD_RPATH "$ORIGIN/lib")
    target_link_options(evengine-studio-3d PRIVATE -static-libstdc++ -static-libgcc)
   endif()
   add_custom_command(TARGET evengine-studio-3d POST_BUILD
     COMMAND ${CMAKE_COMMAND} -E copy "${dear_imgui_SOURCE_DIR}/misc/fonts/DroidSans.ttf" "$<TARGET_FILE_DIR:evengine-studio-3d>/DroidSans.ttf")
   set(EVE_STUDIO_3D_BIN "$<TARGET_FILE:evengine-studio-3d>")
  endif()
  add_test(NAME studio-3d-smoke COMMAND "${EVE_STUDIO_3D_BIN}" --smoke "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Sector-Keep.eve")
  set_tests_properties(studio-3d-smoke PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software")
  if(Python3_Interpreter_FOUND)
   add_test(NAME studio-3d-ui-hidpi COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/tests/studio3d_ui_test.py" "${EVE_STUDIO_3D_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/Sector-Keep.eve" "${CMAKE_CURRENT_BINARY_DIR}/studio3d-shots")
   set_tests_properties(studio-3d-ui-hidpi PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy;SDL_RENDER_DRIVER=software")
  endif()
 endif()
endif()
