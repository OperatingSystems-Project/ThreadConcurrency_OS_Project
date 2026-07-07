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

    // percorso effettivo dei file: uso SEMPRE questi puntatori, mai buffer non inizializzati
    const char *menu_path = (menu_file_env != NULL) ? menu_file_env : "menu.csv";
    const char *resources_path = (resources_file_env != NULL) ? resources_file_env : "resources.csv";

    // vettori per i dati e i contatori
    Dish menu[MAX_MENU_SIZE];
    int menu_size = 0;

    Resource resources[MAX_RESOURCES_SIZE];
    int resources_size = 0;

    printf("AVVIO SIMULATORE RISTORANTE\n\n");

    printf("Lettura del file %s in corso...\n", menu_path);
    int menu_status = parse_menu(menu_path, menu, &menu_size);

    if (menu_status != SUCCESS) {
        if (menu_status == MALFORMED_CSV) {
            fprintf(stderr, "ERRORE: Il file %s è malformato!\n", menu_path);
        } else {
            fprintf(stderr, "ERRORE: Impossibile aprire %s!\n", menu_path);
        }
        return EXIT_FAILURE;
    }
    printf("Menu caricato con successo. Piatti letti: %d\n\n", menu_size);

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
    if (menu_size > 0) {
        int req_count = 0;
        while (req_count < MAX_REQ_PER_DISH && menu[0].resources[req_count].name[0] != '\0') {
            req_count++;
        }
        printf("Primo piatto in menu: %s | Prezzo: %d€ | Requisiti: %d\n",
               menu[0].name, menu[0].price, req_count);
    }

    if (resources_size > 0) {
        printf("Prima risorsa disponibile: %s | Tempo pulizia: %d\n",
               resources[0].name, resources[0].clean_time);
    }

    return EXIT_SUCCESS;
}
