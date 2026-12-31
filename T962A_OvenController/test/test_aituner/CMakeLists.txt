add_executable(test_aituner
    test_aituner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/AITuner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/CalibrationTest.cpp
)
target_link_libraries(test_aituner unity)
target_include_directories(test_aituner PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main
    ${CMAKE_CURRENT_SOURCE_DIR}/../../stubs
)
add_test(NAME test_aituner COMMAND test_aituner)
