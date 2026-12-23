cmake_minimum_required(VERSION 4.2)
project(BZViewer LANGUAGES C CXX)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX WINVER=0x0A00 _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS)
add_compile_options(/utf-8 /Gy /Gw /MP /Zc:preprocessor)
set(deps ${CMAKE_BINARY_DIR}/deps)
set(flux ${deps}/fluxent)
set(rt ${deps}/cwinrt)
file(GLOB_RECURSE sources ${flux}/src/*.c ${deps}/xent-core/src/*.c ${deps}/xent-kit/src/*.c ${rt}/rt/*.c)
list(FILTER sources EXCLUDE REGEX "/src/hot/")
foreach(ns Foundation UI.Composition UI.Composition.Interactions UI.ViewManagement UI.Notifications Data.Xml.Dom Globalization Globalization.DateTimeFormatting Globalization.NumberFormatting Data.Text UI.Input)
  list(APPEND sources ${rt}/include/cwinrt/impl/Windows.${ns}.impl.c)
endforeach()
list(REMOVE_ITEM sources ${flux}/src/graphics/flux_graphics.c)
# ResizeBuffers preserves the chosen SDR/FP16 format. Query it when recreating D2D targets.
file(READ "${flux}/src/graphics/flux_graphics.c" gfx_source)
string(REPLACE "bp.pixelFormat.format    = DXGI_FORMAT_B8G8R8A8_UNORM;" "DXGI_SWAP_CHAIN_DESC1 sc; IDXGISwapChain1_GetDesc1(gfx->swap_chain, &sc); bp.pixelFormat.format = sc.Format;" gfx_source "${gfx_source}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/bz_flux.inc" CONTENT "@gfx_source@" @ONLY)
add_library(fluxent STATIC ${sources} src/host.c src/graphics.c)
target_include_directories(fluxent PRIVATE ${CMAKE_BINARY_DIR} ${flux}/include ${flux}/src ${flux}/thirdparty/c_d2d_dwrite ${deps}/xent-core/include ${deps}/xent-kit/include ${deps}/xent-kit/src ${rt}/include)
target_compile_definitions(fluxent PRIVATE COBJMACROS XENT_ENABLE_SIMD=1 XENT_ISPC_ENABLED=0)
target_compile_options(fluxent PRIVATE /std:clatest /wd4201 /wd4996 /O1)
target_link_libraries(fluxent PUBLIC user32 gdi32 dcomp d2d1 d3d11 dxgi dwrite dwmapi ole32 oleaut32 uuid uxtheme imm32 advapi32 shell32 coremessaging uiautomationcore runtimeobject windowscodecs)
add_executable(BZViewer WIN32 src/main.cpp src/bzviewer.rc)
target_compile_options(BZViewer PRIVATE /std:c++23preview /permissive- /W4)
target_link_libraries(BZViewer PRIVATE fluxent comctl32 comdlg32 psapi windowsapp shcore shlwapi propsys)
target_link_options(BZViewer PRIVATE /OPT:REF /OPT:ICF)

target_include_directories(BZViewer PRIVATE ${deps}/jpeg/src)
target_link_libraries(BZViewer PRIVATE ${CMAKE_BINARY_DIR}/jpeg/Release/turbojpeg-static.lib)
add_executable(verify tools/verify.cpp)
target_include_directories(verify PRIVATE src ${deps}/jpeg/src)
target_compile_options(verify PRIVATE /std:c++23preview /permissive- /W4)
target_link_libraries(verify PRIVATE windowscodecs ole32 ${CMAKE_BINARY_DIR}/jpeg/Release/turbojpeg-static.lib)
add_executable(probe tools/probe.cpp)
target_include_directories(probe PRIVATE src ${deps}/jpeg/src)
target_compile_options(probe PRIVATE /std:c++23preview /permissive- /W4)
target_link_libraries(probe PRIVATE windowscodecs ole32 ${CMAKE_BINARY_DIR}/jpeg/Release/turbojpeg-static.lib)
# The optional JPEG gain-map decoder runs outside the UI process. Reuse the
# existing libjpeg-turbo implementation rather than build another copy.
set(uhdr ${deps}/uhdr)
set(io ${uhdr}/third_party/image_io)
file(GLOB uhdr_sources ${uhdr}/lib/src/*.cpp ${io}/src/*/*.cc)
add_executable(bzuhdr tools/bzuhdr.cpp ${uhdr_sources})
target_include_directories(bzuhdr PRIVATE ${uhdr} ${uhdr}/lib/include ${io}/includes ${io}/src/modp_b64 ${io}/src/modp_b64/modp_b64 ${deps}/jpeg/src ${CMAKE_BINARY_DIR}/jpeg)
target_compile_options(bzuhdr PRIVATE /std:c++17 /O1)
target_compile_definitions(bzuhdr PRIVATE UHDR_WRITE_ISO)
target_link_libraries(bzuhdr PRIVATE ${CMAKE_BINARY_DIR}/jpeg/Release/turbojpeg-static.lib)
set_target_properties(bzuhdr PROPERTIES RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/Release/codecs")
foreach(target IN ITEMS BZViewer probe)
  target_link_libraries(${target} PRIVATE gdiplus delayimp)
  target_link_options(${target} PRIVATE /DELAYLOAD:gdiplus.dll)
  add_dependencies(${target} bzuhdr)
endforeach()

set(setup_payload_rc "${CMAKE_CURRENT_BINARY_DIR}/setup_payload.rc")
set(setup_payload_manifest "${CMAKE_CURRENT_BINARY_DIR}/setup_payload_manifest.txt")
add_custom_command(
  OUTPUT "${setup_payload_rc}" "${setup_payload_manifest}"
  COMMAND ${CMAKE_COMMAND}
    -DBZVIEWER_EXE=$<TARGET_FILE:BZViewer>
    -DBZUHDR_EXE=$<TARGET_FILE:bzuhdr>
    -DSRC_DIR=${CMAKE_CURRENT_SOURCE_DIR}
    -DOUT_RC=${setup_payload_rc}
    -DOUT_MANIFEST=${setup_payload_manifest}
    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/gen_setup_payload.cmake"
  DEPENDS BZViewer bzuhdr
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/gen_setup_payload.cmake"
  COMMENT "Generating embedded payload resources for BZViewer-Setup"
  VERBATIM
)
add_executable(BZViewer-Setup WIN32 tools/setup_gui.cpp tools/setup.rc "${setup_payload_rc}")
add_dependencies(BZViewer-Setup BZViewer bzuhdr)
target_include_directories(BZViewer-Setup PRIVATE src)
target_compile_options(BZViewer-Setup PRIVATE /std:c++23preview /permissive- /W4)
target_link_libraries(BZViewer-Setup PRIVATE d2d1 dwrite dwmapi windowscodecs ole32 oleaut32 shell32 propsys advapi32 user32 gdi32)
target_link_options(BZViewer-Setup PRIVATE /OPT:REF /OPT:ICF)
