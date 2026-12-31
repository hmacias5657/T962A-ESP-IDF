add_executable(test_flash
    test_flash.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/Storage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/RecipeRecord.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/RecipeCalibration.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/AITuner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/CalibrationTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/ProfileEngine.cpp
)
target_link_libraries(test_flash unity)
add_test(NAME test_flash COMMAND test_flash)
