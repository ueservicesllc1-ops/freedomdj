add_library(fdj_video STATIC video_player.cpp video_player.h)
target_include_directories(fdj_video PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(fdj_video PUBLIC d3d11 mfplat mfreadwrite mfuuid propsys)
