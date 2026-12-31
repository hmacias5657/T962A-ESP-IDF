add_executable(test_buttons
    test_buttons.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/ButtonDebouncer.cpp
)
target_link_libraries(test_buttons unity)
add_test(NAME test_buttons COMMAND test_buttons)
