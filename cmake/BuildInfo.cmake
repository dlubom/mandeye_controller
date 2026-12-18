# Run both at configure time and before compiling control_program. configure_file
# preserves timestamps when neither the revision nor the tracked files changed.
get_filename_component(source "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(MANDEYE_VERSION unknown)
set(MANDEYE_BUILD unknown)
set(GIT_HASH unknown)
set(GIT_COMMIT unknown)
set(GIT_DIRTY nullptr)
set(deb_version "0~unknown")
set(suffix "")

# An unpacked source tree may itself live inside an unrelated Git repository.
if(EXISTS "${source}/.git")
    execute_process(COMMAND git rev-parse HEAD
        WORKING_DIRECTORY "${source}" OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(COMMAND git describe --tags --match "v[0-9]*" --always --dirty
        WORKING_DIRECTORY "${source}" OUTPUT_VARIABLE description OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(commit MATCHES "^[0-9a-f]+$" AND NOT description STREQUAL "")
        set(GIT_COMMIT "${commit}")
        string(SUBSTRING "${commit}" 0 7 GIT_HASH)
        set(GIT_DIRTY false)
        if(description MATCHES "-dirty$")
            set(GIT_DIRTY true)
            set(suffix "-dirty")
        endif()
        set(MANDEYE_BUILD "${GIT_HASH}${suffix}")
        set(deb_version "0~git${GIT_HASH}")
        # Accept historical v0.82 and future v0.83.0 releases.
        if(description MATCHES "^v([0-9]+[.][0-9]+([.][0-9]+)?)(-([0-9]+)-g[0-9a-f]+)?(-dirty)?$")
            set(MANDEYE_VERSION "${CMAKE_MATCH_1}")
            set(MANDEYE_BUILD "${description}")
            set(deb_version "${MANDEYE_VERSION}")
            if(CMAKE_MATCH_4)
                string(APPEND deb_version "+git${CMAKE_MATCH_4}.${GIT_HASH}")
            endif()
        endif()
        if(GIT_DIRTY)
            string(APPEND deb_version "+dirty")
        endif()
    endif()
endif()

# LAS 1.2 has 32 bytes including the terminator. Keep the revision and dirty flag.
set(laz_id "MANDEYE ${MANDEYE_VERSION}+${GIT_HASH}${suffix}")
string(LENGTH "${laz_id}" length)
if(length GREATER 31 OR MANDEYE_VERSION STREQUAL "unknown")
    set(laz_id "MANDEYE ${GIT_HASH}${suffix}")
endif()

configure_file("${source}/code/build_info.h.in" "${CMAKE_BINARY_DIR}/build_info.h" @ONLY)
configure_file("${source}/cmake/PackageVersion.cmake.in" "${CMAKE_BINARY_DIR}/PackageVersion.cmake" @ONLY)
