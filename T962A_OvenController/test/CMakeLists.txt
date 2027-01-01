cmake_minimum_required(VERSION 3.14)
project(OvenControllerTests C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Unity test framework (ThrowTheSwitch)
include(FetchContent)
FetchContent_Declare(
  unity
  GIT_REPOSITORY https://github.com/ThrowTheSwitch/Unity.git
  GIT_TAG        v2.6.0
)
FetchContent_MakeAvailable(unity)

# Include source and stub directories
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../main)
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/stubs)

# Enable CTest before registering tests
enable_testing()

# Add test subdirectories
add_subdirectory(test_profile_engine)
add_subdirectory(test_aituner)
add_subdirectory(test_pid_math)
add_subdirectory(test_temperature)
add_subdirectory(test_pins)
add_subdirectory(test_simulation)
add_subdirectory(test_buzzer)
add_subdirectory(test_storage)
add_subdirectory(test_display)
add_subdirectory(test_recipe_list)
add_subdirectory(test_buttons)
add_subdirectory(test_flash)
add_subdirectory(test_system)
add_subdirectory(test_calibration)
