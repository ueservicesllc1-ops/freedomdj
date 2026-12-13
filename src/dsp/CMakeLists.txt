add_library(fdj_dsp STATIC channel_strip.cpp channel_strip.h biquad.h limiter.h)
target_include_directories(fdj_dsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
