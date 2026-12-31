add_executable(test_simulation
    test_simulation.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/BresenhamPID.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/ProfileEngine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/AITuner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/CalibrationTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/SafetyMonitor.cpp
)
target_link_libraries(test_simulation unity)
add_test(NAME test_simulation COMMAND test_simulation)
