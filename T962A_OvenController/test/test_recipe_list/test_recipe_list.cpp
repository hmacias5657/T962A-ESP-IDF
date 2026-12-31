#include "unity.h"
#include "RecipeList.h"
#include <cstring>

static ReflowRecipe recipes[MAX_RECIPES];
static int32_t count;

static void fill(int n) {
    count = n;
    for (int i = 0; i < n; i++) {
        recipes[i] = ReflowRecipe();
        recipes[i].name[0] = (char)('A' + i);
        recipes[i].peakTemp = 200.0f + i;
    }
}
void setUp(void) {
    fill(4);
}
void tearDown(void) {}

void test_remove_keeps_the_other_recipes(void) {
    TEST_ASSERT_TRUE(removeRecipe(recipes, count, 1));
    TEST_ASSERT_EQUAL_INT(3, count);
    TEST_ASSERT_EQUAL_STRING("A", recipes[0].name);
    TEST_ASSERT_EQUAL_STRING("C", recipes[1].name);
    TEST_ASSERT_EQUAL_STRING("D", recipes[2].name);
    TEST_ASSERT_TRUE(recipes[2].peakTemp == 203.0f);
    TEST_ASSERT_TRUE(removeRecipe(recipes, count, 2));
    TEST_ASSERT_EQUAL_STRING("C", recipes[count - 1].name);
    TEST_ASSERT_FALSE(removeRecipe(recipes, count, 2));
    TEST_ASSERT_FALSE(removeRecipe(recipes, count, -1));
    TEST_ASSERT_EQUAL_INT(2, count);
}

void test_new_name_is_never_in_use(void) {
    count = 0;
    char name[MAX_RECIPE_NAME_LEN];
    for (int i = 0; i < 3; i++) {
        makeNewRecipeName(recipes, count, name);
        strcpy(recipes[count++].name, name);
    }
    TEST_ASSERT_EQUAL_STRING("New3", name);
    removeRecipe(recipes, count, 0);  // leaves New2 and New3
    makeNewRecipeName(recipes, count, name);
    TEST_ASSERT_EQUAL_INT(-1, findRecipe(recipes, count, name));
    TEST_ASSERT_EQUAL_STRING("New1", name);
}

void test_rename(void) {
    TEST_ASSERT_NULL(renameRecipe(recipes, count, 1, "  Lead free   "));
    TEST_ASSERT_EQUAL_STRING("Lead free", recipes[1].name);
    TEST_ASSERT_TRUE(recipes[1].peakTemp == 201.0f);
    TEST_ASSERT_NULL(renameRecipe(recipes, count, 1, "Lead free"));  // unchanged
    TEST_ASSERT_EQUAL_STRING("Name already used", renameRecipe(recipes, count, 1, "C "));
    TEST_ASSERT_EQUAL_STRING("Name is empty", renameRecipe(recipes, count, 1, "     "));
    TEST_ASSERT_NOT_NULL(renameRecipe(recipes, count, 4, "X"));
    TEST_ASSERT_EQUAL_STRING("Lead free", recipes[1].name);
}

void test_name_editor(void) {
    char name[MAX_RECIPE_NAME_LEN] = "Ab";
    padName(name);
    TEST_ASSERT_EQUAL_INT(MAX_RECIPE_NAME_LEN - 1, strlen(name));
    // One position after the last letter can be used, then it returns to the start
    TEST_ASSERT_EQUAL_INT(1, nextNamePosition(name, 0));
    TEST_ASSERT_EQUAL_INT(2, nextNamePosition(name, 1));
    TEST_ASSERT_EQUAL_INT(0, nextNamePosition(name, 2));
    trimName(name);
    TEST_ASSERT_EQUAL_STRING("Ab", name);

    memset(name, 'x', sizeof(name) - 1);
    TEST_ASSERT_EQUAL_INT(MAX_RECIPE_NAME_LEN - 2, nextNamePosition(name, MAX_RECIPE_NAME_LEN - 3));
    TEST_ASSERT_EQUAL_INT(0, nextNamePosition(name, MAX_RECIPE_NAME_LEN - 2));
}

void test_letters_go_round_in_both_directions(void) {
    TEST_ASSERT_EQUAL_CHAR('A', stepNameChar(' ', 1));
    TEST_ASSERT_EQUAL_CHAR(' ', stepNameChar('A', -1));
    TEST_ASSERT_EQUAL_CHAR('A', stepNameChar('?', 1));
    char c = ' ';
    int steps = 0;
    do {
        TEST_ASSERT_EQUAL_CHAR(c, stepNameChar(stepNameChar(c, 1), -1));
        c = stepNameChar(c, 1);
        TEST_ASSERT_TRUE(c >= ' ' && c <= '~');
        steps++;
    } while (c != ' ' && steps < 200);
    TEST_ASSERT_EQUAL_INT(66, steps);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_remove_keeps_the_other_recipes);
    RUN_TEST(test_new_name_is_never_in_use);
    RUN_TEST(test_rename);
    RUN_TEST(test_name_editor);
    RUN_TEST(test_letters_go_round_in_both_directions);
    return UNITY_END();
}
