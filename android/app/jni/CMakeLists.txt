cmake_minimum_required(VERSION 3.16)
project(WR64MapEditorAndroid C CXX)
set(CMAKE_CXX_STANDARD 17)
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
set(IMGUI_DIR ${ROOT}/third_party/imgui)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
add_subdirectory(${ROOT}/third_party/SDL2 SDL2)
add_library(main SHARED
  ${ROOT}/core/mio0.cpp ${ROOT}/core/wr64.cpp
  ${ROOT}/app/main.cpp ${ROOT}/app/platform_android.cpp ${ROOT}/app/platform_desktop.cpp
  ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/backends/imgui_impl_sdl2.cpp ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
target_compile_definitions(main PRIVATE IMGUI_IMPL_OPENGL_ES2)
target_include_directories(main PRIVATE ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_link_libraries(main SDL2::SDL2 SDL2::SDL2main GLESv2 log android)
