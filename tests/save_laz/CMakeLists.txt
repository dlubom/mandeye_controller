cmake_minimum_required(VERSION 3.13)
project(save_laz_leak_test LANGUAGES C CXX)

set(controller_root "${CMAKE_CURRENT_SOURCE_DIR}/../..")
add_subdirectory("${controller_root}/3rd/LASzip" LASzip EXCLUDE_FROM_ALL)

add_executable(save_laz_test save_laz_test.cpp "${controller_root}/code/save_laz.cpp")
target_compile_features(save_laz_test PRIVATE cxx_std_17)
target_include_directories(save_laz_test PRIVATE
    "${controller_root}/code" "${controller_root}/3rd/LASzip/include" "${controller_root}/3rd/tracy/public")
target_link_libraries(save_laz_test PRIVATE laszip)
target_link_options(save_laz_test PRIVATE -fsanitize=leak)

enable_testing()
add_test(NAME save_laz_success COMMAND save_laz_test success)
add_test(NAME save_laz_open_failure COMMAND save_laz_test open-failure)
