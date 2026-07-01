#include <stdio.h>
#include <stdlib.h>
#include "../included/restaurant.h"
#include "../included/error_codes.h"
#include "../included/parser.h"

int main() {
    // vettori per i dati e i contatori
    Dish menu[MAX_MENU_SIZE];
    int menu_size = 0;

    KitchenResource resources[MAX_RESOURCES_SIZE];
    int resources_size = 0;

    printf("AVVIO SIMULATORE RISTORANTE\n\n");

    // traduco menu
    printf("lettura del file menu.csv in corso...\n");
    int menu_status = parse_menu("menu.csv", menu, &menu_size);

    if (menu_status != SUCCESS) {
        if (menu_status == MALFORMED_CSV) {
            fprintf(stderr, "ERRORE: Il file menu.csv è malformato!\n");
        } else {
            fprintf(stderr, "ERRORE: Impossibile aprire menu.csv!\n");
        }
        return EXIT_FAILURE;
    }
    printf("Menu caricato con successo. Piatti letti: %d\n\n", menu_size);


    // traduco risorse cucina
    printf("Lettura del file resources.csv in corso...\n");
    int res_status = parse_resources("resources.csv", resources, &resources_size);

    if (res_status != SUCCESS) {
        if (res_status == MALFORMED_CSV) {
            fprintf(stderr, "ERRORE: Il file resources.csv è malformato!\n");
        } else {
            fprintf(stderr, "ERRORE: Impossibile aprire resources.csv!\n");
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
        // Usa .name coerentemente con KitchenResource
        printf("Prima risorsa disponibile: %s | Quantità totale: %d\n", 
               resources[0].name, resources[0].total_quantity);
    }

    return EXIT_SUCCESS;
}