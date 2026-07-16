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

    //inizializzazione dell'array di mailbox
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
 
    // --- parte condivisa anche con i thread cliente ---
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
        k->customers[i].number_of_dishes_served = 0;
        k->customers[i].total_price = 0;
        pthread_mutex_init(&k->customers[i].mutex_patience, NULL);
    }
    for (int i = 0; i < max_customers; i++) {
        k->customers[i].status = NOT_PRESENT;
    }
}

void *cook_t(void *arg){            //qui usiamo solo algo di chi e libero, nelle istruzoini dice di controllare cooking time cc anche||posso anche scelgiere di far preparare i piatti a cuochi diversi per lo stesso cliente
    CookArgs *cook_arg = (CookArgs *)arg;
    int cook_id = cook_arg->cook_id;
    Kitchen *kitchen = cook_arg->kitchen;
    CookQueue *coda= &kitchen->cook_queues[cook_id]; //coda per cuoco secifico
    ResourceUnit *assigned_resources[MAX_REQ_PER_DISH]; //inizializzo l'array di puntatori alle risorse assegnate al cuoco per cucinare il piatto corrente a NULL
 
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
            pthread_mutex_unlock(&coda->mutex_queue);
            printf("Il cuoco %d ha finito il turno e va a casa.\n", cook_id);
            break;
        }

        //CUOCO CUCINA IL PIATTO CHE HA IN CODA (controlla eventuali segnalazioni)
        if(sem_trywait(&coda->sem_full)==0){
        
        pthread_mutex_lock(&coda->mutex_queue);
        AssignedDish comanda= coda->items[coda->head];
        coda->head = (coda->head +1) % MAX_COOK_QUEUE;
        coda->count--;
        pthread_mutex_unlock(&coda->mutex_queue);
        comanda.cleaning_time_required=0;
        comanda.dirty_penalty=0;

        sem_post(&coda->sem_empty); //avviso che si è liberato uno spazio

        //GESTIONE COMANDE
        if(closed){
            continue;   //butto via le comande se ristorante chiuso
        }

        //butto via se arrabbiati
        pthread_mutex_lock(&kitchen->shared.mutex_counters);
        int customer_gone=0;
        if(kitchen->customers[comanda.table_slot].status == CUSTOMER_LEFT || kitchen->customers[comanda.table_slot].id != comanda.customer_id ){
            customer_gone=1;
        }
        pthread_mutex_unlock(&kitchen->shared.mutex_counters);

        if(customer_gone){
            printf("cuoco %d butta comanda '%s' del cliente %d che se n'è andato via arrabbiato\n",cook_id, comanda.dish_ordered.name, comanda.customer_id);
            continue;
        }

        //preparazione
        printf("cuoco %d prepara %s per cliente %d...\n", cook_id, comanda.dish_ordered.name, comanda.customer_id);
        int coockable=1;    //flag per capire se il cuoco ha trovato tutte le risorse necessarie per cucinare il piatto
        //assegnazione risorse, tante iterazioni quante sono le risorse richieste dal piatto
        for(int i=0; i<comanda.dish_ordered.req_count; i++){
            int risorsa_trovata=0;
    
            //itero per tutti i gruppi di risorse per trovare quello che corrisponde al nome della risorsa richiesta dal piatto
            for(int j=0; j<kitchen->resources_size; j++){
                if(strcmp(kitchen->resources[j].name, comanda.dish_ordered.required_resources[i])==0){
                    //per ogni tipo di risorsa controllo se c'è un'unità libera, se sì la assegno al cuoco, se no libero le risorse già assegnate e riprovo
                    for(int k=0; k<kitchen->resources[j].total_quantity; k++){
                        pthread_mutex_lock(&kitchen->resources[j].units[k].mutex_res); //blocco la risorsa prima di cambiarne lo stato
                        if(kitchen->resources[j].units[k].status == RES_FREE){    
                            kitchen->resources[j].units[k].status = RES_IN_USE;
                            assigned_resources[assigned_resources_count] = &kitchen->resources[j].units[k]; //assegno la risorsa al cuoco
                            assigned_resources_count++;
                            comanda.cleaning_time_required += kitchen->resources[j].clean_time;
                            risorsa_trovata=1;
                            pthread_mutex_unlock(&kitchen->resources[j].units[k].mutex_res);
                            break;
                        }
                        pthread_mutex_unlock(&kitchen->resources[j].units[k].mutex_res);
                    }
                    break; //esco dal ciclo delle risorse, ho trovato il gruppo di risorse che mi interessa
                }
            }

            //libero se non trovo almeno una risorsa libera per il piatto corrente
            if(!risorsa_trovata){
                printf("cuoco %d non trova unità libera della risorsa %s per preparare %s per cliente %d...\n", cook_id, comanda.dish_ordered.required_resources[i], comanda.dish_ordered.name, comanda.customer_id);
                coockable=0;
                break;
            } 
        }
        
        if(!coockable){
            printf("cuoco %d non può cucinare %s per cliente %d perchè non ha trovato tutte le risorse necessarie\n", cook_id, comanda.dish_ordered.name, comanda.customer_id);
            for(int j=0; j<assigned_resources_count; j++){
                pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                assigned_resources[j]->status = RES_FREE;
                pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
            }
            comanda.ready = -1;
            comanda.cleaning_time_required=0;
        } else {
            comanda.ready=1;
            usleep(comanda.dish_ordered.cooking_time % 1000000);
            printf("cuoco %d ha finito %s per cliente %d...\n", cook_id, comanda.dish_ordered.name, comanda.customer_id);
            for(int j=0; j<assigned_resources_count; j++){
                pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                comanda.dirty_penalty += assigned_resources[j]->consecutive_dirty_uses;
                assigned_resources[j]->consecutive_dirty_uses++;
                assigned_resources[j]->status = RES_FREE;
                pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
            }
        }

        int target_waiter = comanda.waiter_id;  //riferimento al cameriere che ha portato la comanda
        
        pthread_mutex_lock(&kitchen->waiter_mailboxes[target_waiter].mutex_notify);
        int mail_idx = kitchen->waiter_mailboxes[target_waiter].count; //riferimento al piatto all'interno dell'ordine del 
        kitchen->waiter_mailboxes[target_waiter].items[mail_idx] = comanda;
        kitchen->waiter_mailboxes[target_waiter].count++;
        pthread_mutex_unlock(&kitchen->waiter_mailboxes[target_waiter].mutex_notify);

        sem_post(&kitchen->waiter_mailboxes[target_waiter].sem_notify);
        } 
        //IL CUOCO PULISCE O NON FA NULLA (non ci sono piatti da preparare)
        else {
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
                                pthread_mutex_unlock(&kitchen->resources[i].units[j].mutex_res);    //rilascio della risorsa
                                pthread_mutex_unlock(&kitchen->sink_mutex); //rilascio del lavandino
                            }
                        }
                        //rilascio della risorsa (necessario se ha successo solo il primo trylock)
                        pthread_mutex_unlock(&kitchen->resources[i].units[j].mutex_res);
                    }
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
    int orders_in_queue = 0; //numero di ordini in coda per quel cameriere, inizialmente 0

    printf("Waiter thread started, waiter_id=%d\n", waiter_arg->waiter_id);
 
    while(1){
        //SVEGLIA: Controllo se il ristorante sta chiudendo
        pthread_mutex_lock(&kitchen->shared.mutex_counters);
        int closed = kitchen->shared.state.is_closed;
        pthread_mutex_unlock(&kitchen->shared.mutex_counters);

        if(closed){
            printf("Il cameriere %d ha finito il turno e va a casa.\n", waiter_id);
            break;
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
            else if (comanda.ready == -1) {
                printf("Cameriere %d riassegna il piatto %s fallito del cliente %d\n", waiter_id, comanda.dish_ordered.name, comanda.customer_id);
                comanda.ready = 0;
                assegna_piatto(kitchen, comanda);
            }
        }
        
        //INTRATTENIMENTO O RACCOLTA ORDINI
        if(sem_trywait(&kitchen->shared.sem_orders)==0){
            //c'è un ordine allora lo elaboro
            ordinazioni(kitchen, waiter_arg);
            usleep(1000000/kitchen->shared.game_speed);
        } else {
            // non ci sono ordini, intrattengo
            int prob = rand_r(&random_seed) % 100;
            if (prob > 20) {
                int min_patience = 100;
                int index = -1; //inizializzato a -1 per indicare "nessun cliente trovato"
                
                for (int i = 0; i < kitchen->max_customers; i++) {    
                    pthread_mutex_lock(&kitchen->customers[i].mutex_patience);
                    //ricerca di un cliente in attesa del cibo (ORDER_TAKEN)
                    if (kitchen->customers[i].status == ORDER_TAKEN && kitchen->customers[i].patience_level < min_patience) {
                        min_patience = kitchen->customers[i].patience_level;
                        index = i;
                    }
                    pthread_mutex_unlock(&kitchen->customers[i].mutex_patience);
                }
                
                //cliente trovato = modifica, altrimenti niente
                if (index != -1) {
                    int entertainment = (rand_r(&random_seed) % 21) - 5;
                    
                    pthread_mutex_lock(&kitchen->customers[index].mutex_patience);
                    kitchen->customers[index].patience_level += entertainment;
                    if (kitchen->customers[index].patience_level < 0) {
                        kitchen->customers[index].patience_level = 0; // lo butto fuori
                    }
                    pthread_mutex_unlock(&kitchen->customers[index].mutex_patience);
                    
                    if (entertainment > 0) {
                        printf("Cameriere %d intrattiene cliente %d, livello di pazienza sale di %d\n", 
                               waiter_id, kitchen->customers[index].id, entertainment);
                    } else {
                        int calo = entertainment * -1;  //valori a video sempre positivi
                        printf("Cameriere %d infastidisce cliente %d, livello di pazienza scende di %d\n", 
                               waiter_id, kitchen->customers[index].id, calo);                       
                    }
                }
                
                usleep(1000000 / kitchen->shared.game_speed);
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
    pthread_mutex_unlock(&shared->mutex_counters);

    customer->patience_level = (rand_r(&random_seed) % customer->total_cooking_time) + 1;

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
    while(customer->patience_level > 0 && customer->number_of_dishes_served<ORDER_SIZE) {
        
        //1secondo "reale" diviso per game_speed. (1000000 microsecondi)
        usleep(1000000 / shared->game_speed); 
        
        pthread_mutex_lock(&customer->mutex_patience);
        if (customer->patience_level > 0) {
            customer->patience_level--;
        }
        customer->time_to_serve++;
        pthread_mutex_unlock(&customer->mutex_patience);
    }
 
    //chiusura sicura
    pthread_mutex_lock(&shared->mutex_counters);
    customer->status = CUSTOMER_LEFT;//cliente se ne va
    shared->state.customers_in_restaurant--;
    pthread_mutex_unlock(&shared->mutex_counters);

    if(customer->patience_level <= 0){
        pthread_mutex_lock(&mutex_score);
        score -= customer->total_price*(log2(1 + (customer->time_to_serve / (1 + customer->number_of_dishes_served))));
        pthread_mutex_unlock(&mutex_score);
        pthread_mutex_lock(&shared->mutex_counters);
        shared->state.customers_left_unserved++;
        pthread_mutex_unlock(&shared->mutex_counters);
        printf("Customer thread lefted, customer_id=%d has run out of patience\n SCORE: %d\n", customer->id, score);
    } else if(customer->number_of_dishes_served==ORDER_SIZE){
        pthread_mutex_lock(&mutex_score);
        score += customer->total_price*(1 - ((double)customer->time_to_serve / customer->patience_level));
        pthread_mutex_unlock(&mutex_score);
        printf("Customer thread lefted, customer_id=%d has been completely served\n SCORE: %d\n", customer->id, score);
    }
 
    //posto libero, incremento il semaforo
    sem_post(&shared->state.sem_free_spots);
    pthread_exit(NULL);
}

void assegna_piatto(Kitchen *kitchen, AssignedDish piatto) {
    int cuoco = 0;
    int minimo = MAX_COOK_QUEUE + 1;

    //trovo il cuoco più libero
    for(int i = 0; i < kitchen->num_cooks; i++) {
        pthread_mutex_lock(&kitchen->cook_queues[i].mutex_queue);
        int tmp = kitchen->cook_queues[i].count;
        pthread_mutex_unlock(&kitchen->cook_queues[i].mutex_queue);

        if(tmp < minimo){
            minimo = tmp;
            cuoco = i;
        }
    }

    //aggiunta del piatto nella coda del cuoco scelto
    CookQueue *coda = &kitchen->cook_queues[cuoco];
    
    sem_wait(&coda->sem_empty);
    pthread_mutex_lock(&coda->mutex_queue);
    coda->items[coda->tail] = piatto;
    coda->tail = (coda->tail + 1) % MAX_COOK_QUEUE;
    coda->count++;
    pthread_mutex_unlock(&coda->mutex_queue);
    sem_post(&coda->sem_full);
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

    //NB: DA IMPLEMENTARE L'ALGORITMO (al momento tutti gli ordini di un cliente sono dati allo stesso cuoco)
    //assegnazione dei piatti al cuoco
    for (int d = 0; d < ORDER_SIZE; d++) {    
        cliente->order[d].dish_status = ORDERED;

        AssignedDish piatto = { 
            .dish_ordered = cliente->order[d], 
            .customer_id = cliente->id, 
            .table_slot = idx, 
            .ready = 0,
            .waiter_id = waiter_arg->waiter_id //ogni cameriere firma la comanda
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
            pthread_mutex_lock(&mutex_score);
            score -= pow(2, comanda.dirty_penalty)*log2(1+comanda.cleaning_time_required);
            pthread_mutex_unlock(&mutex_score);
            break;
        }
    }

    pthread_mutex_unlock(&kitchen->shared.mutex_counters);
}

