#ifndef TRADUTTORE_H
#define TRADUTTORE_H

#include "restaurant.h"

int translate_menu(const char *filename, Dish *menu_array, int *menu_size);
int translate_resources(const char *filename, KitchenResource *res_array, int *res_size);

#endif 
