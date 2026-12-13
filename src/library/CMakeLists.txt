add_library(fdj_library STATIC library.cpp library.h)
target_include_directories(fdj_library PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
