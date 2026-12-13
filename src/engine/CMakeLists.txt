find_path(MINIAUDIO_INCLUDE_DIRS "miniaudio.h" REQUIRED)
find_path(RUBBERBAND_INCLUDE_DIR "rubberband/RubberBandStretcher.h" REQUIRED)
find_library(RUBBERBAND_LIB rubberband REQUIRED)
find_path(ASIOSDK_DIR "asiosdk/common/asio.h" REQUIRED)
set(ASIO_ROOT ${ASIOSDK_DIR}/asiosdk)

# Steinberg ASIO SDK host sources (GPLv3). Third-party code: warnings off.
add_library(fdj_asio_sdk STATIC
  ${ASIO_ROOT}/common/asio.cpp
  ${ASIO_ROOT}/host/asiodrivers.cpp
  ${ASIO_ROOT}/host/pc/asiolist.cpp
)
target_include_directories(fdj_asio_sdk PUBLIC SYSTEM ${ASIO_ROOT}/common ${ASIO_ROOT}/host ${ASIO_ROOT}/host/pc)
target_compile_options(fdj_asio_sdk PRIVATE /W0)
target_link_libraries(fdj_asio_sdk PUBLIC ole32 uuid advapi32)

add_library(fdj_engine STATIC
  audio_device.cpp audio_device.h
  asio_device.cpp asio_device.h
  track.cpp track.h
  deck.cpp deck.h
  sampler.cpp sampler.h
  recorder.cpp recorder.h
  engine.cpp engine.h
)
target_include_directories(fdj_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. SYSTEM ${MINIAUDIO_INCLUDE_DIRS} ${RUBBERBAND_INCLUDE_DIR})
target_link_libraries(fdj_engine PUBLIC fdj_dsp fdj_fx fdj_asio_sdk ${RUBBERBAND_LIB} mfplat mfreadwrite mfuuid propsys)
