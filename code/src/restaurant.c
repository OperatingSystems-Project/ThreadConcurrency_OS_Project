#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include "../included/parser.h"
#include "../included/error_codes.h"
#include "../included/restaurant.h"

void convert_env(int *var, const char *env_name) {
    char *env_value = getenv(env_name);

    if (env_value != NULL){*var = atoi(env_value);

        if (*var <= 0) {
            fprintf(stderr, "ERROR: %s value must be greater than 0!\n", env_name);
            exit(INVALID_PARAMETER);
        }
    } else {
        fprintf(stderr, "ERROR: Environment variable %s not set!\n", env_name);
        exit (VARIABLE_NOT_SET);       
    }
}

void convert_seed(unsigned int *seed, const char *env_name){
    char *env_value = getenv(env_name);

    if (env_value != NULL){
        *seed = (unsigned int)strtoul(env_value, NULL, 10);
        if (*seed == 0) {
            fprintf(stderr, "ERROR: %s value must be different from 0!\n", env_name);
            exit(INVALID_PARAMETER);
        }
    } else {
        fprintf(stderr, "ERROR: Environment variable %s not set!\n", env_name);
        exit (VARIABLE_NOT_SET);       
    }
}

void convert_speed(double *speed, const char *env_name){
    char *env_value = getenv(env_name);

    if (env_value != NULL){*speed = atof(env_value);
        if (*speed <= 0.0) {
            fprintf(stderr, "ERROR: %s value must be greater than 0!\n", env_name);
            exit(INVALID_PARAMETER);
        }
    } else {
        fprintf(stderr, "ERROR: Environment variable %s not set!\n", env_name);
        exit (VARIABLE_NOT_SET);       
    }
}

//NB: l'inizializzazione delle risorse avviene già interamente dentro parse_resources() in parser.c: non serve più una init_resources() a parte

void init_kitchen(Kitchen *k, Menu *menu, ResourceGroup *resources, int resources_size, int num_cooks, int max_customers, int total_customers, double game_speed, int num_waiters) {
    k->resources = resources;
    k->resources_size = resources_size;
    k->num_cooks = num_cooks;
    k->max_customers = max_customers;
    k->num_waiters = num_waiters;

    //inizializzazione dell'array di mailbox = message passing tra thread
    k->waiter_mailboxes = malloc(num_waiters * sizeof(WaiterMailbox));  //array generale
    if (k->waiter_mailboxes == NULL) {
        printf("Error malloc waiter_mailboxes");
        exit(ALLOCATION_ERROR);
    }
    for (int i = 0; i < num_waiters; i++) {
        k->waiter_mailboxes[i].capacity = ORDER_SIZE * max_customers;
        k->waiter_mailboxes[i].items = malloc(k->waiter_mailboxes[i].capacity * sizeof(AssignedDish));  //mailbox del cameriere (dimensione: capacity caselle, di assigned dish dimensioni)
        if (k->waiter_mailboxes[i].items == NULL) {
            printf("Error malloc waiter_mailboxes[i].items");
            exit(ALLOCATION_ERROR);
        }
        k->waiter_mailboxes[i].count = 0;
        k->waiter_mailboxes[i].head = 0;
        k->waiter_mailboxes[i].tail = 0;
        pthread_mutex_init(&k->waiter_mailboxes[i].mutex_notify, NULL);
        sem_init(&k->waiter_mailboxes[i].sem_notify, 0, 0);
    }
 
    //parte condivisa anche con i thread cliente
    k->shared.menu = menu;
    k->shared.game_speed = game_speed;
    k->shared.state.customers_in_restaurant = 0;
    k->shared.state.customers_spawned = 0;
    k->shared.state.customers_total = total_customers;
    k->shared.state.customers_left_unserved = 0;
    pthread_mutex_init(&k->shared.mutex_counters, NULL);
    sem_init(&k->shared.state.sem_free_spots, 0, max_customers);
    sem_init(&k->shared.sem_orders, 0, 0);
    atomic_store(&k->shared.state.is_closed, 0);
    atomic_store(&k->shared.dirty_resources_count, 0);
    
    //parte solo "di cucina"
    pthread_mutex_init(&k->sink_mutex, NULL);
 
    k->cook_queues = malloc(num_cooks * sizeof(CookQueue));
    if (k->cook_queues == NULL) {
        printf("Errore malloc cook_queues");
        exit(ALLOCATION_ERROR);
    }
    for (int i = 0; i < num_cooks; i++) {
        k->cook_queues[i].head = 0;
        k->cook_queues[i].tail = 0;
        k->cook_queues[i].count = 0;
        k->cook_queues[i].total_cooking_time = 0;
        pthread_mutex_init(&k->cook_queues[i].mutex_queue, NULL);
        sem_init(&k->cook_queues[i].sem_spot, 0, MAX_COOK_QUEUE);
        sem_init(&k->cook_queues[i].sem_empty, 0, 0);
    }
 
    k->customers = malloc(max_customers * sizeof(Customer));
    if (k->customers == NULL) {
        printf("Error malloc customers");
        exit(ALLOCATION_ERROR);
    } 
 
    for (int i = 0; i < max_customers; i++) {
        k->customers[i].status = NOT_PRESENT;
        k->customers[i].number_of_dishes_served = 0;
        k->customers[i].total_price = 0;
        pthread_mutex_init(&k->customers[i].mutex_patience, NULL);
    }

    for (int m = 0; m < menu->menu_size; m++) {
        for (int r = 0; r < menu->menu[m].req_count; r++) {
            menu->menu[m].required_resource_idx[r] = -1;
            for (int j = 0; j < resources_size; j++) {
                if (strcmp(menu->menu[m].required_resources[r], resources[j].name) == 0) {
                    menu->menu[m].required_resource_idx[r] = j;
                    break; //indice salvato per quel determinato tipo di risorse
                }
            }
        }
    }
}

void *cook_t(void *arg){            
    CookArgs *cook_arg = (CookArgs *)arg;
    int cook_id = cook_arg->cook_id;
    Kitchen *kitchen = cook_arg->kitchen;
    CookQueue *queue= &kitchen->cook_queues[cook_id]; //coda per cuoco secifico
    ResourceUnit *assigned_resources[MAX_REQ_PER_DISH] = {NULL}; //inizializzo l'array di puntatori alle risorse assegmate al cuoco per cucinare il piatto corrente a NULL

    if (PRINT_ALL == 1) {
        printf("Cook thread started, cook_id=%d\n", cook_id);
    }
 
    while(1){
        int assigned_resources_count=0; //inizializzo il numero di risorse assegnate al cuoco per cucinare il piatto corrente a 0

        pthread_mutex_lock(&kitchen->shared.mutex_counters);
        int closed = atomic_load(&kitchen->shared.state.is_closed);
        pthread_mutex_unlock(&kitchen->shared.mutex_counters);

        pthread_mutex_lock(&queue->mutex_queue);
        int count = queue->count; //controllo quanti elementi ho nella coda
        pthread_mutex_unlock(&queue->mutex_queue);

        if(closed && count == 0){
            if (PRINT_ALL == 1) {
                printf("Cook %d has ended his shift, he's going home.\n", cook_id);
            }
            break;
        }

        //CUOCO CUCINA IL PRIMO PIATTO CHE HA IN CODA (si basa sulla priorità l'ordine, ma sceglie solo ciò che è fattibile)
        if(sem_trywait(&queue->sem_empty)==0){
        
            pthread_mutex_lock(&queue->mutex_queue);
            priority_update(kitchen, queue);
            int cookable_dish_found = 0;
            AssignedDish order;
            int idx_to_cook = -1;
            int previous_cleaning_time = 0; //variabile per la pulizia (parziale o totale) prima della preparazione (se necessaria)

            int tmp_assigned_count = 0;
            ResourceUnit *tmp_assigned_resources[MAX_REQ_PER_DISH] = {NULL};
            int tmp_previous_cleaning_time = 0;
            double tmp_dirty_penalty = 0.0;
            int customer_gone = 0;
           
            for(int i=0; i<queue->count; i++){
                int current_idx = (queue->head +i) % MAX_COOK_QUEUE;
                AssignedDish tmp_order = queue->items[current_idx];

                //controllo sullo stato del cliente (se presento o meno)
                pthread_mutex_lock(&kitchen->shared.mutex_counters);
                if (kitchen->customers[tmp_order.table_slot].status == CUSTOMER_LEFT || kitchen->customers[tmp_order.table_slot].id != tmp_order.customer_id) {
                    customer_gone = 1;
                }
                pthread_mutex_unlock(&kitchen->shared.mutex_counters);

                if (customer_gone) {
                    //piatto estratto per rimuoverlo dalla coda del cuoco
                    cookable_dish_found = 1;
                    order = tmp_order;
                    idx_to_cook = i; 
                    break; 
                }

                //previa allocazione (simulazione) delle risorse per la fattibilità del piatto
                int cookable = 1;
                tmp_assigned_count = 0;
                tmp_previous_cleaning_time = 0;
                tmp_dirty_penalty = 0;
                tmp_order.cleaning_time_required = 0;

                for(int req=0; req<tmp_order.dish_ordered.req_count; req++){
                    int res_found = 0;
                    int j = tmp_order.dish_ordered.required_resource_idx[req];
                    if (j != -1) { //esistenza necessaria della risorsa, j dovrebbe essere tra 0 e N-1
                        int best_k = -1, best_dirty = 0;
                        for(int k=0; k<kitchen->resources[j].total_quantity; k++){
                            //controllo sulle risorse non bloccante, se un cuoco sta usando la risorsa si passa avanti
                            if (pthread_mutex_trylock(&kitchen->resources[j].units[k].mutex_res) != 0) {
                                continue;
                            }

                            int already_picked = 0;
                            for(int p=0; p<tmp_assigned_count; p++){
                                if(tmp_assigned_resources[p] == &kitchen->resources[j].units[k]){
                                    already_picked = 1;     //risorsa utilizzata per stessa ricetta
                                    break;
                                }
                            }

                            int free = (kitchen->resources[j].units[k].status == RES_FREE && !already_picked);
                            int dirty = kitchen->resources[j].units[k].consecutive_dirty_uses;
                            
                            if(free && (best_k == -1 || dirty<best_dirty)){
                                if(best_k != -1) pthread_mutex_unlock(&kitchen->resources[j].units[best_k].mutex_res);
                                best_dirty = dirty;
                                best_k = k;
                            } else {
                                pthread_mutex_unlock(&kitchen->resources[j].units[k].mutex_res);
                            }
                        }

                        if (best_k != -1) {
                        //alloca temporaneamente l'unità
                            kitchen->resources[j].units[best_k].status = RES_IN_USE;
                            tmp_assigned_resources[tmp_assigned_count++] = &kitchen->resources[j].units[best_k];
                            tmp_order.cleaning_time_required += kitchen->resources[j].clean_time;
                            if (best_dirty >= 1) {
                                tmp_previous_cleaning_time += kitchen->resources[j].clean_time;
                                tmp_dirty_penalty += pow(2, best_dirty) * log2(1 + kitchen->resources[j].clean_time);
                            }
                            res_found = 1;
                            pthread_mutex_unlock(&kitchen->resources[j].units[best_k].mutex_res);
                        }
                    }

                    if (!res_found) {
                        cookable = 0; //manca almeno una risorsa fisica, abbandoniamo l'ispezione di questo piatto
                        break;
                    }
                }

                if (cookable) {
                    cookable_dish_found = 1;
                    order = tmp_order;
                    order.dirty_penalty = tmp_dirty_penalty;
                    idx_to_cook = i;
                    break; //risorse disponibili, uscita dal controllo della coda
                } else {
                    //il piatto non si può preparare, si liberano le risorse acquisite e si prosegue
                    for (int p = 0; p < tmp_assigned_count; p++) {
                        pthread_mutex_lock(&tmp_assigned_resources[p]->mutex_res);
                        tmp_assigned_resources[p]->status = RES_FREE;
                        pthread_mutex_unlock(&tmp_assigned_resources[p]->mutex_res);
                    }
                }
            }
            if (cookable_dish_found) {
                //si estrae il piatto facendo scorrere gli altri avanti
                int elements_to_shift = queue->count - 1 - idx_to_cook;
                for (int step = 0; step < elements_to_shift; step++) {
                    int from = (queue->head + idx_to_cook + step + 1) % MAX_COOK_QUEUE;
                    int to = (queue->head + idx_to_cook + step) % MAX_COOK_QUEUE;
                    queue->items[to] = queue->items[from];
                }
                queue->tail = (queue->tail - 1 + MAX_COOK_QUEUE) % MAX_COOK_QUEUE;
                queue->count--;
                queue->total_cooking_time -= order.dish_ordered.cooking_time;
                pthread_mutex_unlock(&queue->mutex_queue);

                pthread_mutex_lock(&kitchen->shared.mutex_counters);
                int really_gone = (kitchen->customers[order.table_slot].status == CUSTOMER_LEFT || kitchen->customers[order.table_slot].id != order.customer_id);
                pthread_mutex_unlock(&kitchen->shared.mutex_counters);  //risoluzione RC

                if (really_gone) {//secondo controllo sulla presenza del cliente
                    if (PRINT_ALL == 1) {
                        printf("Cook %d throws away %s because customer %d left.\n", cook_id, order.dish_ordered.name, order.customer_id);
                    }
                    //liberazione delle risorse
                    for (int j = 0; j < tmp_assigned_count; j++) {
                        pthread_mutex_lock(&tmp_assigned_resources[j]->mutex_res);
                        tmp_assigned_resources[j]->status = RES_FREE;
                        pthread_mutex_unlock(&tmp_assigned_resources[j]->mutex_res);
                    }
                    sem_post(&queue->sem_spot);
                    continue;
                }

                //piatto pronto per la fase di pulizia/cottura
                assigned_resources_count = tmp_assigned_count;
                for (int p = 0; p < tmp_assigned_count; p++) {
                    assigned_resources[p] = tmp_assigned_resources[p];
                }
                previous_cleaning_time = tmp_previous_cleaning_time;
                order.ready = 1;
            
                sem_post(&queue->sem_spot); //avviso che si è liberato uno spazio

                //preparazione
                if (PRINT_ALL == 1) {
                    printf("Cook %d is making %s for customer %d...\n", cook_id, order.dish_ordered.name, order.customer_id);
                }
                int dirtiness_level = 0;    //controllo sul livello di sporco per le risorse acquisite  
                int target_waiter = order.waiter_id;  //riferimento al cameriere che ha portato la comanda

                //controllo (prima della preparazione) se si può procedere o se è necessario pulire le risorse
                for(int j=0; j<assigned_resources_count; j++){
                    pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                    dirtiness_level += assigned_resources[j]->consecutive_dirty_uses;
                    pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
                }

                //se le risorse sono troppo sporche, lavaggio prima di cucinare
                if(dirtiness_level >= DIRTY_THRESHOLD) {              
                    pthread_mutex_lock(&kitchen->sink_mutex); //attesa bloccante
                    
                    usleep((previous_cleaning_time * 1000000) / kitchen->shared.game_speed);
                    
                    //il cuoco ha pulito tutto ciò che aveva e che era sporco
                    for(int j=0; j<assigned_resources_count; j++){
                        pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                        if(assigned_resources[j]->consecutive_dirty_uses >= 1){
                            assigned_resources[j]->consecutive_dirty_uses = 0;
                            atomic_fetch_sub(&kitchen->shared.dirty_resources_count, 1);
                        }
                        pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
                    }
                    pthread_mutex_unlock(&kitchen->sink_mutex);
                    
                    dirtiness_level = 0;
                    order.dirty_penalty = 0; // PENALITA' AZZERATA PERCHE' HA LAVATO PRIMA
                }

                //preparazione effettiva (IL TEMPO DI COTTURA)
                usleep((order.dish_ordered.cooking_time * 1000000) / kitchen->shared.game_speed);

                if (PRINT_ALL == 1) {
                    printf("Cook %d has prepared %s for customer %d...\n", cook_id, order.dish_ordered.name, order.customer_id);
                }

                //lavaggio post cottura
                int washed = 0;
                if (pthread_mutex_trylock(&kitchen->sink_mutex) == 0) {
                    usleep((order.cleaning_time_required * 1000000) / kitchen->shared.game_speed);
                    washed = 1;
                    pthread_mutex_unlock(&kitchen->sink_mutex);
                }

                for(int j=0; j<assigned_resources_count; j++){
                    pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                    if (washed) {
                        if (assigned_resources[j]->consecutive_dirty_uses > 0) {
                            atomic_fetch_sub(&kitchen->shared.dirty_resources_count, 1);
                        }
                    } else {
                        if (assigned_resources[j]->consecutive_dirty_uses == 0) {
                            atomic_fetch_add(&kitchen->shared.dirty_resources_count, 1);
                        }
                        assigned_resources[j]->consecutive_dirty_uses++;
                    }
                    assigned_resources[j]->status = RES_FREE;
                    pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
                }

                pthread_mutex_lock(&kitchen->shared.mutex_counters);
                customer_gone = (kitchen->customers[order.table_slot].status == CUSTOMER_LEFT || kitchen->customers[order.table_slot].id != order.customer_id);
                pthread_mutex_unlock(&kitchen->shared.mutex_counters);

                //secondo controllo sulla presenza del cliente (post cottura, nel mentre potrebbe essere uscito)
                if (!customer_gone) {
                    pthread_mutex_lock(&kitchen->waiter_mailboxes[target_waiter].mutex_notify);
                    
                    if (kitchen->waiter_mailboxes[target_waiter].count < kitchen->waiter_mailboxes[target_waiter].capacity) {
                        int tail_idx = kitchen->waiter_mailboxes[target_waiter].tail;
                        kitchen->waiter_mailboxes[target_waiter].items[tail_idx] = order;
                        
                        //avanzamento circolare del tail
                        kitchen->waiter_mailboxes[target_waiter].tail = (tail_idx + 1) % kitchen->waiter_mailboxes[target_waiter].capacity;
                        kitchen->waiter_mailboxes[target_waiter].count++;
                        
                        //segnalazione
                        sem_post(&kitchen->waiter_mailboxes[target_waiter].sem_notify);
                    } else {
                        fprintf(stderr, "INTERNAL ERROR: The mailbox of waiter %d is full (capacity=%d), dish discarded\n",
                                target_waiter, kitchen->waiter_mailboxes[target_waiter].capacity);
                    }
                    
                    pthread_mutex_unlock(&kitchen->waiter_mailboxes[target_waiter].mutex_notify);
                } else {
                    if (PRINT_ALL == 1) {
                        printf("Cook %d throws away %s because customer %d left.\n", cook_id, order.dish_ordered.name, order.customer_id);
                    }
                }
            } else {
                //NESSUN piatto in tutta la coda ha le risorse necessari disponibili (STALLO).
                pthread_mutex_unlock(&queue->mutex_queue);
                sem_post(&queue->sem_empty);
                usleep(BACKOFF_TIME / kitchen->shared.game_speed); //backoff
                continue;
            }
        }
        //IL CUOCO PULISCE O NON FA NULLA (non ci sono piatti da preparare)
        else {
            int cleaned_something = 0;
            if (atomic_load(&kitchen->shared.dirty_resources_count) > 0) {
                for(int i = 0; i < kitchen->resources_size; i++) { //tante iterazioni quanti i tipi diversi di risorse
                    for(int j = 0; j < kitchen->resources[i].total_quantity; j++) { //tante iterazioni quanto il numero di elementi per ogni risorsa
                        //controllo sulla possibilità di prendere la risorsa (o di usare il mutex)
                        if (pthread_mutex_trylock(&kitchen->resources[i].units[j].mutex_res) == 0) {
                            //controllo se è effettivamente libera e se è sporca
                            if(kitchen->resources[i].units[j].status == RES_FREE && kitchen->resources[i].units[j].consecutive_dirty_uses > 0) {
                                
                                //tentativo di occupare il lavandino (sink_mutex)
                                if (pthread_mutex_trylock(&kitchen->sink_mutex) == 0) {
                                    kitchen->resources[i].units[j].status = RES_IN_USE;
                                    pthread_mutex_unlock(&kitchen->resources[i].units[j].mutex_res);

                                    //tempo di pulizia
                                    usleep((kitchen->resources[i].clean_time * 1000000) / kitchen->shared.game_speed);

                                    //cambio di stato (mutex non trattenuto durante la usleep)
                                    pthread_mutex_lock(&kitchen->resources[i].units[j].mutex_res);
                                    kitchen->resources[i].units[j].status = RES_FREE;
                                    kitchen->resources[i].units[j].consecutive_dirty_uses = 0;
                                    atomic_fetch_sub(&kitchen->shared.dirty_resources_count, 1);
                                    pthread_mutex_unlock(&kitchen->sink_mutex);

                                    if (PRINT_ALL == 1) {
                                        printf("Cook %d is cleaning %s\n", cook_id, kitchen->resources[i].name);
                                    }
                                    cleaned_something = 1;
                                }
                            }
                            //rilascio della risorsa
                            pthread_mutex_unlock(&kitchen->resources[i].units[j].mutex_res);
                        }
                        if (cleaned_something) break;
                    }
                    if (cleaned_something) break;
                }
                //se non c'è nulla da pulire il cook thread esegue un backoff, altrimenti rimane bloccato
                if (cleaned_something == 0) {
                    usleep(BACKOFF_TIME / kitchen->shared.game_speed); 
                }
            }  
        }
    }    
    pthread_exit(NULL);
}

void *waiter_t(void *arg){
    WaiterArgs *waiter_arg = (WaiterArgs *)arg;
    int waiter_id = waiter_arg->waiter_id;
    Kitchen *kitchen = waiter_arg->kitchen;
    unsigned int random_seed = waiter_arg->random_seed + waiter_id; //ogni cameriere ha un seme diverso, così non si comportano tutti allo stesso modo

    if (PRINT_ALL == 1) {
        printf("Waiter thread started, waiter_id=%d\n", waiter_arg->waiter_id);
    }
 
    while(1){
        //SVEGLIA: Controllo se il ristorante sta chiudendo
        pthread_mutex_lock(&kitchen->shared.mutex_counters);
        int closed = atomic_load(&kitchen->shared.state.is_closed);
        pthread_mutex_unlock(&kitchen->shared.mutex_counters);

        if(closed == 2){    //attesa di tutti i cuochi (per piatti presenti nella coda in fase di chiusura)
            pthread_mutex_lock(&kitchen->waiter_mailboxes[waiter_id].mutex_notify);
            int pending_notifications = kitchen->waiter_mailboxes[waiter_id].count;
            pthread_mutex_unlock(&kitchen->waiter_mailboxes[waiter_id].mutex_notify);
            
            if(pending_notifications == 0){
                if (PRINT_ALL == 1) {
                    printf("Waiter %d has ended his shift, he's going home.\n", waiter_id);
                }
                break;
            }
        }

        //ricezione notifiche senza busy waiting
        while (sem_trywait(&kitchen->waiter_mailboxes[waiter_id].sem_notify) == 0) {
            
            //se sem_trywait restituisce 0, c'è un messaggio
            pthread_mutex_lock(&kitchen->waiter_mailboxes[waiter_id].mutex_notify);
            
            //prelevato il primo piatto pronto (logica FIFO/Coda circolare)
            int head_idx = kitchen->waiter_mailboxes[waiter_id].head;
            AssignedDish order = kitchen->waiter_mailboxes[waiter_id].items[head_idx];
            
            //avanzamento circolare dell'head
            kitchen->waiter_mailboxes[waiter_id].head = (head_idx + 1) % kitchen->waiter_mailboxes[waiter_id].capacity;
            kitchen->waiter_mailboxes[waiter_id].count--;
            
            pthread_mutex_unlock(&kitchen->waiter_mailboxes[waiter_id].mutex_notify);

            //controllo dello stato del cliente
            pthread_mutex_lock(&kitchen->shared.mutex_counters);
            int customer_absent = 0;
            if (kitchen->customers[order.table_slot].status == CUSTOMER_LEFT || 
                kitchen->customers[order.table_slot].id != order.customer_id) {
                customer_absent = 1;
            }
            pthread_mutex_unlock(&kitchen->shared.mutex_counters);
            if (customer_absent) {
                continue; //se il cliente se n'è andato si passa alla notifica successiva (se presente)
            }
            if (order.ready == 1) {
                if (PRINT_ALL == 1) {
                    printf("Waiter %d serves %s to customer %d\n", waiter_id, order.dish_ordered.name, order.customer_id);
                }
                serve_dish(kitchen, order.table_slot, order);
            } 
        }
        
        //INTRATTENIMENTO O RACCOLTA ORDINI
        if(sem_trywait(&kitchen->shared.sem_orders)==0){
            //c'è un ordine allora lo elaboro
            take_orders(kitchen, waiter_arg);
            usleep(BACKOFF_TIME / kitchen->shared.game_speed);
        } else {
            // non ci sono ordini, intrattengo
            int prob = rand_r(&random_seed) % 100;
            if (prob > ENTER_PROB) {
                int min_slack = INT_MAX;
                int best_idx = -1; // inizializzato a -1 per indicare "nessun cliente trovato"
                int target_id = -1;
                
                for (int i = 0; i < kitchen->max_customers; i++) {
                    pthread_mutex_lock(&kitchen->shared.mutex_counters);
                    CustomerStatus current_status = kitchen->customers[i].status;
                    pthread_mutex_unlock(&kitchen->shared.mutex_counters);
                    
                    // Ricerca di un cliente in attesa del cibo (ORDER_TAKEN)
                    if (current_status == ORDER_TAKEN) {
                        pthread_mutex_lock(&kitchen->customers[i].mutex_patience);
                        int slack = kitchen->customers[i].patience_level - kitchen->customers[i].time_to_serve;
                        if (slack < min_slack) {
                            min_slack = slack;
                            best_idx = i;
                            target_id = kitchen->customers[i].id;
                        }   
                        pthread_mutex_unlock(&kitchen->customers[i].mutex_patience);
                    }
                }
                
                // Cliente trovato: riverifica prima di modificare
                if (best_idx != -1) {
                    int entertainment = (rand_r(&random_seed) % 45) - 10;
                    int customer_valid = 0;

                    // 1. Lock su counters per validare stato e ID
                    pthread_mutex_lock(&kitchen->shared.mutex_counters);
                    if (kitchen->customers[best_idx].id == target_id && 
                        kitchen->customers[best_idx].status == ORDER_TAKEN) {
                        customer_valid = 1;
                    }
                    pthread_mutex_unlock(&kitchen->shared.mutex_counters);

                    // 2. Modifica la pazienza solo se è ancora lo stesso cliente
                    if (customer_valid) {
                        pthread_mutex_lock(&kitchen->customers[best_idx].mutex_patience);
                        
                        // Seconda verifica difensiva sull'ID prima della scrittura
                        if (kitchen->customers[best_idx].id == target_id) {
                            kitchen->customers[best_idx].patience_level += entertainment;
                            if (kitchen->customers[best_idx].patience_level < 0) {
                                kitchen->customers[best_idx].patience_level = 0; // lo butto fuori
                            }
                            if (PRINT_ALL == 1) {
                                if (entertainment > 0) {
                                    printf("Waiter %d entertains customer %d; patience level increases by %d.\n", waiter_id, target_id, entertainment);
                                } else if (entertainment < 0) {
                                    int abs_val_enter = entertainment * -1;
                                    printf("Waiter %d annoys customer %d; patience level drops by %d.\n", waiter_id, target_id, abs_val_enter);
                                } else {
                                    printf("Waiter %d interacts with customer %d; no effect on patience.\n", waiter_id, target_id);                       
                                }
                            }
                        }
                        
                        pthread_mutex_unlock(&kitchen->customers[best_idx].mutex_patience);
                    }
                }
                usleep(BACKOFF_TIME / kitchen->shared.game_speed);
            } else {
                usleep(BACKOFF_TIME / kitchen->shared.game_speed); // backoff per evitare busy waiting
            }
        }
    }
    pthread_exit(NULL);
}   

void *customer_t(void *arg){
    CustomerArgs *customer_arg = (CustomerArgs *)arg;
    Customer *customer = customer_arg->customer;
    Restaurant_shared *shared = customer_arg->shared; // il cliente vede SOLO questo, non l'intera Kitchen
    unsigned int random_seed = customer_arg->random_seed + customer->id; //ogni cliente ha un seme diverso, così non si comportano tutti allo stesso modo

    pthread_mutex_lock(&shared->mutex_counters);
    customer->total_price = 0;
    customer->total_cooking_time = 0;
    customer->time_to_serve = 0;
    customer->number_of_dishes_served=0;

    for(int i = 0; i < ORDER_SIZE; i++) {
        int dish = (rand_r(&random_seed) % shared->menu->menu_size); //scelgo un piatto casuale dal menu
        customer->order[i] = shared->menu->menu[dish]; //assegno il piatto scelto all'ordine del cliente
        customer->total_price += customer->order[i].price; //aggiorno il prezzo totale dell'ordine
        customer->total_cooking_time += customer->order[i].cooking_time; //aggiorno il tempo totale di preparazione dell'ordine
        customer->order[i].name[MAX_NAME_LEN - 1] = '\0'; //assicuro che il nome del piatto sia terminato correttamente
        customer->order[i].dish_status = SELECTED;
    }

    int load_factor = shared->state.customers_in_restaurant;    // margine base proporzinale al carico attuale del ristorante
    int base_patience = customer->total_cooking_time + (customer->total_cooking_time / 5) * load_factor;
    int random_range = customer->total_cooking_time;
    customer->patience_level = base_patience + (rand_r(&random_seed) % random_range) + 1;
    pthread_mutex_unlock(&shared->mutex_counters);

    if (PRINT_ALL == 1) {
        printf("Customer thread started, customer_id=%d, patience_level=%d\n", customer->id, customer->patience_level);
    }

    if (PRINT_ALL == 1) {
        printf("Customer %d ordered: ", customer->id);
        for(int i = 0; i < ORDER_SIZE; i++) {
            printf("%s, price: %d ", customer->order[i].name, customer->order[i].price);
        }
        printf("\nTotal price: %d\n", customer->total_price);
    }

    //cliente è pronto per ordinare
    pthread_mutex_lock(&shared->mutex_counters);
    customer->status = CUSTOMER_WAITING; 
    pthread_mutex_unlock(&shared->mutex_counters);

    // SEGNALE AL CAMERIERE
    sem_post(&shared->sem_orders);
 
    //controllo del livello di pazienza
    while (1) {
        pthread_mutex_lock(&customer->mutex_patience);
        int current_time_to_serve = customer->time_to_serve;
        int current_patience = customer->patience_level;
        pthread_mutex_unlock(&customer->mutex_patience);

        pthread_mutex_lock(&shared->mutex_counters);
        int served_dishes = customer->number_of_dishes_served;
        pthread_mutex_unlock(&shared->mutex_counters);

        //condizione di uscita
        if (current_time_to_serve >= current_patience || served_dishes >= ORDER_SIZE) {
            break;
        }

        usleep(BACKOFF_TIME / shared->game_speed);
        
        pthread_mutex_lock(&customer->mutex_patience);
        if (customer->patience_level > customer->time_to_serve) {
            customer->time_to_serve++; //cliente ha ancora pazienza
        }
        pthread_mutex_unlock(&customer->mutex_patience);
    }
 
    pthread_mutex_lock(&shared->mutex_counters);
    customer->status = CUSTOMER_LEFT;//cliente se ne va
    pthread_mutex_unlock(&shared->mutex_counters);
    //valori salvati in una "istantanea" prima che il cliente lasci il ristorante, evita che si modifichino erroneamente
    pthread_mutex_lock(&customer->mutex_patience);
    int final_time_to_serve = customer->time_to_serve;
    int final_patience_level = customer->patience_level;
    pthread_mutex_unlock(&customer->mutex_patience);

    if (customer->number_of_dishes_served == ORDER_SIZE){
        //PREMIO PER CLIENTE COMPLETAMENTE SERVITO
        int reward = (int)ceil(customer->total_price*(1 - ((double)final_time_to_serve / final_patience_level)));
        int current_score = atomic_fetch_add(&score, reward) + reward;  //fetch restituisce il valore di score prima di eseguire la add
        if (PRINT_ALL == 1) {
            printf("Customer thread left, customer_id=%d has been completely served\n SCORE: %d\n", customer->id, current_score);
        }

    } else if (final_time_to_serve >= final_patience_level){
        pthread_mutex_lock(&shared->mutex_counters);
        shared->state.customers_left_unserved++;
        pthread_mutex_unlock(&shared->mutex_counters);

        //PENALITA' SE CLIENTE NON SERVITO
        int penalty = (int)ceil(customer->total_price*(log2(1 + ((double)final_patience_level / (1 + customer->number_of_dishes_served)))));
        int current_score = atomic_fetch_sub(&score, penalty) - penalty;
        if (PRINT_ALL == 1) {
            printf("Customer thread left, customer_id=%d has run out of patience\n SCORE: %d\n", customer->id, current_score);
        }
    }
 
    //posto libero, incrementato il semaforo
    sem_post(&shared->state.sem_free_spots);

    pthread_mutex_lock(&shared->mutex_counters);
    shared->state.customers_in_restaurant--;
    pthread_mutex_unlock(&shared->mutex_counters);

    pthread_exit(NULL);
}

void assign_dish(Kitchen *kitchen, AssignedDish dish) {
    int cook = 0;

    //trovo il cuoco più libero (in termini di tempo) -> pseudo SJF
    int min_work = -1;

    for(int i = 0; i < kitchen->num_cooks; i++) {
        pthread_mutex_lock(&kitchen->cook_queues[i].mutex_queue);
        int tmp = kitchen->cook_queues[i].total_cooking_time;
        pthread_mutex_unlock(&kitchen->cook_queues[i].mutex_queue);

        if(min_work == -1 || tmp < min_work){
            min_work = tmp;
            cook = i;
        }
    }

    //aggiunta del piatto nella coda del cuoco scelto
    CookQueue *queue = &kitchen->cook_queues[cook];
    
    sem_wait(&queue->sem_spot);
    
    pthread_mutex_lock(&queue->mutex_queue);
    queue->total_cooking_time += dish.dish_ordered.cooking_time;
    queue->items[queue->tail] = dish;
    queue->tail = (queue->tail + 1) % MAX_COOK_QUEUE;
    queue->count++;
    pthread_mutex_unlock(&queue->mutex_queue);

    sem_post(&queue->sem_empty);
}

void take_orders(Kitchen *kitchen, WaiterArgs *waiter_arg) {
    int idx = -1;
    int local_customer_id = -1;

    //cerca e reclama nello stesso lock: altrimenti due camerieri potrebbero "vedere" lo stesso cliente in attesa e prenderlo entrambi
    pthread_mutex_lock(&kitchen->shared.mutex_counters);
    int best_slack = 0; //ricerca del cliente con patience_level più basso
    for (int i = 0; i < kitchen->max_customers; i++) {
        if (kitchen->customers[i].status == CUSTOMER_WAITING) {
            pthread_mutex_lock(&kitchen->customers[i].mutex_patience);
            int slack = kitchen->customers[i].patience_level - kitchen->customers[i].time_to_serve;
            pthread_mutex_unlock(&kitchen->customers[i].mutex_patience);
            if (idx == -1 || slack < best_slack) {
                best_slack = slack;
                idx = i;
            }
        }
    }
    if (idx != -1) {
        kitchen->customers[idx].status = ORDER_TAKEN;
        local_customer_id = kitchen->customers[idx].id;
    }
    pthread_mutex_unlock(&kitchen->shared.mutex_counters);

    if (idx == -1) return; // nessuno in attesa -> qui entra l'intrattenimento

    Customer *customer = &kitchen->customers[idx];
    if (PRINT_ALL == 1) {
        printf("Waiter %d took customer %d's order.\n", waiter_arg->waiter_id, local_customer_id);
    }

    pthread_mutex_lock(&customer->mutex_patience);
    int current_patience = customer->patience_level;
    pthread_mutex_unlock(&customer->mutex_patience);

    for (int d = 0; d < ORDER_SIZE; d++) {    
        customer->order[d].dish_status = ORDERED;
        double slack = (double)(current_patience - customer->order[d].cooking_time);
        double epsilon = (double)customer->order[d].cooking_time;
        double priority = (double)customer->order[d].price / (fmax(slack, epsilon)*(ORDER_SIZE-customer->number_of_dishes_served));       //da valutare (risorse)*(ORDER_SIZE-cliente->number_of_dishes_served)

        AssignedDish assigned_dish = { 
            .dish_ordered = customer->order[d], 
            .customer_id = customer->id, 
            .table_slot = idx, 
            .ready = 0,
            .waiter_id = waiter_arg->waiter_id, //ogni cameriere firma la comanda
            .epsilon = epsilon,
            .slack = slack,
            .priority = priority
        };

        // Mando il piatto direttamente alla cucina
        assign_dish(kitchen, assigned_dish); 
    }
}

void serve_dish(Kitchen *kitchen, int table_slot, AssignedDish order) {
    pthread_mutex_lock(&kitchen->shared.mutex_counters);

    Customer *customer = &kitchen->customers[table_slot];
    for (int i = 0; i < ORDER_SIZE; i++) {
        //se il nome coincide e il piatto è ancora in stato ORDERED (non consegnato) --> ovviare ai piatti doppi
        if (strcmp(customer->order[i].name, order.dish_ordered.name) == 0 && customer->order[i].dish_status == ORDERED) {
            customer->order[i].dish_status = RECEIVED;   //piatto segnato come ricevuto
            customer->number_of_dishes_served++;
            if (order.dirty_penalty > 0.0) { //modifica del valore solo se il piatto è stato cucinato con risorse sporche
                //arrotonda il valore all'intero successivo (sempre per eccesso)
                int penalty = (int)ceil(order.dirty_penalty);
                atomic_fetch_sub(&score, penalty);
            }
            break;
        }
    }

    pthread_mutex_unlock(&kitchen->shared.mutex_counters);
}

void priority_update(Kitchen *kitchen, CookQueue *queue) {
    if (queue->count <= 1) {
        return; //niente da confrontare/ordinare
    }

    //ricalcolo priorità/slack aggiornati per ogni piatto in coda
    for (int i = 0; i < queue->count; i++) {
        int curr_idx = (queue->head + i) % MAX_COOK_QUEUE;
        AssignedDish *dish = &queue->items[curr_idx];
        
        Customer *customer = &kitchen->customers[dish->table_slot];

        pthread_mutex_lock(&customer->mutex_patience);
        int current_patience = customer->patience_level;
        int current_time_to_serve = customer->time_to_serve; 
        pthread_mutex_unlock(&customer->mutex_patience);

        int remaining_patience = current_patience - current_time_to_serve;
        double current_slack = (double)(remaining_patience - dish->dish_ordered.cooking_time);
        double current_priority = (double)(dish->dish_ordered.price) / (fmax(current_slack, dish->epsilon)*(ORDER_SIZE-customer->number_of_dishes_served));    //*(ORDER_SIZE-cliente->number_of_dishes_served)

        dish->slack = current_slack;
        dish->priority = current_priority;
    }

    //selection sort sulla coda circolare, per priorità decrescente a partire da head
    for (int i = 0; i < queue->count - 1; i++) {
        int best_logical = i;
        int best_phys = (queue->head + i) % MAX_COOK_QUEUE;
        double best_priority = queue->items[best_phys].priority;

        for (int j = i + 1; j < queue->count; j++) {
            int phys_j = (queue->head + j) % MAX_COOK_QUEUE;
            if (queue->items[phys_j].priority > best_priority) {
                best_priority = queue->items[phys_j].priority;
                best_logical = j;
                best_phys = phys_j;
            }
        }

        if (best_logical != i) {
            int phys_i = (queue->head + i) % MAX_COOK_QUEUE;
            AssignedDish temp = queue->items[phys_i];
            queue->items[phys_i] = queue->items[best_phys];
            queue->items[best_phys] = temp;
        }
    }
}

void periodic_print_status(Kitchen *k) {
    int current_score = atomic_load(&score);

    pthread_mutex_lock(&k->shared.mutex_counters);
    int in_restaurant = k->shared.state.customers_in_restaurant;
    int spawned = k->shared.state.customers_spawned;
    int total = k->shared.state.customers_total;
    pthread_mutex_unlock(&k->shared.mutex_counters);

    //calcolo percentuale spawned/total
    double percentage = 0.0;
    if (total > 0) {
        percentage = ((double)spawned / total) * 100.0;
    }

    printf("=== PERIODIC UPDATE ===\nScore: %d | Customers in restaurant: %d | Spawned: %d/%d (%.1f%%)\n", current_score, in_restaurant, spawned, total, percentage);
}

//libera tutta la memoria allocata dinamicamente in init_kitchen e distrugge mutex/semafori.
void cleanup_kitchen(Kitchen *k) {
    for (int i = 0; i < k->resources_size; i++) {
        for (int j = 0; j < k->resources[i].total_quantity; j++) {
            pthread_mutex_destroy(&k->resources[i].units[j].mutex_res);
        }
    }

    //code dei cuochi
    for (int i = 0; i < k->num_cooks; i++) {
        pthread_mutex_destroy(&k->cook_queues[i].mutex_queue);
        sem_destroy(&k->cook_queues[i].sem_spot);
        sem_destroy(&k->cook_queues[i].sem_empty);
    }
    free(k->cook_queues);

    //clienti (slot)
    for (int i = 0; i < k->max_customers; i++) {
        pthread_mutex_destroy(&k->customers[i].mutex_patience);
    }
    free(k->customers);

    //mailbox dei camerieri (incluso il buffer items allocato dinamicamente)
    for (int i = 0; i < k->num_waiters; i++) {
        free(k->waiter_mailboxes[i].items);
        pthread_mutex_destroy(&k->waiter_mailboxes[i].mutex_notify);
        sem_destroy(&k->waiter_mailboxes[i].sem_notify);
    }
    free(k->waiter_mailboxes);

    //parte condivisa
    pthread_mutex_destroy(&k->shared.mutex_counters);
    sem_destroy(&k->shared.state.sem_free_spots);
    sem_destroy(&k->shared.sem_orders);

    //lavandino
    pthread_mutex_destroy(&k->sink_mutex);
}