#include "RecipeList.h"
#include <stdio.h>
#include <string.h>

static const char NAME_CHARS[] =
    " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.";

int findRecipe(const ReflowRecipe* recipes, int count, const char* name) {
    for (int i = 0; i < count; i++) {
        if (strcmp(recipes[i].name, name) == 0)
            return i;
    }
    return -1;
}

void makeNewRecipeName(const ReflowRecipe* recipes, int count, char (&name)[MAX_RECIPE_NAME_LEN]) {
    // One of count + 1 different names is always unused
    for (int number = 1; number <= count + 1; number++) {
        snprintf(name, sizeof(name), "New%d", number);
        if (findRecipe(recipes, count, name) < 0)
            return;
    }
}

bool removeRecipe(ReflowRecipe* recipes, int32_t& count, int index) {
    if (index < 0 || index >= count)
        return false;
    for (int i = index; i < count - 1; i++)
        recipes[i] = recipes[i + 1];
    count--;
    return true;
}

const char* renameRecipe(ReflowRecipe* recipes, int count, int index, const char* newName) {
    if (index < 0 || index >= count)
        return "Recipe not found";
    char name[MAX_RECIPE_NAME_LEN];
    snprintf(name, sizeof(name), "%s", newName);
    trimName(name);
    if (name[0] == '\0')
        return "Name is empty";
    const int existing = findRecipe(recipes, count, name);
    if (existing >= 0 && existing != index)
        return "Name already used";
    memcpy(recipes[index].name, name, sizeof(name));
    return nullptr;
}

void padName(char (&name)[MAX_RECIPE_NAME_LEN]) {
    name[MAX_RECIPE_NAME_LEN - 1] = '\0';
    const size_t length = strlen(name);
    memset(name + length, ' ', MAX_RECIPE_NAME_LEN - 1 - length);
}

void trimName(char (&name)[MAX_RECIPE_NAME_LEN]) {
    size_t end = strlen(name);
    while (end > 0 && name[end - 1] == ' ')
        end--;
    name[end] = '\0';
    const size_t start = strspn(name, " ");
    memmove(name, name + start, end - start + 1);
}

char stepNameChar(char c, int step) {
    const int count = sizeof(NAME_CHARS) - 1;
    const char* found = c ? strchr(NAME_CHARS, c) : nullptr;
    const int index = found ? (int)(found - NAME_CHARS) : 0;
    return NAME_CHARS[(index + step + count) % count];
}

int nextNamePosition(const char (&paddedName)[MAX_RECIPE_NAME_LEN], int position) {
    int length = (int)strlen(paddedName);
    const int last = length - 1;
    while (length > 0 && paddedName[length - 1] == ' ')
        length--;
    return position < length && position < last ? position + 1 : 0;
}
