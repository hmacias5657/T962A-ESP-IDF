set(MAIN ${CMAKE_CURRENT_SOURCE_DIR}/../../main)
add_executable(test_calibration
    test_calibration.cpp
    ${MAIN}/AITuner.cpp
    ${MAIN}/CalibrationTest.cpp
    ${MAIN}/ProfileEngine.cpp
    ${MAIN}/RecipeCalibration.cpp
    ${MAIN}/RecipeRecord.cpp
)
target_link_libraries(test_calibration unity)
add_test(NAME test_calibration COMMAND test_calibration)
