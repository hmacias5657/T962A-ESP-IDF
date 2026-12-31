add_executable(test_pins test_pins.cpp)
target_link_libraries(test_pins unity)
add_test(NAME test_pins COMMAND test_pins)
