# Fails the build if a released CoD2x IWD file is not the released one (IWD_RELEASED_SHA256_<name> in CMakeLists.txt).
#   cmake -DFILE=<path of the .iwd> -DSHA256=<sha256 of the released file> -P check_released_iwd.cmake
file(SHA256 "${FILE}" ACTUAL)
if(NOT ACTUAL STREQUAL "${SHA256}")
    message(FATAL_ERROR
        "\n${FILE} was changed, but it is a released CoD2x IWD file - players have it and it must stay the same.\n"
        "  sha256 of the released file: ${SHA256}\n"
        "  sha256 of this file:         ${ACTUAL}\n"
        "Restore it (git checkout -- <file>) and put the new content into the IWD in work, or into a new one with the next number.\n")
endif()
