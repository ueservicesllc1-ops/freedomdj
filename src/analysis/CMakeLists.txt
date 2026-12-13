add_library(fdj_analysis STATIC analyzer.cpp analyzer.h)
target_include_directories(fdj_analysis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(fdj_analysis PUBLIC fdj_engine)
