#include <stdio.h>
#include <stdlib.h>
#include "../included/restaurant.h"
#include "../included/error_codes.h"
#include "../included/parser.h"

int main() {
    //configurazione variabili d'ambiente
    char *cooks_env = getenv("NUM_COOKS");
    char *waiters_env = getenv("NUM_WAITERS");
    char *max_customers_sim_env = getenv("MAX_CUSTOMERS");
    char *total_customers_env = getenv("TOTAL_CUSTOMERS");
    char *menu_file_env = getenv("MENU_FILE");
    char *resources_file_env = getenv("RESOURCES_FILE");
    char *game_speed_env = getenv("GAME_SPEED");
    char *random_seed_env = getenv("RANDOM_SEED");

    int num_cooks;
    int num_waiters;
    int max_customers;
    int total_customers;
    int game_speed;
    int random_seed;

    if (cooks_env != NULL) {
        num_cooks = atoi(cooks_env);
    } else {
        fprintf(stderr, "ERRORE: variabile NUM_COOKS non impostata!\n");
        return EXIT_FAILURE;
    }


    if (waiters_env != NULL) {
        num_waiters = atoi(waiters_env);
    } else {
        fprintf(stderr, "ERRORE: variabile NUM_WAITERS non impostata!\n");
        return EXIT_FAILURE;
    }

    printf("num_cooks=%d", num_cooks);
    printf("num_waiters=%d", num_waiters);


    // vettori per i dati e i contatori
    Dish menu[MAX_MENU_SIZE];
    int menu_size = 0;

    KitchenResource resources[MAX_RESOURCES_SIZE];
    int resources_size = 0;

   printf("AVVIO SIMULATORE RISTORANTE\n\n");

    // --- AGGIUNGI QUESTO BLOCCO DI DEBUG ---
    printf("[DEBUG C] Cartella di esecuzione attuale:\n");
    system("pwd");
    printf("[DEBUG C] File presenti in questa cartella:\n");
    system("ls -la");
    printf("[DEBUG C] Contenuto della variabile MENU_FILE: %s\n\n", menu_file_env);
    // ----------------------------------------

    const char *target_menu = (menu_file_env != NULL) ? menu_file_env : "menu.csv";
    const char *target_resources = (resources_file_env != NULL) ? resources_file_env : "resources.csv";

    printf("lettura del file %s in corso...\n", target_menu);
    int menu_status = parse_menu(target_menu, menu, &menu_size);

    if (menu_status != SUCCESS) {
        if (menu_status == MALFORMED_CSV) {
            fprintf(stderr, "ERRORE: Il file %s è malformato!\n", target_menu);
        } else {
            fprintf(stderr, "ERRORE: Impossibile aprire %s!\n", target_menu);
        }
        return EXIT_FAILURE;
    }
    printf("Menu caricato con successo. Piatti letti: %d\n\n", menu_size);


    // traduco risorse cucina
    printf("Lettura del file %s in corso...\n", target_resources);
    int res_status = parse_resources(target_resources, resources, &resources_size);

    if (res_status != SUCCESS) {
        if (res_status == MALFORMED_CSV) {
            fprintf(stderr, "ERRORE: Il file %s è malformato!\n", target_resources);
        } else {
            fprintf(stderr, "ERRORE: Impossibile aprire %s!\n", target_resources);
        }
        return EXIT_FAILURE;
    }
    printf("Risorse cucina caricate con successo. Strumenti letti: %d\n\n", resources_size);


    // stampa di verifica
    printf("RIEPILOGO DATI CARICATI\n");
    if (menu_size > 0) {
        printf("Primo piatto in menu: %s | Prezzo: %d€ | Requisiti: %d\n", 
               menu[0].name, menu[0].price, menu[0].req_count);
    }
    
    if (resources_size > 0) {
        printf("Prima risorsa disponibile: %s | Quantità totale: %d\n", 
               resources[0].name, resources[0].total_quantity);
    }

    return EXIT_SUCCESS;
}