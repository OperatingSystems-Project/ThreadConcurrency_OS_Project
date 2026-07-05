#ifndef RESTAURANT_H
#define RESTAURANT_H

#include <stdbool.h>

#define MAX_NAME_LEN 64  //massimo reale=19, impostiamo 64 per dare margine futuro
#define MAX_REQ_PER_DISH 10  //stessa cosa che vale per sopra
#define MAX_MENU_SIZE 50
#define MAX_RESOURCES_SIZE 20

//struct per ingrediente all'interno del piatto
typedef struct {
    char resource_name[MAX_NAME_LEN];
    int quantity;
} ResourceReq;

//struct per piatto
typedef struct {
    char name[MAX_NAME_LEN];
    int price;
    int cooking_time;
    ResourceReq requirements[MAX_REQ_PER_DISH];
    int req_count; //effettivi richiesti
} Dish;

//struct per singola risorsa cucina
typedef struct {
    char name[MAX_NAME_LEN];
    int total_quantity;
    int available_quantity;
    int clean_time;
    bool dirty;
    int consecutive_dirty_uses;
    
    
} KitchenResource;

#endif 
