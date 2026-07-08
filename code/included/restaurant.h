#ifndef RESTAURANT_H
#define RESTAURANT_H

#include <pthread.h>

#define MAX_NAME_LEN 64  //massimo reale=19, impostiamo 64 per dare margine futuro
#define MAX_REQ_PER_DISH 10  //stessa cosa che vale per sopra
#define MAX_RESOURCE_GROUPS 20 //ipotetico massimo di tipologie di risorse (righe di resources.csv) 

#define MAX_MENU_SIZE 50

// MAX_RESOURCES_SIZE non è più "numero di righe di resources.csv" ma "numero massimo
// di UNITA' FISICHE totali" (es. resources.csv con burner,4 genera 4 struct Resource
// distinte, una per bruciatore). Con le quantità attuali del csv la somma è 27,
// quindi 20 non basterebbe più: alziamo il limite lasciando margine futuro.
#define MAX_RESOURCES_SIZE 64

//costanti solo in fase di testing
#define PRINT_ALL 1

typedef struct {
    pthread_mutex_t mutex_res;
    int consecutive_dirty_uses;
} ResourceUnit;

typedef struct {
    char name[MAX_NAME_LEN];
    int clean_time;
    int total_quantity;
    ResourceUnit units[MAX_RESOURCES_SIZE];
} ResourceGroup;

typedef struct {
    char name[MAX_NAME_LEN];
    int price;
    int cooking_time;
    char required_resources[MAX_REQ_PER_DISH][MAX_NAME_LEN];
    int req_count; // Quante risorse diverse servono
    int ID_client; 
} Dish;

void converti_env(int *var, char *env_var);

#endif 
