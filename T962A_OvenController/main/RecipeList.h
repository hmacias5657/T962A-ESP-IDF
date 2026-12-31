#pragma once

#include "SharedData.h"
#include <stdint.h>

// Position of the recipe with this name, or -1
int findRecipe(const ReflowRecipe* recipes, int count, const char* name);
// First unused name of the form "New1"
void makeNewRecipeName(const ReflowRecipe* recipes, int count, char (&name)[MAX_RECIPE_NAME_LEN]);
bool removeRecipe(ReflowRecipe* recipes, int32_t& count, int index);
// Returns nullptr if the recipe was renamed, or else the reason why not
const char* renameRecipe(ReflowRecipe* recipes, int count, int index, const char* newName);

// Name editor. While editing, the name is filled up with spaces to its maximum length.
void padName(char (&name)[MAX_RECIPE_NAME_LEN]);
void trimName(char (&name)[MAX_RECIPE_NAME_LEN]);
char stepNameChar(char c, int step); // step is 1 or -1
// Next position to edit. Returns to the start after the first unused one.
int nextNamePosition(const char (&paddedName)[MAX_RECIPE_NAME_LEN], int position);
