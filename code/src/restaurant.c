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

void init_kitchen(Kitchen *k, Menu *menu, ResourceGroup *resources, int resources_size, int num_cooks, int max_customers, int total_customers, int game_speed, int num_waiters) {
    k->resources = resources;
    k->resources_size = resources_size;
    k->num_cooks = num_cooks;
    k->max_customers = max_customers;
    k->num_waiters = num_waiters;

    //inizializzazione dell'array di mailbox = message passing tra thread
    k->waiter_mailboxes = malloc(num_waiters * sizeof(WaiterMailbox));
    if (k->waiter_mailboxes == NULL) {
        printf("Errore malloc waiter_mailboxes");
        exit(EXIT_FAILURE);
    }
    for (int i = 0; i < num_waiters; i++) {
        k->waiter_mailboxes[i].count = 0;
        pthread_mutex_init(&k->waiter_mailboxes[i].mutex_notify, NULL);
        sem_init(&k->waiter_mailboxes[i].sem_notify, 0, 0);
    }
 
    //parte condivisa anche con i thread cliente
    k->shared.menu = menu;
    k->shared.game_speed = game_speed;
    pthread_mutex_init(&k->shared.mutex_counters, NULL);
    pthread_mutex_init(&k->shared.mutex_dish, NULL);
 
    k->shared.state.customers_in_restaurant = 0;
    k->shared.state.customers_spawned = 0;
    k->shared.state.customers_total = total_customers;
    k->shared.state.customers_left_unserved = 0;
    k->shared.state.is_closed = 0;
    sem_init(&k->shared.state.sem_free_spots, 0, max_customers);
    sem_init(&k->shared.sem_orders, 0, 0);
 
    //parte solo "di cucina"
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
        k->cook_queues[i].total_cooking_time = 0;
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
        k->customers[i].number_of_dishes_served = 0;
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
    CookQueue *coda= &kitchen->cook_queues[cook_id]; //coda per cuoco secifico
    ResourceUnit *assigned_resources[MAX_REQ_PER_DISH] = {NULL}; //inizializzo l'array di puntatori alle risorse assegnate al cuoco per cucinare il piatto corrente a NULL
 
    printf("Cook thread started, cook_id=%d\n", cook_id);
 
    while(1){
        int assigned_resources_count=0; //inizializzo il numero di risorse assegnate al cuoco per cucinare il piatto corrente a 0

        pthread_mutex_lock(&kitchen->shared.mutex_counters);
        int closed = kitchen->shared.state.is_closed;
        pthread_mutex_unlock(&kitchen->shared.mutex_counters);

        pthread_mutex_lock(&coda->mutex_queue);
        int elementi = coda->count; //controllo quanti elementi ho nella coda
        pthread_mutex_unlock(&coda->mutex_queue);

        if(closed && elementi == 0){
            printf("Il cuoco %d ha finito il turno e va a casa.\n", cook_id);
            break;
        }

        //CUOCO CUCINA IL PRIMO PIATTO CHE HA IN CODA (si basa sulla priorità l'ordine, ma sceglie solo ciò che è fattibile)
        if(sem_trywait(&coda->sem_full)==0){
        
            pthread_mutex_lock(&coda->mutex_queue);
            priority_update(kitchen, coda);
            int cookable_dish_found = 0;
            AssignedDish comanda;
            int idx_to_cook = -1;
            int previous_cleaning_time = 0; //variabile per la pulizia (parziale o totale) prima della preparazione (se necessaria)

            int tmp_assigned_count = 0;
            ResourceUnit *tmp_assigned_resources[MAX_REQ_PER_DISH] = {NULL};
            int tmp_previous_cleaning_time = 0;
            double tmp_dirty_penalty = 0.0;
            int customer_gone = 0;
           
            for(int i=0; i<coda->count; i++){
                int current_idx = (coda->head +i) % MAX_COOK_QUEUE;
                AssignedDish tmp_comanda = coda->items[current_idx];

                //controllo sullo stato del cliente (se presento o meno)
                pthread_mutex_lock(&kitchen->shared.mutex_counters);
                if (kitchen->customers[tmp_comanda.table_slot].status == CUSTOMER_LEFT || kitchen->customers[tmp_comanda.table_slot].id != tmp_comanda.customer_id) {
                    customer_gone = 1;
                }
                pthread_mutex_unlock(&kitchen->shared.mutex_counters);

                if (customer_gone) {
                    //piatto estratto per rimuoverlo dalla coda del cuoco
                    cookable_dish_found = 1;
                    comanda = tmp_comanda;
                    idx_to_cook = i; 
                    break; 
                }

                //previa allocazione (simulazione) delle risorse per la fattibilità del piatto
                int cookable = 1;
                tmp_assigned_count = 0;
                tmp_previous_cleaning_time = 0;
                tmp_dirty_penalty = 0;
                tmp_comanda.cleaning_time_required = 0;

                for(int req=0; req<tmp_comanda.dish_ordered.req_count; req++){
                    int res_found = 0;
                    for(int j=0; j<kitchen->resources_size; j++){
                        if(strcmp(kitchen->resources[j].name, tmp_comanda.dish_ordered.required_resources[req]) == 0){
                            int best_k = -1, best_dirty = 0;
                            for(int k=0; k<kitchen->resources[j].total_quantity; k++){
                                pthread_mutex_lock(&kitchen->resources[j].units[k].mutex_res);

                                int already_picked = 0;
                                for(int p=0; p<tmp_assigned_count; p++){
                                    if(tmp_assigned_resources[p] == &kitchen->resources[j].units[k]){
                                        already_picked = 1;
                                        break;
                                    }
                                }

                                int libera = (kitchen->resources[j].units[k].status == RES_FREE && !already_picked);
                                int sporco = kitchen->resources[j].units[k].consecutive_dirty_uses;
                                
                                if(libera && (best_k == -1 || sporco<best_dirty)){
                                    if(best_k != -1) pthread_mutex_unlock(&kitchen->resources[j].units[best_k].mutex_res);
                                    best_dirty = sporco;
                                    best_k = k;
                                } else {
                                    pthread_mutex_unlock(&kitchen->resources[j].units[k].mutex_res);
                                }
                            }

                            if (best_k != -1) {
                            // Alloca temporaneamente l'unità
                                kitchen->resources[j].units[best_k].status = RES_IN_USE;
                                tmp_assigned_resources[tmp_assigned_count++] = &kitchen->resources[j].units[best_k];
                                tmp_comanda.cleaning_time_required += kitchen->resources[j].clean_time;
                                if (best_dirty >= 1) {
                                    tmp_previous_cleaning_time += kitchen->resources[j].clean_time;
                                    tmp_dirty_penalty += pow(2, best_dirty) * log2(1 + kitchen->resources[j].clean_time);
                                }
                                res_found = 1;
                                pthread_mutex_unlock(&kitchen->resources[j].units[best_k].mutex_res);
                            }
                            break;  //passaggio al piatto successivo
                        }
                    }

                    if (!res_found) {
                        cookable = 0; // Manca almeno una risorsa fisica, abbandoniamo l'ispezione di questo piatto
                        break;
                    }
                }

                if (cookable) {
                    cookable_dish_found = 1;
                    comanda = tmp_comanda;
                    comanda.dirty_penalty = tmp_dirty_penalty;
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
                int elements_to_shift = coda->count - 1 - idx_to_cook;
                for (int step = 0; step < elements_to_shift; step++) {
                    int from = (coda->head + idx_to_cook + step + 1) % MAX_COOK_QUEUE;
                    int to = (coda->head + idx_to_cook + step) % MAX_COOK_QUEUE;
                    coda->items[to] = coda->items[from];
                }
                coda->tail = (coda->tail - 1 + MAX_COOK_QUEUE) % MAX_COOK_QUEUE;
                coda->count--;
                coda->total_cooking_time -= comanda.dish_ordered.cooking_time;
                pthread_mutex_unlock(&coda->mutex_queue);
                
                if (customer_gone) {
                    //controllo sulle risorse (se presenti) erroneamente trattenute/allocate (se il cliente non c'è)
                    for (int j = 0; j < tmp_assigned_count; j++) {
                        pthread_mutex_lock(&tmp_assigned_resources[j]->mutex_res);
                        tmp_assigned_resources[j]->status = RES_FREE;
                        pthread_mutex_unlock(&tmp_assigned_resources[j]->mutex_res);
                    }
                    sem_post(&coda->sem_empty);
                    continue;
                }

                //piatto pronto per la fase di pulizia/cottura
                assigned_resources_count = tmp_assigned_count;
                for (int p = 0; p < tmp_assigned_count; p++) {
                    assigned_resources[p] = tmp_assigned_resources[p];
                }
                previous_cleaning_time = tmp_previous_cleaning_time;
                comanda.ready = 1;
            
                sem_post(&coda->sem_empty); //avviso che si è liberato uno spazio

                //preparazione
                printf("cuoco %d prepara %s per cliente %d...\n", cook_id, comanda.dish_ordered.name, comanda.customer_id);
                int dirtiness_level = 0;    //controllo sul livello di sporco per le risorse acquisite  
                int target_waiter = comanda.waiter_id;  //riferimento al cameriere che ha portato la comanda

                //controllo (prima della preparazione) se si può procedere o se è necessario pulire le risorse
                for(int j=0; j<assigned_resources_count; j++){
                    pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                    dirtiness_level += assigned_resources[j]->consecutive_dirty_uses;
                    pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
                }

                //se le risorse sono troppo sporche, lavaggio prima di cucinare
                if(dirtiness_level >= 5) {              
                    pthread_mutex_lock(&kitchen->sink_mutex); //attesa bloccante
                    
                    usleep((previous_cleaning_time * 1000000) / kitchen->shared.game_speed);
                    
                    //il cuoco ha pulito tutto ciò che aveva e che era sporco
                    for(int j=0; j<assigned_resources_count; j++){
                        pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                        if(assigned_resources[j]->consecutive_dirty_uses >= 1)
                            assigned_resources[j]->consecutive_dirty_uses = 0;
                        pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
                    }
                    pthread_mutex_unlock(&kitchen->sink_mutex);
                    
                    dirtiness_level = 0;
                    comanda.dirty_penalty = 0; // PENALITA' AZZERATA PERCHE' HA LAVATO PRIMA
                }

                //preparazione effettiva (IL TEMPO DI COTTURA)
                usleep((comanda.dish_ordered.cooking_time * 1000000) / kitchen->shared.game_speed);
                printf("cuoco %d ha finito %s per cliente %d...\n", cook_id, comanda.dish_ordered.name, comanda.customer_id);

                //aumento degli usi consecutivi e rilascio risorse
                for(int j=0; j<assigned_resources_count; j++){
                    pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                    assigned_resources[j]->consecutive_dirty_uses++;
                    assigned_resources[j]->status = RES_FREE;
                    pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
                }

                //lavaggio post cottura (se possibile, non bloccante)
                if (pthread_mutex_trylock(&kitchen->sink_mutex) == 0) {
                    usleep((comanda.cleaning_time_required * 1000000) / kitchen->shared.game_speed);
                    for(int j=0; j<assigned_resources_count; j++){
                        pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                        assigned_resources[j]->consecutive_dirty_uses = 0;
                        pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
                    }
                    pthread_mutex_unlock(&kitchen->sink_mutex);
                }

                pthread_mutex_lock(&kitchen->shared.mutex_counters);
                customer_gone = (kitchen->customers[comanda.table_slot].status == CUSTOMER_LEFT || kitchen->customers[comanda.table_slot].id != comanda.customer_id);
                pthread_mutex_unlock(&kitchen->shared.mutex_counters);

                //secondo controllo sulla presenza del cliente (post cottura, nel mentre potrebbe essere uscito)
                if (!customer_gone) {
                    //rilascio delle risorse nella mailbox
                    pthread_mutex_lock(&kitchen->waiter_mailboxes[target_waiter].mutex_notify);
                    int mail_idx = kitchen->waiter_mailboxes[target_waiter].count;
                    kitchen->waiter_mailboxes[target_waiter].items[mail_idx] = comanda;
                    kitchen->waiter_mailboxes[target_waiter].count++;
                    pthread_mutex_unlock(&kitchen->waiter_mailboxes[target_waiter].mutex_notify);

                    sem_post(&kitchen->waiter_mailboxes[target_waiter].sem_notify);
                } else {
                    printf("Cuoco %d butta via %s perché il cliente %d se n'è andato.\n", cook_id, comanda.dish_ordered.name, comanda.customer_id);
                }
            } else {
                // NESSUN piatto in tutta la coda ha le risorse necessarie disponibili (STALLO).
                pthread_mutex_unlock(&coda->mutex_queue);
                sem_post(&coda->sem_full); // Restituisce il "gettone" del semaforo per non alterare il conteggio
                usleep(1500000 / kitchen->shared.game_speed); // Backoff: cede la CPU in attesa che si liberi un forno
                continue;
            }
        }
        //IL CUOCO PULISCE O NON FA NULLA (non ci sono piatti da preparare)
        else {
            int cleaned_something = 0;
            for(int i = 0; i < kitchen->resources_size; i++) { //tante iterazioni quanti i tipi diversi di risorse
                for(int j = 0; j < kitchen->resources[i].total_quantity; j++) { //tante iterazioni quanto il numero di elementi per ogni risorsa
                    //controllo sulla possibilità di prendere la risorsa (o di usare il mutex)
                    if (pthread_mutex_trylock(&kitchen->resources[i].units[j].mutex_res) == 0) {
                        //controllo se è effettivamente libera e se è sporca
                        if(kitchen->resources[i].units[j].status == RES_FREE && kitchen->resources[i].units[j].consecutive_dirty_uses > 0) {
                            
                            //tentativo di occupare il lavandino (sink_mutex)
                            if (pthread_mutex_trylock(&kitchen->sink_mutex) == 0) {
                                printf("Cuoco %d pulisce la risorsa %s...\n", cook_id, kitchen->resources[i].name);
                                kitchen->resources[i].units[j].status = RES_IN_USE;
                                //tempo di pulizia della risorsa (ancora bloccata)
                                usleep((kitchen->resources[i].clean_time * 1000000) / kitchen->shared.game_speed);
                                kitchen->resources[i].units[j].status = RES_FREE;
                                kitchen->resources[i].units[j].consecutive_dirty_uses = 0;
                                pthread_mutex_unlock(&kitchen->sink_mutex); //rilascio del lavandino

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
                usleep(1000000 / kitchen->shared.game_speed); 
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
    int orders_in_queue = 0; //numero di ordini in coda per quel cameriere, inizialmente 0

    printf("Waiter thread started, waiter_id=%d\n", waiter_arg->waiter_id);
 
    while(1){
        //SVEGLIA: Controllo se il ristorante sta chiudendo
        pthread_mutex_lock(&kitchen->shared.mutex_counters);
        int closed = kitchen->shared.state.is_closed;
        pthread_mutex_unlock(&kitchen->shared.mutex_counters);

        if(closed == 2){    //attesa di tutti i cuochi (per piatti presenti nella coda in fase di chiusura)
            pthread_mutex_lock(&kitchen->waiter_mailboxes[waiter_id].mutex_notify);
            int notifiche_restanti = kitchen->waiter_mailboxes[waiter_id].count;
            pthread_mutex_unlock(&kitchen->waiter_mailboxes[waiter_id].mutex_notify);
            
            if(notifiche_restanti == 0){
                printf("Il cameriere %d ha finito il turno e va a casa.\n", waiter_id);
                break;
            }
        }

        //RICEZIONE NOTIFICHE DA CUOCHI E CONSEGNA PIATTI AI CLIENTI
        //logica senza polling, non bloccante e senza busy waiting
        while (sem_trywait(&kitchen->waiter_mailboxes[waiter_id].sem_notify) == 0) {
            
            //se sem_trywait restituisce 0, c'è un messaggio
            pthread_mutex_lock(&kitchen->waiter_mailboxes[waiter_id].mutex_notify);
            
            //solo l'ultima notifica inserita (logica FIFO)
            int idx = kitchen->waiter_mailboxes[waiter_id].count - 1;
            AssignedDish comanda = kitchen->waiter_mailboxes[waiter_id].items[idx];
            kitchen->waiter_mailboxes[waiter_id].count--; // Riduco il contatore
            
            pthread_mutex_unlock(&kitchen->waiter_mailboxes[waiter_id].mutex_notify);

            //controllo dello stato del cliente
            pthread_mutex_lock(&kitchen->shared.mutex_counters);
            int cliente_andato = 0;
            if (kitchen->customers[comanda.table_slot].status == CUSTOMER_LEFT || 
                kitchen->customers[comanda.table_slot].id != comanda.customer_id) {
                cliente_andato = 1;
            }
            pthread_mutex_unlock(&kitchen->shared.mutex_counters);
            if (cliente_andato) {
                continue; //se il cliente se n'è andato si passa alla notifica successiva (se presente)
            }
            if (comanda.ready == 1) {
                printf("Cameriere %d serve %s al cliente %d\n", waiter_id, comanda.dish_ordered.name, comanda.customer_id);
                servi_piatto(kitchen, comanda.table_slot, comanda);
            } 
        }
        
        //INTRATTENIMENTO O RACCOLTA ORDINI
        if(sem_trywait(&kitchen->shared.sem_orders)==0){
            //c'è un ordine allora lo elaboro
            ordinazioni(kitchen, waiter_arg);
            usleep(1000000 / kitchen->shared.game_speed);
        } else {
            // non ci sono ordini, intrattengo
            int prob = rand_r(&random_seed) % 100;
            if (prob > ENTER_PROB) {
                int min_patience = 100;
                int index = -1; //inizializzato a -1 per indicare "nessun cliente trovato"
                
                for (int i = 0; i < kitchen->max_customers; i++) {
                    pthread_mutex_lock(&kitchen->shared.mutex_counters);
                    CustomerStatus current_status = kitchen->customers[i].status;
                    pthread_mutex_unlock(&kitchen->shared.mutex_counters);
                    
                    //ricerca di un cliente in attesa del cibo (ORDER_TAKEN)
                    if (current_status == ORDER_TAKEN){
                        pthread_mutex_lock(&kitchen->customers[i].mutex_patience);
                        if(kitchen->customers[i].patience_level < min_patience) {
                            min_patience = kitchen->customers[i].patience_level;
                            index = i;
                        }    
                    pthread_mutex_unlock(&kitchen->customers[i].mutex_patience);
                    }
                }
                
                //cliente trovato = modifica, altrimenti niente
                if (index != -1) {
                    int entertainment = (rand_r(&random_seed) % 100) - 5;
                    
                    pthread_mutex_lock(&kitchen->customers[index].mutex_patience);
                    kitchen->customers[index].patience_level += entertainment;
                    if (kitchen->customers[index].patience_level < 0) {
                        kitchen->customers[index].patience_level = 0; // lo butto fuori
                    }
                    pthread_mutex_unlock(&kitchen->customers[index].mutex_patience);
                    
                    if (entertainment > 0) {
                        printf("Cameriere %d intrattiene cliente %d, livello di pazienza sale di %d\n", waiter_id, kitchen->customers[index].id, entertainment);
                    } else if(entertainment < 0){
                        int calo = entertainment * -1;  //valori a video sempre positivi
                        printf("Cameriere %d infastidisce cliente %d, livello di pazienza scende di %d\n", waiter_id, kitchen->customers[index].id, calo);
                    } else {
                        printf("Cameriere %d interagisce con cliente %d, nessun effetto sulla pazienza\n", waiter_id, kitchen->customers[index].id);                       
                    }
                }
                usleep(1000000 / kitchen->shared.game_speed);
            } else usleep(1000000 / kitchen->shared.game_speed);    //backoff, evita busy waiting e consumo della CPU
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
    customer->total_cooking_time = 0;
    customer->time_to_serve = 0;
    customer->number_of_dishes_served=0;

    pthread_mutex_lock(&shared->mutex_counters);
    for(int i = 0; i < ORDER_SIZE; i++) {
        int piatto = (rand_r(&random_seed) % shared->menu->menu_size); //scelgo un piatto casuale dal menu
        customer->order[i] = shared->menu->menu[piatto]; //assegno il piatto scelto all'ordine del cliente
        customer->total_price += customer->order[i].price; //aggiorno il prezzo totale dell'ordine
        customer->total_cooking_time += customer->order[i].cooking_time; //aggiorno il tempo totale di preparazione dell'ordine
        customer->order[i].name[MAX_NAME_LEN - 1] = '\0'; //assicuro che il nome del piatto sia terminato correttamente
        customer->order[i].dish_status = SELECTED;
    }
    // 1. Base solida: il tempo di cottura + un fattore di attesa in coda stimato (es. proporzionale al numero di cuochi/clienti)
  //  int base_patience = customer->total_cooking_time * 2 + 50;

    // 2. Un range di randomizzazione sano (es. fino al doppio del tempo di cottura)
   // int random_range = customer->total_cooking_time * 2;
   // customer->patience_level = base_patience + (rand_r(&random_seed) % random_range);
 //   customer->patience_level = (rand_r(&random_seed) % (customer->total_cooking_time))+ 100;  
   // pthread_mutex_unlock(&shared->mutex_counters);


    int load_factor = shared->state.customers_in_restaurant;
    // margine base proporzionale al carico attuale del ristorante
    int base_patience = customer->total_cooking_time + (customer->total_cooking_time / 2) * load_factor;
    int random_range = customer->total_cooking_time;

    customer->patience_level = base_patience + (rand_r(&random_seed) % random_range);
    pthread_mutex_unlock(&shared->mutex_counters);

    printf("Customer thread started, customer_id=%d, patience_level=%d\n", customer->id, customer->patience_level);

    printf("Customer %d ordered: ", customer->id);
    for(int i = 0; i < ORDER_SIZE; i++) {
        printf("%s, price: %d  ", customer->order[i].name, customer->order[i].price);
    }
    printf("\nTotal price: %d\n", customer->total_price);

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

        usleep(1000000 / shared->game_speed);
        
        pthread_mutex_lock(&customer->mutex_patience);
        if (customer->patience_level > customer->time_to_serve) {
            customer->time_to_serve++; //cliente ha ancora pazienza
        }
        pthread_mutex_unlock(&customer->mutex_patience);
    }
 
    pthread_mutex_lock(&shared->mutex_counters);
    customer->status = CUSTOMER_LEFT;//cliente se ne va
    shared->state.customers_in_restaurant--;
    pthread_mutex_unlock(&shared->mutex_counters);
    //valori salvati in una "istantanea" prima che il cliente lasci il ristorante, evita che si modifichino erroneamente
    pthread_mutex_lock(&customer->mutex_patience);
    int final_time_to_serve = customer->time_to_serve;
    int final_patience_level = customer->patience_level;
    pthread_mutex_unlock(&customer->mutex_patience);

    if(final_time_to_serve >= final_patience_level){
        pthread_mutex_lock(&shared->mutex_counters);
        shared->state.customers_left_unserved++;
        pthread_mutex_unlock(&shared->mutex_counters);
        pthread_mutex_lock(&mutex_score);
        //PENALITA' SE CLIENTE NON SERVITO
        score -= customer->total_price*(log2(1 + ((double)final_patience_level / (1 + customer->number_of_dishes_served))));
        printf("Customer thread lefted, customer_id=%d has run out of patience\n SCORE: %d\n", customer->id, score);
        pthread_mutex_unlock(&mutex_score);
    } else if(customer->number_of_dishes_served==ORDER_SIZE){
        pthread_mutex_lock(&mutex_score);
        //PREMIO PER CLIENTE COMPLETAMENTE SERVITO
        score += customer->total_price*(1 - ((double)final_time_to_serve / final_patience_level));
        printf("Customer thread lefted, customer_id=%d has been completely served\n SCORE: %d\n", customer->id, score);
        pthread_mutex_unlock(&mutex_score);
    }
 
    //posto libero, incrementato il semaforo
    sem_post(&shared->state.sem_free_spots);
    pthread_exit(NULL);
}

void assegna_piatto(Kitchen *kitchen, AssignedDish piatto) {
    int cuoco = 0;
    int minimo = MAX_COOK_QUEUE + 1;

    //trovo il cuoco più libero (in termini di tempo) -> pseudo SJF
    int minimo_lavoro = -1;

    for(int i = 0; i < kitchen->num_cooks; i++) {
        pthread_mutex_lock(&kitchen->cook_queues[i].mutex_queue);
        int tmp = kitchen->cook_queues[i].total_cooking_time;
        pthread_mutex_unlock(&kitchen->cook_queues[i].mutex_queue);

        if(minimo_lavoro == -1 || tmp < minimo_lavoro){
            minimo_lavoro = tmp;
            cuoco = i;
        }
    }

    //aggiunta del piatto nella coda del cuoco scelto
    CookQueue *coda = &kitchen->cook_queues[cuoco];
    
    sem_wait(&coda->sem_empty);
    
    pthread_mutex_lock(&coda->mutex_queue);
    coda->total_cooking_time += piatto.dish_ordered.cooking_time;
    coda->items[coda->tail] = piatto;
    coda->tail = (coda->tail + 1) % MAX_COOK_QUEUE;
    coda->count++;
    pthread_mutex_unlock(&coda->mutex_queue);

    sem_post(&coda->sem_full);
}

int ordinazioni(Kitchen *kitchen, WaiterArgs *waiter_arg) {
    int idx = -1;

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
    }
    pthread_mutex_unlock(&kitchen->shared.mutex_counters);

    if (idx == -1) return 0; // nessuno in attesa -> qui entra l'intrattenimento

    Customer *cliente = &kitchen->customers[idx];
    printf("Cameriere %d ha preso l'ordine del cliente %d\n", waiter_arg->waiter_id, cliente->id);

    pthread_mutex_lock(&cliente->mutex_patience);
    int current_patience = cliente->patience_level;
    pthread_mutex_unlock(&cliente->mutex_patience);

    for (int d = 0; d < ORDER_SIZE; d++) {    
        cliente->order[d].dish_status = ORDERED;
        double slack = (double)(current_patience - cliente->order[d].cooking_time);
        double epsilon = (double)cliente->order[d].cooking_time;
        double priority = (double)cliente->order[d].price / (fmax(slack, epsilon)*(ORDER_SIZE-cliente->number_of_dishes_served));       //da valutare (risorse)*(ORDER_SIZE-cliente->number_of_dishes_served)

        AssignedDish piatto = { 
            .dish_ordered = cliente->order[d], 
            .customer_id = cliente->id, 
            .table_slot = idx, 
            .ready = 0,
            .waiter_id = waiter_arg->waiter_id, //ogni cameriere firma la comanda
            .epsilon = epsilon,
            .slack = slack,
            .priority = priority
        };

        // Mando il piatto direttamente alla cucina
        assegna_piatto(kitchen, piatto); 
    }
    return 1;
}

void servi_piatto(Kitchen *kitchen, int table_slot, AssignedDish comanda) {
    pthread_mutex_lock(&kitchen->shared.mutex_counters);

    Customer *cliente = &kitchen->customers[table_slot];
    for (int i = 0; i < ORDER_SIZE; i++) {
        //se il nome coincide e il piatto è ancora in stato ORDERED (non consegnato) --> ovviare ai piatti doppi
        if (strcmp(cliente->order[i].name, comanda.dish_ordered.name) == 0 && cliente->order[i].dish_status == ORDERED) {
            cliente->order[i].dish_status = RECEIVED;   //piatto segnato come ricevuto
            cliente->number_of_dishes_served++;
            if (comanda.dirty_penalty > 0.0) { //modifica del valore solo se il piatto è stato cucinato con risorse sporche
                pthread_mutex_lock(&mutex_score);
                //arrotonda il valore all'intero successivo (sempre per eccesso)
                score -= (int)ceil(comanda.dirty_penalty);
                pthread_mutex_unlock(&mutex_score);
            }
            break;
        }
    }

    pthread_mutex_unlock(&kitchen->shared.mutex_counters);
}

void priority_update(Kitchen *kitchen, CookQueue *coda) {
    if (coda->count <= 1) {
        return; //niente da confrontare/ordinare
    }

    //1) ricalcolo priorità/slack aggiornati per ogni piatto in coda
    for (int i = 0; i < coda->count; i++) {
        int curr_idx = (coda->head + i) % MAX_COOK_QUEUE;
        AssignedDish *dish = &coda->items[curr_idx];

        Customer *cliente = &kitchen->customers[dish->table_slot];

        pthread_mutex_lock(&cliente->mutex_patience);
        int current_patience = cliente->patience_level;
        int current_time_to_serve = cliente->time_to_serve; //letto sotto lo stesso lock: era il bug precedente
        pthread_mutex_unlock(&cliente->mutex_patience);

        int remaining_patience = current_patience - current_time_to_serve;
        double current_slack = (double)(remaining_patience - dish->dish_ordered.cooking_time);
        double current_priority = (double)(dish->dish_ordered.price) / (fmax(current_slack, dish->epsilon)*(ORDER_SIZE-cliente->number_of_dishes_served));    //*(ORDER_SIZE-cliente->number_of_dishes_served)

        dish->slack = current_slack;
        dish->priority = current_priority;
    }

    //2) selection sort sulla coda circolare, per priorità decrescente a partire da head
    //   costo O(count^2), accettabile perché MAX_COOK_QUEUE=50 e coda->mutex_queue è già
    //   detenuto dal chiamante (cook_t), quindi nessun altro thread tocca la coda nel frattempo
    for (int i = 0; i < coda->count - 1; i++) {
        int best_logical = i;
        int best_phys = (coda->head + i) % MAX_COOK_QUEUE;
        double best_priority = coda->items[best_phys].priority;

        for (int j = i + 1; j < coda->count; j++) {
            int phys_j = (coda->head + j) % MAX_COOK_QUEUE;
            if (coda->items[phys_j].priority > best_priority) {
                best_priority = coda->items[phys_j].priority;
                best_logical = j;
                best_phys = phys_j;
            }
        }

        if (best_logical != i) {
            int phys_i = (coda->head + i) % MAX_COOK_QUEUE;
            AssignedDish temp = coda->items[phys_i];
            coda->items[phys_i] = coda->items[best_phys];
            coda->items[best_phys] = temp;
        }
    }
}

void periodic_print_status(Kitchen *k) {
    pthread_mutex_lock(&mutex_score);
    int current_score = score;
    pthread_mutex_unlock(&mutex_score);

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