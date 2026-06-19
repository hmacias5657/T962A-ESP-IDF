add_executable(test_profile_engine
    test_profile_engine.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/ProfileEngine.cpp
)
target_link_libraries(test_profile_engine unity)
target_include_directories(test_profile_engine PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main
    ${CMAKE_CURRENT_SOURCE_DIR}/../../stubs
)
add_test(NAME test_profile_engine COMMAND test_profile_engine)
