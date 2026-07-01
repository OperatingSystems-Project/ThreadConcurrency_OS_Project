#ifndef TRADUTTORE_H
#define TRADUTTORE_H

#include "restaurant.h"

int parse_menu(const char *filename, Dish *menu_array, int *menu_size);
int parse_resources(const char *filename, KitchenResource *res_array, int *res_size);

#endif 
