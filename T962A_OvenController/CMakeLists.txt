cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(OvenController)

# Create versioned copies of the firmware. This must depend on .bin_timestamp,
# which ESP-IDF writes after generating OvenController.bin; the .elf is linked
# before the .bin exists.
idf_build_get_property(python PYTHON)
set(firmware_stamp "${CMAKE_BINARY_DIR}/.versioned_firmware_stamp")
add_custom_command(
    OUTPUT "${firmware_stamp}"
    COMMAND ${python} "${CMAKE_SOURCE_DIR}/rename_firmware.py" "${CMAKE_BINARY_DIR}"
    COMMAND ${CMAKE_COMMAND} -E touch "${firmware_stamp}"
    DEPENDS
        "${CMAKE_BINARY_DIR}/.bin_timestamp"
        "${CMAKE_SOURCE_DIR}/rename_firmware.py"
        "${CMAKE_SOURCE_DIR}/main/Config.h"
    COMMENT "Creating versioned firmware copies..."
    VERBATIM
)
add_custom_target(versioned_firmware ALL DEPENDS "${firmware_stamp}")
add_dependencies(versioned_firmware gen_project_binary)
