# The complete firmware except main.cpp, with a simulated oven, keys, display and flash
set(MAIN ${CMAKE_CURRENT_SOURCE_DIR}/../../main)
add_library(firmware OBJECT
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
target_link_libraries(firmware PUBLIC unity u8g2)
# Lets the tests read the texts on the screen
target_compile_definitions(firmware PUBLIC u8g2_DrawStr=recordedDrawStr)
target_compile_options(firmware PRIVATE -O2)

foreach(name test_system test_control)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} firmware)
    target_compile_options(${name} PRIVATE -O2)
    add_test(NAME ${name} COMMAND ${name})
endforeach()
