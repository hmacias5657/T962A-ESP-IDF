# The complete firmware except main.cpp, with a simulated oven, keys, display and flash
set(MAIN ${CMAKE_CURRENT_SOURCE_DIR}/../../main)
add_executable(test_system
    test_system.cpp
    ${MAIN}/AITuner.cpp
    ${MAIN}/BresenhamPID.cpp
    ${MAIN}/ButtonDebouncer.cpp
    ${MAIN}/Buzzer.cpp
    ${MAIN}/CalibrationTest.cpp
    ${MAIN}/DisplayRenderer.cpp
    ${MAIN}/OvenControl.cpp
    ${MAIN}/OvenUi.cpp
    ${MAIN}/ProfileEngine.cpp
    ${MAIN}/RecipeCalibration.cpp
    ${MAIN}/RecipeList.cpp
    ${MAIN}/RecipeRecord.cpp
    ${MAIN}/SafetyMonitor.cpp
    ${MAIN}/Storage.cpp
)
target_link_libraries(test_system unity u8g2)
# Lets the test read the texts on the screen
target_compile_definitions(test_system PRIVATE u8g2_DrawStr=recordedDrawStr)
target_compile_options(test_system PRIVATE -O2)
add_test(NAME test_system COMMAND test_system)
