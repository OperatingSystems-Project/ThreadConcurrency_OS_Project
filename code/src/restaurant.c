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
        k->customers[i].dishes_served = 0;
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

        sem_wait(&coda->sem_full);

        pthread_mutex_lock(&kitchen->shared.mutex_counters);
        int closed = kitchen->shared.state.is_closed;
        pthread_mutex_unlock(&kitchen->shared.mutex_counters);

        pthread_mutex_lock(&coda->mutex_queue);
        int elementi = coda->count; //controllo quanti elementi ho nella coda

        if(closed && elementi == 0){
            pthread_mutex_unlock(&coda->mutex_queue);
            printf("Il cuoco %d ha finito il turno e va a casa.\n", cook_id);
            break;
        }
        
        AssignedDish comanda= coda->items[coda->head];
        coda->head = (coda->head +1) % MAX_COOK_QUEUE;
        coda->count--;
        pthread_mutex_unlock(&coda->mutex_queue);

        sem_post(&coda->sem_empty); //avviso che si è liberato uno spazio

        //GESTIONE CESTIONE COMANDE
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
        } else {
            comanda.ready=1;
            printf("cuoco %d ha finito %s per cliente %d...\n", cook_id, comanda.dish_ordered.name, comanda.customer_id);
            for(int j=0; j<assigned_resources_count; j++){
                pthread_mutex_lock(&assigned_resources[j]->mutex_res);
                assigned_resources[j]->consecutive_dirty_uses++;
                assigned_resources[j]->status = RES_FREE;
                pthread_mutex_unlock(&assigned_resources[j]->mutex_res);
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

        //Controllo stato dei piatti in lavorazione
        for (int i = 0; i < waiter_arg->orders_in_queue; i++) {
            //inizializzazione variabili per controllo situazioni
            pthread_mutex_lock(&kitchen->shared.mutex_dish); 
            int stato = waiter_arg->assigned_dish[i].ready;
            int id_tavolo = waiter_arg->assigned_dish[i].table_slot;
            int id_cliente_comanda = waiter_arg->assigned_dish[i].customer_id;
            pthread_mutex_unlock(&kitchen->shared.mutex_dish);

            //controllo se il cliente se n'è andato, evitare deadlock
            pthread_mutex_lock(&kitchen->shared.mutex_counters);
            int cliente_andato = 0;
            if (kitchen->customers[id_tavolo].status == CUSTOMER_LEFT || 
                kitchen->customers[id_tavolo].id != id_cliente_comanda) {
                cliente_andato = 1;
            }
            pthread_mutex_unlock(&kitchen->shared.mutex_counters);
            if (cliente_andato) {
            //il piatto va cancellato (o i piatti se più di uno per quel cliente)
            for (int j = i; j < waiter_arg->orders_in_queue - 1; j++) {
                waiter_arg->assigned_dish[j] = waiter_arg->assigned_dish[j + 1];
            }
            waiter_arg->orders_in_queue--;
            i--; //controllo tutte le posizioni (ho rimosso un elemento, non incremento)
            continue;
            }

            if (stato == 1) {
                //piatto pronto, segnalo e aumento il contatore
                printf("Cameriere %d serve il piatto al cliente %d\n", waiter_id, waiter_arg->assigned_dish[i].customer_id);
                pthread_mutex_lock(&kitchen->shared.mutex_counters);
                int id_tavolo = waiter_arg->assigned_dish[i].table_slot;
                kitchen->customers[id_tavolo].dishes_served++;
                pthread_mutex_unlock(&kitchen->shared.mutex_counters);

                //modifico l'array del cameriere (responsabile dell'ordine)
                for (int j = i; j < waiter_arg->orders_in_queue - 1; j++) {
                    waiter_arg->assigned_dish[j] = waiter_arg->assigned_dish[j + 1];
                }
                waiter_arg->orders_in_queue--; //aggiorno la dimensione
                
                i--; //per non saltare il controllo degli altri piatti dopo lo shift
            } 
            else if (stato == -1) {
                //IL CUOCO HA FALLITO:
                printf("Cameriere %d riassegna il piatto fallito del cliente %d\n", waiter_id, waiter_arg->assigned_dish[i].customer_id);
                waiter_arg->assigned_dish[i].ready = 0; //stato ready torna a 0
                
                //riassegnazione del piatto (NB da modificare come logica in base a ciò che decidiamo) --> al momento come già fatto nella funzione ordinazioni
                assegna_piatto(kitchen, waiter_arg->assigned_dish[i]);
            }
        }
        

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

    //ASSEGNO
    for (int d = 0; d < ORDER_SIZE; d++) {    
        AssignedDish piatto = { .dish_ordered = cliente->order[d], .customer_id = cliente->id, .table_slot=idx, .ready = 0 };

        // 1. Lo salvo nell'array del cameriere
        waiter_arg->assigned_dish[waiter_arg->orders_in_queue] = piatto;

        // 2. Chiamo la nuova funzione passandole IL PUNTATORE al piatto appena salvato
        assegna_piatto(kitchen, waiter_arg->assigned_dish[waiter_arg->orders_in_queue]);

        waiter_arg->orders_in_queue++;
    }
    return 1;
}
