find_path(MINIAUDIO_INCLUDE_DIRS "miniaudio.h" REQUIRED)

add_library(fdj_engine STATIC
  audio_device.cpp audio_device.h
  track.cpp track.h
  deck.cpp deck.h
  engine.cpp engine.h
)
target_include_directories(fdj_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. SYSTEM ${MINIAUDIO_INCLUDE_DIRS})
