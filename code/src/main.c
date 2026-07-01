#include <stdio.h>
#include <stdlib.h>
#include "../included/restaurant.h"
#include "../included/error_codes.h"
#include "../included/parser.h"

int main() {
    // 1. Dichiariamo i vettori per ospitare i dati e i relativi contatori
    Dish menu[MAX_MENU_SIZE];
    int menu_size = 0;

    // Utilizza KitchenResource (coerente con restaurant.h)
    KitchenResource resources[MAX_RESOURCES_SIZE];
    int resources_size = 0;

    printf("=== AVVIO SIMULATORE RISTORANTE (OS PROJECT) ===\n\n");

    // 2. Chiamata al traduttore del MENU
    printf("Lettura del file menu.csv in corso...\n");
    int menu_status = parse_menu("menu.csv", menu, &menu_size);

    if (menu_status != SUCCESS) {
        if (menu_status == MALFORMED_CSV) {
            fprintf(stderr, "ERRORE CRITICO: Il file menu.csv è malformato!\n");
        } else {
            fprintf(stderr, "ERRORE CRITICO: Impossibile aprire menu.csv!\n");
        }
        return EXIT_FAILURE; // Interrompe il programma restituendo 1 al Sistema Operativo
    }
    printf("-> Menu caricato con successo. Piatti letti: %d\n\n", menu_size);


    // 3. Chiamata al traduttore delle RISORSE
    printf("Lettura del file resources.csv in corso...\n");
    int res_status = parse_resources("resources.csv", resources, &resources_size);

    if (res_status != SUCCESS) {
        if (res_status == MALFORMED_CSV) {
            fprintf(stderr, "ERRORE CRITICO: Il file resources.csv è malformato!\n");
        } else {
            fprintf(stderr, "ERRORE CRITICO: Impossibile aprire resources.csv!\n");
        }
        return EXIT_FAILURE;
    }
    printf("-> Risorse cucina caricate con successo. Strumenti letti: %d\n\n", resources_size);


    // 4. STAMPA DI VERIFICA (Per controllare i dati in RAM)
    printf("=== RIEPILOGO DATI CARICATI ===\n");
    if (menu_size > 0) {
        printf("Primo piatto in menu: %s | Prezzo: %d€ | Requisiti: %d\n", 
               menu[0].name, menu[0].price, menu[0].req_count);
    }
    
    if (resources_size > 0) {
        // Usa .name coerentemente con KitchenResource
        printf("Prima risorsa disponibile: %s | Quantità totale: %d\n", 
               resources[0].name, resources[0].total_quantity);
    }
    printf("================================\n\n");

    printf("Pronto per la gestione dei Thread (Cuochi e Clienti)...\n");

    return EXIT_SUCCESS; // Restituisce 0 (Tutto OK)
}