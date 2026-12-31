add_executable(test_buzzer
    test_buzzer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/Buzzer.cpp
)
target_link_libraries(test_buzzer unity)
add_test(NAME test_buzzer COMMAND test_buzzer)
