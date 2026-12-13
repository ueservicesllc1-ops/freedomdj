find_path(MINIAUDIO_INCLUDE_DIRS "miniaudio.h" REQUIRED)
find_path(RUBBERBAND_INCLUDE_DIR "rubberband/RubberBandStretcher.h" REQUIRED)
find_library(RUBBERBAND_LIB rubberband REQUIRED)

add_library(fdj_engine STATIC
  audio_device.cpp audio_device.h
  track.cpp track.h
  deck.cpp deck.h
  engine.cpp engine.h
)
target_include_directories(fdj_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. SYSTEM ${MINIAUDIO_INCLUDE_DIRS} ${RUBBERBAND_INCLUDE_DIR})
target_link_libraries(fdj_engine PUBLIC fdj_dsp ${RUBBERBAND_LIB})
