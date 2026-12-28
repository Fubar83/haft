cmake_minimum_required(VERSION 3.24)
project(haft LANGUAGES CXX)

if(NOT MSVC)
  message(FATAL_ERROR "haft currently targets MSVC")
endif()

include(cmake/settings.cmake)

# --- Shaders are compiled at build time, so apps never load d3dcompiler ------
file(GLOB FXC_DIRS "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/10.*/x64")
list(SORT FXC_DIRS COMPARE NATURAL ORDER DESCENDING)
find_program(FXC fxc HINTS ${FXC_DIRS} REQUIRED)

set(GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${GEN})
foreach(stage vs ps)
  add_custom_command(
    OUTPUT ${GEN}/ui_${stage}.h
    COMMAND ${FXC} /nologo /O3 /Qstrip_reflect /Qstrip_debug /T ${stage}_4_0 /E ${stage}_main
            /Vn g_${stage} /Fh ${GEN}/ui_${stage}.h ${CMAKE_CURRENT_SOURCE_DIR}/src/ui.hlsl
    DEPENDS src/ui.hlsl VERBATIM)
endforeach()

add_library(haft STATIC
  include/haft.h src/internal.h
  src/gfx.cpp src/text.cpp src/ui.cpp src/widgets.cpp src/app.cpp
  src/entry.cpp src/drag.cpp src/images.cpp src/popup.cpp src/tabs.cpp src/hotkey.cpp
  ${GEN}/ui_vs.h ${GEN}/ui_ps.h)
target_compile_features(haft PUBLIC cxx_std_20)
target_include_directories(haft PUBLIC include PRIVATE src ${GEN})
target_compile_definitions(haft PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _HAS_EXCEPTIONS=0 _USE_STD_VECTOR_ALGORITHMS=0)
target_compile_options(haft PUBLIC /W4 /utf-8 /GR- /EHs-c- /fp:fast
  $<$<CONFIG:Release>:/O1 /Ob1 /GL /Gy /Gw /GS- /Zc:inline /Zc:threadSafeInit->)
target_link_libraries(haft PUBLIC d3d11 dxgi dcomp dwrite dwmapi user32 gdi32 imm32 advapi32 ole32 shell32)
# Hybrid CRT: static vcruntime, OS-provided ucrtbase.dll. No redistributable needed.
target_link_options(haft PUBLIC
  $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF /INCREMENTAL:NO /ENTRY:haft_entry /MERGE:.pdata=.rdata /MERGE:_RDATA=.rdata /MERGE:.CRT=.rdata /NODEFAULTLIB:libucrt.lib /DEFAULTLIB:ucrt.lib /DEFAULTLIB:libvcruntime.lib /DEFAULTLIB:libcmt.lib>)

if(PROJECT_IS_TOP_LEVEL)
  add_executable(hello WIN32 examples/hello.cpp)
  target_link_libraries(hello PRIVATE haft)
  add_executable(starter WIN32 examples/starter.cpp)
  target_link_libraries(starter PRIVATE haft)
endif()
