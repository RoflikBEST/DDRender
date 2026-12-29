# The bundled decoder-only build cannot export H.264, HEVC or ProRes.
# A local full FFmpeg SDK may be selected with -DDDRENDER_FFMPEG_ROOT=...
set(DDRENDER_FFMPEG_ROOT "" CACHE PATH "Full FFmpeg SDK for DDRender")
if(NOT DDRENDER_FFMPEG_ROOT AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT TARGET_CPU_ARCHITECTURE STREQUAL "arm64")
  set(_sdk "ffmpeg-7.1.1-full_build-shared")
  set(DDRENDER_FFMPEG_ROOT "${PROJECT_BINARY_DIR}/${_sdk}")
  if(NOT EXISTS "${DDRENDER_FFMPEG_ROOT}/bin/avcodec-61.dll")
    set(_archive "${PROJECT_BINARY_DIR}/ffmpeg.zip")
    message(STATUS "Downloading FFmpeg 7.1.1 with the video encoders required for DDRender")
    file(DOWNLOAD
      "https://github.com/GyanD/codexffmpeg/releases/download/7.1.1/${_sdk}.zip"
      "${_archive}"
      EXPECTED_HASH SHA256=9f28727e8b472a04c1d2e520aaa425dca82721b995139b35710091130ea6e699
      TLS_VERIFY ON SHOW_PROGRESS)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E tar xvf "${_archive}"
      WORKING_DIRECTORY "${PROJECT_BINARY_DIR}" RESULT_VARIABLE _unpack OUTPUT_QUIET)
    if(NOT _unpack EQUAL 0)
      message(FATAL_ERROR "Could not unpack FFmpeg. Set DDRENDER_FFMPEG_ROOT to a full FFmpeg SDK.")
    endif()
  endif()
endif()
