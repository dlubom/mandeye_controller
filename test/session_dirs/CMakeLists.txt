cmake_minimum_required(VERSION 3.13)
project(mandeye_session_dirs_test CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

get_filename_component(MANDEYE_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
find_path(NLOHMANN_JSON_INCLUDE_DIR nlohmann/json.hpp)
if(NOT NLOHMANN_JSON_INCLUDE_DIR)
    message(FATAL_ERROR "nlohmann/json.hpp not found. Install: apt install nlohmann-json3-dev")
endif()

add_executable(test_session_dirs test_session_dirs.cpp ${MANDEYE_ROOT}/code/FileSystemClient.cpp)
target_include_directories(test_session_dirs PRIVATE ${MANDEYE_ROOT}/code ${NLOHMANN_JSON_INCLUDE_DIR})

enable_testing()
add_test(NAME session_dirs COMMAND test_session_dirs ${CMAKE_CURRENT_BINARY_DIR}/session_dirs_work)
