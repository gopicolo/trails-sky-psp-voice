cmake_minimum_required(VERSION 3.16)
project(trails-voice CXX C ASM)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(ATRAC ${ROOT}/third_party/atracdenc/src)
set(GAME ${ROOT}/games/fc)

# Only the ATRAC3 encoder of atracdenc, without its file formats and command line.
add_library(atrac STATIC
  ${ATRAC}/transient_detector.cpp ${ATRAC}/transient_spectral_upsampler.cpp ${ATRAC}/env.cpp
  ${ATRAC}/atrac3denc.cpp ${ATRAC}/atrac/atrac_scale.cpp ${ATRAC}/atrac/atrac_enc_cache.cpp ${ATRAC}/atrac/atrac_psy_common.cpp
  ${ATRAC}/atrac/at1/atrac1.cpp ${ATRAC}/atrac/at3p/at3p_tables.cpp
  ${ATRAC}/atrac/at3/atrac3.cpp ${ATRAC}/atrac/at3/atrac3_bitstream.cpp ${ATRAC}/lib/mdct/mdct.cpp
  ${ATRAC}/lib/bs_encode/encode.cpp ${ATRAC}/lib/bitstream/bitstream.cpp ${ATRAC}/qmf/qmf.cpp
  ${ATRAC}/lib/fft/kissfft_impl/kiss_fft.c ${ATRAC}/lib/fft/kissfft_impl/tools/kiss_fftr.c)
target_include_directories(atrac PUBLIC ${ATRAC} ${ATRAC}/lib ${ATRAC}/lib/fft/kissfft_impl)
target_compile_definitions(atrac PUBLIC kiss_fft_scalar=float NDEBUG)

set(KIRK ${ROOT}/third_party/libkirk)
add_library(kirk STATIC ${KIRK}/AES.c ${KIRK}/SHA1.c ${KIRK}/bn.c ${KIRK}/ec.c ${KIRK}/kirk_engine.c)
target_include_directories(kirk PUBLIC ${KIRK})

set(LZMA ${ROOT}/third_party/lzma)
add_library(lzma STATIC ${LZMA}/7zAlloc.c ${LZMA}/7zArcIn.c ${LZMA}/7zBuf.c ${LZMA}/7zCrc.c ${LZMA}/7zCrcOpt.c ${LZMA}/7zDec.c
  ${LZMA}/7zStream.c ${LZMA}/Bcj2.c ${LZMA}/Bra.c ${LZMA}/Bra86.c ${LZMA}/CpuArch.c ${LZMA}/Delta.c ${LZMA}/Lzma2Dec.c ${LZMA}/LzmaDec.c)
target_include_directories(lzma PUBLIC ${LZMA})

add_library(core STATIC src/util.cpp src/iso.cpp src/falcom.cpp src/terms.cpp src/audio.cpp src/decrypt.cpp src/icon.cpp src/build.cpp src/steam.cpp src/voices.cpp src/download.cpp
  src/resources.S ${ROOT}/third_party/stb/stb_vorbis.c)
target_include_directories(core PUBLIC src PRIVATE ${ROOT}/third_party/stb)
set_source_files_properties(src/resources.S PROPERTIES
  COMPILE_DEFINITIONS "FC_LINES=${GAME}/lines.tsv;FC_BATTLE=${GAME}/battle_voices.txt;FC_EBOOT=${GAME}/eboot.patch;FC_TERMS=${GAME}/terms.tsv"
  OBJECT_DEPENDS "${GAME}/lines.tsv;${GAME}/battle_voices.txt;${GAME}/eboot.patch;${GAME}/terms.tsv")
target_compile_options(core PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall>)
set_source_files_properties(src/icon.cpp PROPERTIES COMPILE_OPTIONS -Wno-unused-function)
find_package(Threads REQUIRED)
target_link_libraries(core atrac kirk lzma Threads::Threads)
if(WIN32)
  target_link_libraries(core winhttp)
endif()

add_executable(trails-voice-cli src/cli.cpp)
target_link_libraries(trails-voice-cli core)

if(WIN32)
  add_compile_definitions(UNICODE _UNICODE _WIN32_WINNT=0x0601)
  enable_language(RC)
  add_executable(TrailsVoice WIN32 src/gui.cpp src/cover.S src/app.rc)
  if(EXISTS ${GAME}/cover.jpg)
    set_source_files_properties(src/cover.S PROPERTIES COMPILE_OPTIONS "-DFC_COVER=\"${GAME}/cover.jpg\"" OBJECT_DEPENDS ${GAME}/cover.jpg)
  endif()
  target_link_libraries(TrailsVoice core gdiplus shlwapi ole32 uuid gdi32 shell32 advapi32)
  target_link_options(TrailsVoice PRIVATE -municode -static -s)
  target_link_options(trails-voice-cli PRIVATE -static -s)
endif()
