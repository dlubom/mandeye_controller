# mLAZ writer (lossless point-cloud codec, https://gitlab.com/GitMF/mlaz) built from the 3rd/mlaz
# submodule pinned to a release tag. Defines:
#   mlaz_writer       static library with mlaz::Writer (3rd/mlaz/mlaz_writer.h)
#   MLAZ_VERSION      codec version read from 3rd/mlaz/mlaz_core.h (also passed to users as MANDEYE_MLAZ_VERSION)
# Needs zstd and zlib (Debian/Raspberry Pi OS: apt install libzstd-dev zlib1g-dev).
# Other locations: -DCMAKE_PREFIX_PATH="<zstd prefix>;<zlib prefix>".

set(MLAZ_DIR ${CMAKE_CURRENT_LIST_DIR}/../3rd/mlaz)
if(NOT EXISTS ${MLAZ_DIR}/mlaz_writer.cpp)
    message(FATAL_ERROR "3rd/mlaz is empty. Run: git submodule update --init 3rd/mlaz")
endif()

file(STRINGS ${MLAZ_DIR}/mlaz_core.h MLAZ_VERSION_LINE REGEX "constexpr const char\\* VERSION = ")
string(REGEX REPLACE ".*VERSION = \"([0-9.]+)\".*" "\\1" MLAZ_VERSION "${MLAZ_VERSION_LINE}")
if(NOT MLAZ_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "Cannot read the mLAZ version from ${MLAZ_DIR}/mlaz_core.h")
endif()
message(STATUS "mLAZ codec version: ${MLAZ_VERSION}")

find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)
find_path(ZSTD_INCLUDE_DIR zstd.h)
find_library(ZSTD_LIBRARY NAMES zstd)
if(NOT ZSTD_INCLUDE_DIR OR NOT ZSTD_LIBRARY)
    message(FATAL_ERROR "zstd not found. Install: apt install libzstd-dev")
endif()

add_library(mlaz_writer STATIC ${MLAZ_DIR}/mlaz_writer.cpp)
set_property(TARGET mlaz_writer PROPERTY POSITION_INDEPENDENT_CODE ON)
target_include_directories(mlaz_writer PUBLIC ${MLAZ_DIR})
target_include_directories(mlaz_writer PRIVATE ${ZSTD_INCLUDE_DIR})
target_link_libraries(mlaz_writer PRIVATE ${ZSTD_LIBRARY} ZLIB::ZLIB Threads::Threads)
target_compile_options(mlaz_writer PRIVATE -O3)
# Every Raspberry Pi 4/5 and CM4/CM5 core (Cortex-A72/A76) has the ARMv8 CRC32 instructions; NEON is
# part of AArch64. Without +crc the codec falls back to the slower zlib CRC.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    target_compile_options(mlaz_writer PRIVATE -march=armv8-a+crc)
endif()
target_compile_definitions(mlaz_writer INTERFACE MANDEYE_MLAZ_VERSION="${MLAZ_VERSION}")
