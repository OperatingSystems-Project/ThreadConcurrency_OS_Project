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
    k->state.is_closed = 0;

    pthread_mutex_init(&k->sink_mutex, NULL);
    pthread_mutex_init(&k->state.mutex_score, NULL);
    pthread_mutex_init(&k->state.mutex_counters, NULL);
    sem_init(&k->state.sem_free_spots, 0, max_customers);
    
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

    for (int i = 0; i < max_customers; i++) {
        k->customers[i].status = NOT_PRESENT;
        k->customers[i].dishes_served = 0;
        k->customers[i].total_price = 0;
        k->customers[i].order_size = 0;
        pthread_mutex_init(&k->customers[i].mutex_patience, NULL);
    }
    for (int i = 0; i < max_customers; i++) {
        k->customers[i].status = NOT_PRESENT;
    }
}

void *cook_t(void *arg){
    CookArgs *cook_arg = (CookArgs *)arg;
    int cook_id = cook_arg->cook_id;
    Kitchen *kitchen = cook_arg->kitchen;
    printf("Cook thread started, cook_id=%d\n", cook_id);

    while(1){
        sem_wait(&kitchen->cook_queues[cook_id].sem_full);
        pthread_mutex_lock(&kitchen->state.mutex_counters);
        int closed = kitchen->state.is_closed;
        pthread_mutex_unlock(&kitchen->state.mutex_counters);

        if(closed){
            printf("Il cuoco %d ha finito il turno e va a casa.\n", cook_id);
            break;
        }
        
        //qui aggiungeremo la logica del cuoco, estrai ordine, blocco mmutex, cucina, rilascio
    }
    pthread_exit(NULL);
}

void *waiter_t(void *arg){
    WaiterArgs *waiter_arg = (WaiterArgs *)arg;
    int waiter_id = waiter_arg->waiter_id;
    Kitchen *kitchen = waiter_arg->kitchen;
    unsigned int random_seed = waiter_arg->random_seed + waiter_id; //ogni cameriere ha un seme diverso, così non si comportano tutti allo stesso modo
    printf("Waiter thread started, waiter_id=%d\n", waiter_arg->waiter_id);


     while(1){

        pthread_mutex_lock(&kitchen->state.mutex_counters);
        int closed = kitchen->state.is_closed;
        pthread_mutex_unlock(&kitchen->state.mutex_counters);

        if(closed){
            printf("Il cameriere %d ha finito il turno e va a casa.\n", waiter_id);
            break;
        }
        
        //logica del camere, estrai ordine, blocco mmutex, cucina, rilascio
        usleep(100000);
    }
    pthread_exit(NULL);
}

void *customer_t(void *arg){
    CustomerArgs *customer_arg = (CustomerArgs *)arg;
    Customer *customer = customer_arg->customer;
    Kitchen *kitchen = customer_arg->kitchen;
    unsigned int random_seed = customer_arg->random_seed + customer->id; //ogni cliente ha un seme diverso, così non si comportano tutti allo stesso modo

    customer->patience_level = (rand_r(&random_seed) % 100) + 1;

    printf("Customer thread started, customer_id=%d, patience_level=%d\n", customer->id, customer->patience_level);

    //controllo del livello di pazienza
    while(customer->patience_level > 0) {
        
        //1secondo "reale" diviso per game_speed. (1000000 microsecondi)
        usleep(1000000 / kitchen->game_speed); 
        
        pthread_mutex_lock(&customer->mutex_patience);
        customer->patience_level--;
        pthread_mutex_unlock(&customer->mutex_patience);
    }

    //chiusura sicura
    pthread_mutex_lock(&kitchen->state.mutex_counters);
    customer->status = CUSTOMER_LEFT;//cliente se ne va
    kitchen->state.customers_in_restaurant--;
    pthread_mutex_unlock(&kitchen->state.mutex_counters);

    printf("Customer thread lefted, customer_id=%d has run out of patience\n", customer->id);

    //posto libero, incremento il semaforo
    sem_post(&kitchen->state.sem_free_spots);
    pthread_exit(NULL);
}
