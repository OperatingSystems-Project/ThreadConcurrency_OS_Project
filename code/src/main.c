#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include "../included/restaurant.h"
#include "../included/error_codes.h"
#include "../included/parser.h"

//definizione ed inizializzazione delle variabili globali
int score = 0;
pthread_mutex_t mutex_score;

Kitchen *global_kitchen = NULL;

void *signal_handler_thread(void *arg) {
    sigset_t *set = (sigset_t *)arg;
    int sig;

    //attesa del segnale SIGUSR1
    while (1) {
        //sigwait sospende l'esecuzione di questo thread finché non arriva uno dei segnali specificati nel set
        int err = sigwait(set, &sig);
        if (err != 0) {
            fprintf(stderr, "Errore in sigwait: %d\n", err);
            continue;
        }

        if (sig == SIGUSR1 && global_kitchen != NULL) {
            //uso dei mutex per acquisire e leggere le variabili
            pthread_mutex_lock(&mutex_score);
            int current_score = score;
            pthread_mutex_unlock(&mutex_score);

            pthread_mutex_lock(&global_kitchen->shared.mutex_counters);
            int in_restaurant = global_kitchen->shared.state.customers_in_restaurant;   //customer attualmente nel ristorante (default < 10)
            int unserved = global_kitchen->shared.state.customers_left_unserved;    //customer andati via senza essere serviti (completamente)
            int spawned = global_kitchen->shared.state.customers_spawned;   //customer "spawnati" finora
            int total = global_kitchen->shared.state.customers_total;   //customer totali (default 30)
            pthread_mutex_unlock(&global_kitchen->shared.mutex_counters);

            printf("=====   RESTAURANT STATUS   =====\n");
            printf("=====   CURRENT SCORE: %d   =====\n", current_score);
            printf("=====   NUMBER OF CURRENT CUSTOMER: %d | NUMBER OF CUSTOMER UNSERVED: %d   =====\n", in_restaurant, unserved);
            printf("=====   CUSTOMER SPAWNED: %d | TOTAL CUSTOMER: %d    =====\n", spawned, total);
            //code dei cuochi
            for(int i = 0; i < global_kitchen->num_cooks; i++) {
                pthread_mutex_lock(&global_kitchen->cook_queues[i].mutex_queue);
                int q_count = global_kitchen->cook_queues[i].count;
                pthread_mutex_unlock(&global_kitchen->cook_queues[i].mutex_queue);
                printf("=====   LENGTH OF COOK N.%d'S QUEUE: %d   =====\n", (i+1), q_count);
            }
            //conteggio risorse disponibili
            for(int i = 0; i < global_kitchen->resources_size; i++) {
                int available = 0;
                for(int j = 0; j < global_kitchen->resources[i].total_quantity; j++) {
                    pthread_mutex_lock(&global_kitchen->resources[i].units[j].mutex_res);
                    if(global_kitchen->resources[i].units[j].status == RES_FREE){
                        available++;
                    }
                    pthread_mutex_unlock(&global_kitchen->resources[i].units[j].mutex_res);
                }
                printf("=====   CURRENT %s AVAILABLE: %d    =====\n", global_kitchen->resources[i].name, available);
            }
        }
    }
    return NULL;
}

int main() {
    sigset_t set;   //definisce le direttive per la ricezione dei segnali, quale segnale (o quali) si attende
    sigemptyset(&set);
    sigaddset(&set, SIGUSR1);

    //SIGUSR1 non sarà visto né dal main thread né dagli altri thread creati in seguito. Maschera che impedisce la loro interruzione tramite SIGUSR1
    int s = pthread_sigmask(SIG_BLOCK, &set, NULL);
    if (s != 0) {
        fprintf(stderr, "Errore in pthread_sigmask\n");
        exit(EXIT_FAILURE);
    }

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
    int num_cooks, num_waiters, max_customers, total_customers;
    double game_speed;
    unsigned int random_seed;
    //NB: doppio controllo oltre a getenv
    converti_env(&num_cooks, cooks_env);
    converti_env(&num_waiters, waiters_env);
    converti_env(&max_customers, max_customers_sim_env);
    converti_env(&total_customers, total_customers_env);
    converti_seed(&random_seed, random_seed_env);
    converti_speed(&game_speed, game_speed_env);
    
    printf("num_cooks=%d\n", num_cooks);
    printf("num_waiters=%d\n", num_waiters);
    printf("max_customers=%d\n", max_customers);
    printf("total_customers=%d\n", total_customers);
    printf("game_speed=%f\n", game_speed);
    printf("random_seed=%u\n", random_seed);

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
            printf("Primo piatto in menu: %s | Prezzo: %d€ | Requisiti: %d\n",
            menu.menu[0].name, menu.menu[0].price, menu.menu[0].req_count);
        }

        if (resources_size > 0) {
            printf("Prima risorsa disponibile: %s | Tempo pulizia: %d\n",
            resources[0].name, resources[0].clean_time);
        }
    }

    printf("\nInizio simulazione...\n\n");
    //inizializzazione cucina
    Kitchen kitchen;
    global_kitchen = &kitchen;
    init_kitchen(&kitchen, &menu, resources, resources_size, num_cooks, max_customers, total_customers, game_speed, num_waiters);

    //thread dedicato in attesa (sigwait) del segnale.
    pthread_t sig_thread;
    s = pthread_create(&sig_thread, NULL, signal_handler_thread, (void *)&set);
    if (s != 0) {
        fprintf(stderr, "Errore nella creazione del signal thread\n");
        exit(EXIT_FAILURE);
    }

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
    
    //inizializzazioni variabili di stampa periodica
    time_t last_print_time = time(NULL);
    int print_interval = 3;

    while(kitchen.shared.state.customers_spawned < kitchen.shared.state.customers_total) { //finché non ho generato tutti i clienti previsti
        usleep((rand_r(&random_seed) % 1000000) / kitchen.shared.game_speed); //attesa random prima di generare un nuovo cliente

        //controllo non bloccante, può stampare periodicamente anche se il ristorante è pieno
        while (sem_trywait(&kitchen.shared.state.sem_free_spots) != 0) { 
            // Continuiamo a stampare anche mentre aspettiamo che si liberi un posto
            time_t current_time = time(NULL);
            if (current_time - last_print_time >= print_interval) {
                periodic_print_status(&kitchen);
                last_print_time = current_time;
            }
            usleep(BACKOFF_TIME / 10); // 100ms di attesa passiva per non bruciare la CPU
        }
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
        //stampa periodica
        time_t current_time = time(NULL);
        if (current_time - last_print_time >= print_interval) {
            periodic_print_status(&kitchen);
            last_print_time = current_time;
        }

        usleep(BACKOFF_TIME / kitchen.shared.game_speed);
        //operazione di controllo sempre thread safe
        pthread_mutex_lock(&kitchen.shared.mutex_counters);
        active_customers = kitchen.shared.state.customers_in_restaurant;
        pthread_mutex_unlock(&kitchen.shared.mutex_counters);
    }
    
    printf("Il ristorante è vuoto. Chiusura in corso...\n");
    pthread_mutex_lock(&mutex_score);
    int final_score = score;
    pthread_mutex_unlock(&mutex_score);

    printf("Punteggio finale ottenuto: %d\n", final_score);
    
    pthread_mutex_lock(&kitchen.shared.mutex_counters);
    kitchen.shared.state.is_closed = 1; //segnalazione per i cuochi
    pthread_mutex_unlock(&kitchen.shared.mutex_counters);

    //risveglio dei cuochi
    for (int i = 0; i < num_cooks; i++) {
        sem_post(&kitchen.cook_queues[i].sem_full);
    }

    //attesa terminazione thread cuochi
    for (int i = 0; i < num_cooks; i++) {
        if (pthread_join(cook_threads[i], NULL) != 0) { //controllo sulla riuscita della terminazione del thread
            fprintf(stderr, "Errore nella terminazione del thread cuoco %d\n", i);
            exit(EXIT_FAILURE);
        }
    }
 
    pthread_mutex_lock(&kitchen.shared.mutex_counters);
    kitchen.shared.state.is_closed = 2; //segnalazione per i camerieri
    pthread_mutex_unlock(&kitchen.shared.mutex_counters);
    
    //segnalazione ai camerieri nel caso di notifiche restanti o wait sospesi
    for (int i = 0; i < num_waiters; i++) {
        sem_post(&kitchen.shared.sem_orders);
        sem_post(&kitchen.waiter_mailboxes[i].sem_notify);  
    }

    //attesa terminazione thread camerieri
    for (int i = 0; i < num_waiters; i++) {
        if (pthread_join(waiter_threads[i], NULL) != 0) { //controllo sulla riuscita della terminazione del thread
            fprintf(stderr, "Errore nella terminazione del thread cameriere %d\n", i);
            exit(EXIT_FAILURE);
        }
    }

    // Terminazione e attesa sicura del thread dei segnali
    pthread_cancel(sig_thread);
    pthread_join(sig_thread, NULL);

    //liberazione memoria allocata dinamicamente
    free(cook_args);
    free(waiter_args);
    free(customer_args);
    //distruzione mutex + liberazione memoria allocata dinamicamente nella variabile (struct) kitchen
    cleanup_kitchen(&kitchen);
    pthread_mutex_destroy(&mutex_score);
    return EXIT_SUCCESS;
}