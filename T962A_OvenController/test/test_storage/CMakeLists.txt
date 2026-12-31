add_executable(test_storage
    test_storage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/RecipeRecord.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/AITuner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/CalibrationTest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/ProfileEngine.cpp
)
target_link_libraries(test_storage unity)
add_test(NAME test_storage COMMAND test_storage)
