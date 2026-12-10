# Stand-alone check of the mLAZ writer against saveLaz(); needs no LiDAR SDK, GPIO or web server.
#   cmake -S test/mlaz -B build-mlaz-test && cmake --build build-mlaz-test -j
#   python3 test/mlaz/check_save_mlaz.py --test build-mlaz-test/test_save_mlaz --mlaz 3rd/mlaz/mlaz
# SAVE_LAZ_SOURCE: save_laz.cpp to compile (default: code/save_laz.cpp), e.g. from another commit
# with the same saveLaz() signature. To show that LAZ files are unchanged against a build with an older
# signature, run check_save_mlaz.py with --laz-ref on the files that build wrote.
cmake_minimum_required(VERSION 3.13)
project(mandeye_mlaz_test C CXX)
set(CMAKE_CXX_STANDARD 17)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

get_filename_component(MANDEYE_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
set(SAVE_LAZ_SOURCE ${MANDEYE_ROOT}/code/save_laz.cpp CACHE FILEPATH "save_laz.cpp to test against")

add_subdirectory(${MANDEYE_ROOT}/3rd/LASzip LASzip)
include(${MANDEYE_ROOT}/cmake/Mlaz.cmake)
find_path(NLOHMANN_JSON_INCLUDE_DIR nlohmann/json.hpp)
if(NOT NLOHMANN_JSON_INCLUDE_DIR)
    message(FATAL_ERROR "nlohmann/json.hpp not found. Install: apt install nlohmann-json3-dev")
endif()

add_executable(test_save_mlaz test_save_mlaz.cpp ${SAVE_LAZ_SOURCE} ${MANDEYE_ROOT}/code/save_mlaz.cpp)
target_include_directories(test_save_mlaz PRIVATE
    ${MANDEYE_ROOT}/code ${MANDEYE_ROOT}/3rd/LASzip/include ${MANDEYE_ROOT}/3rd/tracy/public ${NLOHMANN_JSON_INCLUDE_DIR})
target_link_libraries(test_save_mlaz PRIVATE laszip mlaz_writer)
