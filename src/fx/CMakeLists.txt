add_library(fdj_fx STATIC fx_rack.cpp fx_rack.h)
target_include_directories(fdj_fx PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
