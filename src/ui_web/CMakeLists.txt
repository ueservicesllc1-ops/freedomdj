find_package(nlohmann_json CONFIG REQUIRED)
find_path(WEBVIEW2_INCLUDE_DIR "WebView2.h" REQUIRED)
find_library(WEBVIEW2_LIB WebView2Loader.dll REQUIRED)

add_executable(freedomdj_pro WIN32
  main.cpp
  media_server.cpp
  media_server.h
  updater.h
  app.rc
)
target_include_directories(freedomdj_pro PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/.. ${WEBVIEW2_INCLUDE_DIR})
target_link_libraries(freedomdj_pro PRIVATE
  fdj_engine
  fdj_analysis
  fdj_library
  nlohmann_json::nlohmann_json
  ${WEBVIEW2_LIB}
  ws2_32
  winhttp
  ole32
  comdlg32
  shell32
  winmm
)
