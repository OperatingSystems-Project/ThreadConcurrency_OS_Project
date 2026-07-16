#define _GNU_SOURCE //NB: DA RIMUOVERE PRIMA DI CONSEGNARE!!!

#include <stdio.h>
#include <stdlib.h>
#include "../included/restaurant.h"
#include "../included/error_codes.h"
#include "../included/parser.h"

//definizione ed inizializzazione delle variabili globali
int score = 0;
pthread_mutex_t mutex_score;

Kitchen *global_kitchen = NULL;

void handler(int signum){
    if(signum == SIGUSR1 && global_kitchen != NULL){
        printf("=====   CURRENT SCORE: %d   =====\n", score);
        printf("=====   NUMBER OF CURRENT CUSTOMER: %d | NUMBER OF CUSTOMER UNSERVED: %d   =====\n", global_kitchen->shared.state.customers_in_restaurant, global_kitchen->shared.state.customers_left_unserved);
        printf("=====   CUSTOMER SPAWNED: %d ===== | TOTAL CUSTOMER: %d    =====\n", global_kitchen->shared.state.customers_spawned, global_kitchen->shared.state.customers_total);
        for(int i=0; i<global_kitchen->num_cooks; i++){
            printf("=====   LENGTH OF COOK N.%d'S QUEUE: %d   =====\n", (i+1), global_kitchen->cook_queues[i].count);
        }
        for(int i=0; i<global_kitchen->resources_size; i++){
            int available = 0;
            for(int j=0; j<global_kitchen->resources[i].total_quantity; j++){
                if(global_kitchen->resources[i].units[j].status==RES_FREE){
                    available++;
                }
            }
            printf("=====   CURRENT %s AVAILABLE: %d    =====\n", global_kitchen->resources[i].name, available);
        }
    }
}

int main() {
    struct sigaction act;
    act.sa_handler = handler;
    sigemptyset(&act.sa_mask);
    act.sa_flags = 0;
    sigaction(SIGUSR1, &act, NULL);

    pthread_mutex_init(&mutex_score, NULL);

    //configurazione variabili d'ambiente
    char *cooks_env = getenv("NUM_COOKS");
    char *waiters_env = getenv("NUM_WAITERS");
    char *max_customers_sim_env = getenv("MAX_CUSTOMERS");
    char *total_customers_env = getenv("TOTAL_CUSTOMERS");
    char *menu_file_env = getenv("MENU_FILE");
    char *resources_file_env = getenv("RESOURCES_FILE");
    char *game_speed_env = getenv("GAME_SPEED");
    char *random_seed_env = getenv("RANDOM_SEED");

    //inizializzazione variabili di configurazione, conversione da stringa a intero tramite atoi
    int num_cooks, num_waiters, max_customers, total_customers, game_speed;
    unsigned int random_seed;
    //NB: doppio controllo oltre a getenv
    converti_env(&num_cooks, cooks_env);
    converti_env(&num_waiters, waiters_env);
    converti_env(&max_customers, max_customers_sim_env);
    converti_env(&total_customers, total_customers_env);
    converti_env(&game_speed, game_speed_env);
    converti_env(&random_seed, random_seed_env);
    
    printf("num_cooks=%d\n", num_cooks);
    printf("num_waiters=%d\n", num_waiters);
    printf("max_customers=%d\n", max_customers);
    printf("total_customers=%d\n", total_customers);
    printf("game_speed=%d\n", game_speed);
    printf("random_seed=%d\n", random_seed);

    //registro PID (per status.h)
    FILE *pid_file = fopen("/tmp/restaurant.pid", "w");
    if (pid_file == NULL) {
        fprintf(stderr, "ERRORE: impossibile scrivere /tmp/restaurant.pid!\n");
        return EXIT_FAILURE;
    }
    fprintf(pid_file, "%d\n", getpid());
    printf("pid file: %d\n", getpid());
    fclose(pid_file);

    // percorso effettivo dei file: uso SEMPRE questi puntatori, mai buffer non inizializzati
    const char *menu_path = (menu_file_env != NULL) ? menu_file_env : "menu.csv";
    const char *resources_path = (resources_file_env != NULL) ? resources_file_env : "resources.csv";

    // vettori per i dati e i contatori
    Menu menu;
    menu.menu_size = 0;

    ResourceGroup resources[MAX_RESOURCE_GROUPS];
    int resources_size = 0;

    printf("AVVIO SIMULATORE RISTORANTE\n\n");

    printf("Lettura del file %s in corso...\n", menu_path);
    int menu_status = parse_menu(menu_path, menu.menu, &menu.menu_size);

    if (menu_status != SUCCESS) {
        if (menu_status == MALFORMED_CSV) {
            fprintf(stderr, "ERRORE: Il file %s è malformato!\n", menu_path);
        } else {
            fprintf(stderr, "ERRORE: Impossibile aprire %s!\n", menu_path);
        }
        return EXIT_FAILURE;
    }
    printf("Menu caricato con successo. Piatti letti: %d\n\n", menu.menu_size);
    
    // traduco risorse cucina
    printf("Lettura del file %s in corso...\n", resources_path);
    int res_status = parse_resources(resources_path, resources, &resources_size);

    if (res_status != SUCCESS) {
        if (res_status == MALFORMED_CSV) {
            fprintf(stderr, "ERRORE: Il file %s è malformato (o supera la capacità massima)!\n", resources_path);
        } else {
            fprintf(stderr, "ERRORE: Impossibile aprire %s!\n", resources_path);
        }
        return EXIT_FAILURE;
    }
    printf("Risorse cucina caricate con successo. Unità totali lette: %d\n\n", resources_size);

    // stampa di verifica
    printf("RIEPILOGO DATI CARICATI\n");
    if (PRINT_ALL == 1) {
        printf("Menu:\n");
        for (int i = 0; i < menu.menu_size; i++) {
            printf("Piatto %d: %s | Prezzo: %d€ | Tempo cottura: %d | Requisiti: %d\n",
                   i + 1, menu.menu[i].name, menu.menu[i].price, menu.menu[i].cooking_time, menu.menu[i].req_count);
        }
        printf("\nRisorse cucina:\n");
        for (int i = 0; i < resources_size; i++) {
            printf("Risorsa %d: %s | Tempo pulizia: %d | Quantità totale: %d\n",
                   i + 1, resources[i].name, resources[i].clean_time, resources[i].total_quantity);
        }
    } else{
        if (menu.menu_size > 0) {
            int req_count = 0;
            printf("Primo piatto in menu: %s | Prezzo: %d€ | Requisiti: %d\n",
            menu.menu[0].name, menu.menu[0].price, menu.menu[0].req_count);
        }

        if (resources_size > 0) {
            printf("Prima risorsa disponibile: %s | Tempo pulizia: %d\n",
            resources[0].name, resources[0].clean_time);
        }
    }


    printf("\nInizio simulazione...\n\n");
    usleep(5000000);
    //inizializzazione cucina
    Kitchen kitchen;
    global_kitchen = &kitchen;
    init_kitchen(&kitchen, &menu, resources, resources_size, num_cooks, max_customers, total_customers, game_speed, num_waiters);

    //inizializzazione thread cuochi
    pthread_t cook_threads[num_cooks];  //tanti thread quanti sono i cuochi
    CookArgs *cook_args = malloc(num_cooks * sizeof(CookArgs)); //allocazione dinamica per gli argomenti dei thread cuochi (array di struct CookArgs, uno per ogni thread)
    if (cook_args == NULL) {    //controllo sull'effettiva riuscita della malloc
        printf("Errore malloc cook_args");
        exit(EXIT_FAILURE);
    }
    //creazione dei thread cuochi
    for (int i = 0; i < num_cooks; i++) {   //inizializzazione degli argomenti per tutti i thread cuoco
        cook_args[i].kitchen = &kitchen;  
        cook_args[i].cook_id = i;   //inizializzo l'ID del cuoco per ogni thread (al momento solo nell'argomento, poi nei thread)
    
        if (pthread_create(&cook_threads[i], NULL, cook_t, &cook_args[i]) != 0) {   //controllo sulla riuscita della creazione del thread
            fprintf(stderr, "Errore nella creazione del thread cuoco %d\n", i);
            exit(EXIT_FAILURE);
        }
    }

  //inizializzazione thread camerieri
    pthread_t waiter_threads[num_waiters];  //tanti thread quanti sono i camerieri
    WaiterArgs *waiter_args = malloc(num_waiters * sizeof(WaiterArgs)); //allocazione dinamica per gli argomenti dei thread camerieri (array di struct
    if (waiter_args == NULL){
        printf("Errore malloc waiter_args");
        exit(EXIT_FAILURE);
    }
    //creazione dei thread camerieri
    for (int i = 0; i < num_waiters; i++) {
        waiter_args[i].kitchen = &kitchen;
        waiter_args[i].random_seed = random_seed + num_cooks + i;
        waiter_args[i].waiter_id = i;   //inizializzo l'ID del cameriere per ogni thread (al momento solo nell'argomento, poi nei thread)

        if (pthread_create(&waiter_threads[i], NULL, waiter_t, &waiter_args[i]) != 0){
            fprintf(stderr, "Errore nella creazione del thread cameriere %d\n", i);
            exit(EXIT_FAILURE);
        }
    }

    //inizializzazione thread clienti
    pthread_t customer_threads[max_customers];  //tanti thread quanti sono i clienti
    CustomerArgs *customer_args = malloc(max_customers * sizeof(CustomerArgs)); //allocazione dinamica per gli argomenti dei thread clienti (array di struct CustomerArgs, uno per ogni thread)
    if (customer_args == NULL) {    //controllo sull'effettiva riuscita della malloc
        printf("Errore malloc customer_args");
        exit(EXIT_FAILURE);
    }

    while(kitchen.shared.state.customers_spawned < kitchen.shared.state.customers_total) { //finché non ho generato tutti i clienti previsti
        
        usleep((rand_r(&random_seed) % 1000000) / kitchen.shared.game_speed); //attesa random prima di generare un nuovo cliente
        sem_wait(&kitchen.shared.state.sem_free_spots); //aspetto che ci sia un posto libero nel ristorante (semaforo)
        //creazione cliente, un posto viene occupato, operazione thread safe
        pthread_mutex_lock(&kitchen.shared.mutex_counters);

        int free_slot = -1;
        for (int i = 0; i < kitchen.max_customers; i++) {
            if (kitchen.customers[i].status == NOT_PRESENT || kitchen.customers[i].status == CUSTOMER_LEFT) {
                free_slot = i;
                break;
            }
        }

        kitchen.customers[free_slot].status = CUSTOMER_SEATED; //il cliente è appena entrato, quindi è in attesa
        kitchen.customers[free_slot].id = kitchen.shared.state.customers_spawned; //assegno l'ID del cliente in base al numero di clienti generati finora

        customer_args[free_slot].shared = &kitchen.shared; // il cliente vede SOLO la parte condivisa, non l'intera Kitchen
        customer_args[free_slot].customer = &kitchen.customers[free_slot];
        customer_args[free_slot].random_seed = random_seed + kitchen.customers[free_slot].id;
        pthread_mutex_unlock(&kitchen.shared.mutex_counters);

        pthread_create(&customer_threads[free_slot], NULL, customer_t, &customer_args[free_slot]); //creo il thread cliente e passo l'argomento corrispondente
        pthread_detach(customer_threads[free_slot]);//evita che il thread rimanga in memoria dopo la terminazione (non possiamo fare join, non sappiamo quanti clienti ci saranno finché non sono stati tutti generati)

        //aggiornamento contatori, operazione thread safe
        pthread_mutex_lock(&kitchen.shared.mutex_counters);
        kitchen.shared.state.customers_spawned++;
        kitchen.shared.state.customers_in_restaurant++;
        pthread_mutex_unlock(&kitchen.shared.mutex_counters);
    }


    //main thread aspetta che tutti i clienti escano dal ristorante
    int active_customers = 1;
    while (active_customers > 0) {
        usleep(1000000/kitchen.shared.game_speed);
        //operazione di controllo sempre thread safe
        pthread_mutex_lock(&kitchen.shared.mutex_counters);
        active_customers = kitchen.shared.state.customers_in_restaurant;
        pthread_mutex_unlock(&kitchen.shared.mutex_counters);
    }
    printf("Il ristorante è vuoto. Chiusura in corso...\n");
    printf("Punteggio finale ottenuto: %d\n", score);
 
    pthread_mutex_lock(&kitchen.shared.mutex_counters);
    kitchen.shared.state.is_closed = 1;
    pthread_mutex_unlock(&kitchen.shared.mutex_counters);
 
    for (int i = 0; i < num_cooks; i++) {
        sem_post(&kitchen.cook_queues[i].sem_full);
    }

    for (int i = 0; i < num_waiters; i++) {
        sem_post(&kitchen.shared.sem_orders);
    }
    
    //attesa terminazione thread cuochi
    for (int i = 0; i < num_cooks; i++) {
        if (pthread_join(cook_threads[i], NULL) != 0) { //controllo sulla riuscita della terminazione del thread
            fprintf(stderr, "Errore nella terminazione del thread cuoco %d\n", i);
            exit(EXIT_FAILURE);
        }
    }

    //attesa terminazione thread camerieri
    for (int i = 0; i < num_waiters; i++) {
        if (pthread_join(waiter_threads[i], NULL) != 0) { //controllo sulla riuscita della terminazione del thread
            fprintf(stderr, "Errore nella terminazione del thread cameriere %d\n", i);
            exit(EXIT_FAILURE);
        }
    }


    //liberazione memoria allocata dinamicamente
    free(cook_args);
    free(waiter_args);
    free(customer_args);
    return EXIT_SUCCESS;
}