find_package(imgui CONFIG REQUIRED)

add_executable(freedomdj WIN32
  main.cpp
  app.cpp
  app.h
  widgets.cpp
  widgets.h
)
target_include_directories(freedomdj PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(freedomdj PRIVATE
  fdj_engine
  fdj_analysis
  fdj_library
  fdj_video
  imgui::imgui
  d3d11
  dxgi
  comdlg32
  shell32
  winmm
)
