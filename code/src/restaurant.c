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

void init_kitchen(Kitchen *k, Menu *menu, ResourceGroup *resources, int resources_size, int num_cooks, int max_customers, int total_customers, int game_speed) {
    k->resources = resources;
    k->resources_size = resources_size;
    k->num_cooks = num_cooks;
    k->max_customers = max_customers;
 
    // --- parte condivisa anche con i thread cliente ---
    k->shared.menu = menu;
    k->shared.game_speed = game_speed;
    k->shared.score = 0;
    pthread_mutex_init(&k->shared.mutex_score, NULL);
    pthread_mutex_init(&k->shared.mutex_counters, NULL);
 
    k->shared.state.customers_in_restaurant = 0;
    k->shared.state.customers_spawned = 0;
    k->shared.state.customers_total = total_customers;
    k->shared.state.customers_left_unserved = 0;
    k->shared.state.is_closed = 0;
    sem_init(&k->shared.state.sem_free_spots, 0, max_customers);
    sem_init(&k->shared.sem_orders, 0, 0);
 
    // --- parte solo "di cucina" ---
    pthread_mutex_init(&k->sink_mutex, NULL);
 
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
        pthread_mutex_lock(&kitchen->shared.mutex_counters);
        int closed = kitchen->shared.state.is_closed;
        pthread_mutex_unlock(&kitchen->shared.mutex_counters);
 
        if(closed){
            printf("Il cuoco %d ha finito il turno e va a casa.\n", cook_id);
            break;
        }
        
        //qui aggiungeremo la logica del cuoco, estrai ordine, blocco mutex, cucina, rilascio
    }
    pthread_exit(NULL);
}

void *waiter_t(void *arg){
    WaiterArgs *waiter_arg = (WaiterArgs *)arg;
    int waiter_id = waiter_arg->waiter_id;
    Kitchen *kitchen = waiter_arg->kitchen;
    unsigned int random_seed = waiter_arg->random_seed + waiter_id; //ogni cameriere ha un seme diverso, così non si comportano tutti allo stesso modo
    int orders_in_queue = 0; //numero di ordini in coda per quel cameriere, inizialmente 0

    printf("Waiter thread started, waiter_id=%d\n", waiter_arg->waiter_id);
 
    while(1){
        //ATTESA PASSIVA: Nessun busy-waiting. Il thread dorme finché sem_pending_orders > 0
        sem_wait(&kitchen->shared.sem_orders);//attesa da modificare quando dovrà intrattenere i clienti (tempo di attesa e poi intrattiene o controlla)

        //SVEGLIA: Controllo se il ristorante sta chiudendo
        pthread_mutex_lock(&kitchen->shared.mutex_counters);
        if(kitchen->shared.state.is_closed){
            pthread_mutex_unlock(&kitchen->shared.mutex_counters);
            printf("Il cameriere %d ha finito il turno e va a casa.\n", waiter_id);
            break;
        }
            
        //CERCA IL CLIENTE: Trova il primo che sta aspettando
        int target_customer_idx = -1;
        
        for (int i = 0; i < kitchen->max_customers; i++) {
            if (kitchen->customers[i].status == CUSTOMER_WAITING) {
                kitchen->customers[i].status = ORDER_TAKEN; //Nessun altro cameriere prenderà lo stesso ordine (atomico)
                target_customer_idx = i;
                break;
            }
        }
        pthread_mutex_unlock(&kitchen->shared.mutex_counters);

        //ELABORA L'ORDINE (Fuori dal mutex globale per non bloccare gli ingressi)
        if (target_customer_idx != -1) {
            Customer *cliente = &kitchen->customers[target_customer_idx];
            printf("--> Cameriere %d ha preso l'ordine del cliente %d\n", waiter_id, cliente->id);
        
        //logica del cameriere, estrai ordine, blocco mutex, cucina, rilascio
    
        usleep(100000/kitchen->shared.game_speed);
        }
    }
    pthread_exit(NULL);
}


void *customer_t(void *arg){
    CustomerArgs *customer_arg = (CustomerArgs *)arg;
    Customer *customer = customer_arg->customer;
    Restaurant_shared *shared = customer_arg->shared; // il cliente vede SOLO questo, non l'intera Kitchen
    unsigned int random_seed = customer_arg->random_seed + customer->id; //ogni cliente ha un seme diverso, così non si comportano tutti allo stesso modo
    
    customer->total_price = 0;
    customer->patience_level = (rand_r(&random_seed) % 100) + 1;

    printf("Customer thread started, customer_id=%d, patience_level=%d\n", customer->id, customer->patience_level);

    pthread_mutex_lock(&shared->mutex_counters);
    for(int i = 0; i < ORDER_SIZE; i++) {
        int piatto = (rand_r(&random_seed) % shared->menu->menu_size); //scelgo un piatto casuale dal menu
        customer->order[i] = shared->menu->menu[piatto]; //assegno il piatto scelto all'ordine del cliente
        customer->total_price += customer->order[i].price; //aggiorno il prezzo totale dell'ordine
        customer->order[i].name[MAX_NAME_LEN - 1] = '\0'; //assicuro che il nome del piatto sia terminato correttamente
    }
    pthread_mutex_unlock(&shared->mutex_counters);

    printf("Customer %d ordered: ", customer->id);
    for(int i = 0; i < ORDER_SIZE; i++) {
        printf("%s, price: %d  ", customer->order[i].name, customer->order[i].price);
    }
    printf("\nTotal price: %d\n", customer->total_price);

    // Il cliente è pronto per ordinare
    pthread_mutex_lock(&shared->mutex_counters);
    customer->status = CUSTOMER_WAITING; 
    pthread_mutex_unlock(&shared->mutex_counters);

    // SEGNALE AL CAMERIERE
    sem_post(&shared->sem_orders);
 
    //controllo del livello di pazienza
    while(customer->patience_level > 0) {
        
        //1secondo "reale" diviso per game_speed. (1000000 microsecondi)
        usleep(1000000 / shared->game_speed); 
        
        pthread_mutex_lock(&customer->mutex_patience);
        customer->patience_level--;
        pthread_mutex_unlock(&customer->mutex_patience);
    }
 
    //chiusura sicura
    pthread_mutex_lock(&shared->mutex_counters);
    customer->status = CUSTOMER_LEFT;//cliente se ne va
    shared->state.customers_in_restaurant--;
    pthread_mutex_unlock(&shared->mutex_counters);
 
    printf("Customer thread lefted, customer_id=%d has run out of patience\n", customer->id);
 
    //posto libero, incremento il semaforo
    sem_post(&shared->state.sem_free_spots);
    pthread_exit(NULL);
}

int ordinazioni(Kitchen *kitchen, WaiterArgs *waiter_arg) {
    int idx = -1;

    // cerca e reclama nello stesso lock: altrimenti due camerieri potrebbero "vedere" lo stesso cliente in attesa e prenderlo entrambi
    pthread_mutex_lock(&kitchen->shared.mutex_counters);
    for (int i = 0; i < kitchen->max_customers; i++) {   // max_customers, MAI customers_spawned
        if (kitchen->customers[i].status == CUSTOMER_WAITING) {
            kitchen->customers[i].status = ORDER_TAKEN;  // reclamo atomico
            idx = i;
            break;
        }
    }
    pthread_mutex_unlock(&kitchen->shared.mutex_counters);

    if (idx == -1) return 0; // nessuno in attesa -> qui entra l'intrattenimento

    Customer *cliente = &kitchen->customers[idx];
    printf("Cameriere %d ha preso l'ordine del cliente %d\n", waiter_arg->waiter_id, cliente->id);

    for (int d = 0; d < ORDER_SIZE; d++) {
        int cuoco = 0; // placeholder: qui l'algoritmo vero (tempo cottura, pazienza, prezzo, carico)
        CookQueue *coda = &kitchen->cook_queues[cuoco];
        AssignedDish piatto = { .dish_ordered = cliente->order[d], .customer_id = cliente->id, .ready = 0 };

        sem_wait(&coda->sem_empty);
        pthread_mutex_lock(&coda->mutex_queue);
        coda->items[coda->tail] = piatto;
        coda->tail = (coda->tail + 1) % MAX_COOK_QUEUE;
        coda->count++;
        pthread_mutex_unlock(&coda->mutex_queue);
        sem_post(&coda->sem_full);

        // bookkeeping del SOLO cameriere che ha reclamato: nessun altro thread tocca questo array, quindi qui non serve un mutex aggiuntivo
        waiter_arg->assigned_dish[waiter_arg->orders_in_queue] = piatto;
        waiter_arg->orders_in_queue++;
    }
    return 1;
}
