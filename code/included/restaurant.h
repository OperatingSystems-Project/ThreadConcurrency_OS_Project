#ifndef RESTAURANT_H
#define RESTAURANT_H

#include <pthread.h>


#define MAX_NAME_LEN 64  //massimo reale=19, impostiamo 64 per dare margine futuro
#define MAX_REQ_PER_DISH 10  //stessa cosa che vale per sopra

#define MAX_MENU_SIZE 50

// MAX_RESOURCES_SIZE non è più "numero di righe di resources.csv" ma "numero massimo
// di UNITA' FISICHE totali" (es. resources.csv con burner,4 genera 4 struct Resource
// distinte, una per bruciatore). Con le quantità attuali del csv la somma è 27,
// quindi 20 non basterebbe più: alziamo il limite lasciando margine futuro.
#define MAX_RESOURCES_SIZE 64

//struct per singola risorsa cucina (rappresenta UNA unità fisica, es. un singolo pentolino)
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
