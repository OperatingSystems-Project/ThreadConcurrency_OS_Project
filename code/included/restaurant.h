#ifndef RESTAURANT_H
#define RESTAURANT_H

#include <pthread.h>


#define MAX_NAME_LEN 64  //massimo reale=19, impostiamo 64 per dare margine futuro
#define MAX_REQ_PER_DISH 10  //stessa cosa che vale per sopra
#define MAX_MENU_SIZE 50
#define MAX_RESOURCES_SIZE 20

//struct per singola risorsa cucina
typedef struct {
    char name[MAX_NAME_LEN];
    pthread_mutex_t mutex_res;
    int clean_time;
    int consecutive_dirty_uses;
} Resource;

//struct per piatto
typedef struct {
    char name[MAX_NAME_LEN];
    int price;
    int cooking_time;
    Resource resources[MAX_REQ_PER_DISH];
    int ID_client; 
} Dish;





















#endif 
