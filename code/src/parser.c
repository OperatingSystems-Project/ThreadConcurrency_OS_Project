#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "../included/parser.h"
#include "../included/error_codes.h"

//ripulisce srtinga
void pulisci(char *str) {
    int len = strlen(str); //calcolo lunghezza
    while (len > 0 && (isspace((unsigned char)str[len - 1]))) { //stringa non vuota e ultimo carattere è spazio o newline
        str[len - 1] = '\0'; //rimuove spazi finali
        len--; //sposta indietro di uno
    }
}

//legge menu.csv, scarta intestazione e traduce
int traduci_menu(const char *filename, Dish *menu_array, int *menu_size) {
    FILE *file = fopen(filename, "r");
    if (!file) return FILE_NOT_FOUND; //codice 2

    char line[512]; //buffer
    int count = 0;
    int is_header = 1; //flag a 1 per saltare intestazione

    while (fgets(line, sizeof(line), file)) {
        pulisci(line);
        if (strlen(line) == 0) continue; // salta righe vuote

        if (is_header) {
            is_header = 0; // salta header
            continue;
        }

        if (count >= MAX_MENU_SIZE) break;

        Dish *dish = &menu_array[count];
        dish->req_count = 0;

        // 1. Estrai Nome
        char *token = strtok(line, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } [cite: 658]
        strncpy(dish->name, token, MAX_NAME_LEN - 1);

        // 2. Estrai Prezzo
        token = strtok(NULL, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } [cite: 658]
        dish->price = atoi(token);
        if (dish->price <= 0 && strcmp(token, "0") != 0) { fclose(file); return MALFORMED_CSV; } [cite: 658]

        // 3. Estrai Tempo di cottura
        token = strtok(NULL, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } [cite: 658]
        dish->cooking_time = atoi(token);
        if (dish->cooking_time <= 0) { fclose(file); return MALFORMED_CSV; } [cite: 658]

        // 4. Estrai i Requisiti (il resto della riga)
        token = strtok(NULL, ",");
        if (token) {
            char *req_token;
            char *saveptr1;
            // Spezza i requisiti separati da ';' [cite: 539]
            req_token = strtok_r(token, ";", &saveptr1);
            while (req_token && dish->req_count < MAX_REQ_PER_DISH) {
                char *colon = strchr(req_token, ':'); [cite: 540]
                ResourceReq *req = &dish->requirements[dish->req_count];
                
                if (colon) {
                    // C'è una quantità esplicita (es. burner:2) 
                    *colon = '\0';
                    strncpy(req->resource_name, req_token, MAX_NAME_LEN - 1);
                    req->quantity = atoi(colon + 1); [cite: 540]
                    if (req->quantity <= 0) { fclose(file); return MALFORMED_CSV; } [cite: 658]
                } else {
                    // Quantità implicita pari a 1 (es. pan) 
                    strncpy(req->resource_name, req_token, MAX_NAME_LEN - 1);
                    req->quantity = 1; [cite: 540]
                }
                dish->req_count++;
                req_token = strtok_r(NULL, ";", &saveptr1);
            }
        }
        count++;
    }

    *menu_size = count;
    fclose(file);
    return SUCCESS;
}

int parse_resources(const char *filename, KitchenResource *res_array, int *res_size) {
    FILE *file = fopen(filename, "r");
    if (!file) return FILE_NOT_FOUND; [cite: 646]

    char line[256];
    int count = 0;
    int is_header = 1;

    while (fgets(line, sizeof(line), file)) {
        pulisci(line);
        if (strlen(line) == 0) continue;

        if (is_header) {
            is_header = 0; // Salta la riga: resource,quantity,clean_time
            continue;
        }

        if (count >= MAX_RESOURCES_SIZE) break;

        KitchenResource *res = &res_array[count];

        char *token = strtok(line, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } [cite: 658]
        strncpy(res->name, token, MAX_NAME_LEN - 1);

        token = strtok(NULL, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } [cite: 658]
        res->total_quantity = atoi(token);
        res->available_quantity = res->total_quantity;
        if (res->total_quantity <= 0) { fclose(file); return MALFORMED_CSV; } [cite: 658]

        token = strtok(NULL, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } [cite: 658]
        res->clean_time = atoi(token);
        if (res->clean_time < 0) { fclose(file); return MALFORMED_CSV; } [cite: 658]

        count++;
    }

    *res_size = count;
    fclose(file);
    return SUCCESS;
}
