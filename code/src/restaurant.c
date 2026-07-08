#include <stdio.h>
#include <stdlib.h>
#include "../included/parser.h"
#include "../included/error_codes.h"
#include "../included/restaurant.h"



void converti_env(int *var, char *env_var) {
    if (env_var != NULL){
        *var = atoi(env_var);
    } else {
        fprintf(stderr, "ERRORE: variabile d'ambiente non impostata!\n");
        exit (EXIT_FAILURE);       
    }
}

// NB: l'inizializzazione delle risorse (creazione di una ResourceGroup per ogni
// tipo, con le rispettive ResourceUnit e relativi mutex) avviene già interamente
// dentro parse_resources() in parser.c: non serve più una init_resources() a parte.

void init_kitchen(Kitchen *k, Dish *menu, int menu_size, ResourceGroup *resources, int resources_size, int num_cooks, int max_customers, int total_customers, int game_speed) {
    k->menu = menu;
    k->menu_size = menu_size;
    k->resources = resources;
    k->resources_size = resources_size;
    k->num_cooks = num_cooks;
    k->max_customers = max_customers;
    k->game_speed = game_speed;

    pthread_mutex_init(&k->sink_mutex, NULL);
    pthread_mutex_init(&k->state.mutex_score, NULL);
    pthread_mutex_init(&k->state.mutex_counters, NULL);
    
    k->state.score = 0;
    k->state.customers_in_restaurant = 0;
    k->state.customers_spawned = 0;
    k->state.customers_total = total_customers;
    k->state.customers_left_unserved = 0;

    k->cook_queues = malloc(num_cooks * sizeof(CookQueue));
    if (k->cook_queues == NULL) {
        printf("Errore malloc cook_queues");
        exit(EXIT_FAILURE);
    }
    for (int i = 0; i < num_cooks; i++) {
        k->cook_queues[i].head = 0;
        k->cook_queues[i].tail = 0;
        k->cook_queues[i].count = 0;
        pthread_mutex_init(&k->cook_queues[i].mutex_queue, NULL);
        sem_init(&k->cook_queues[i].sem_empty, 0, MAX_COOK_QUEUE);
        sem_init(&k->cook_queues[i].sem_full, 0, 0);
    }

    k->customers = malloc(max_customers * sizeof(Customer));
    if (k->customers == NULL) {
        printf("Errore malloc customers");
        exit(EXIT_FAILURE);
    }
}

