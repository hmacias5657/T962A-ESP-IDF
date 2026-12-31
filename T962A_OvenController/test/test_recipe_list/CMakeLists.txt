add_executable(test_recipe_list
    test_recipe_list.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/RecipeList.cpp
)
target_link_libraries(test_recipe_list unity)
add_test(NAME test_recipe_list COMMAND test_recipe_list)
