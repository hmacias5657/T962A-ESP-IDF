add_executable(test_pid_math
    test_pid_math.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/BresenhamPID.cpp
)
target_link_libraries(test_pid_math unity)
target_include_directories(test_pid_math PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main
    ${CMAKE_CURRENT_SOURCE_DIR}/../../stubs
)
add_test(NAME test_pid_math COMMAND test_pid_math)
