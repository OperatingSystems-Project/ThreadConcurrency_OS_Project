#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "../included/parser.h"
#include "../included/error_codes.h"

//ripulisci spazi e newline
void trim(char *str) {
    int len = strlen(str);
    while (len > 0 && (isspace((unsigned char)str[len - 1]))) {
        str[len - 1] = '\0';
        len--;
    }
}

int parse_menu(const char *filename, Dish *menu_array, int *menu_size) {
    FILE *file = fopen(filename, "r");
    if (!file) return FILE_NOT_FOUND;

    char line[512]; //buffer
    int count = 0;
    int is_header = 1; //flag per saltare intestazione

    while (fgets(line, sizeof(line), file)) {
        trim(line);
        if (strlen(line) == 0) continue; //salta righe vuote

        if (is_header) {
            is_header = 0; //salta intestazione
            continue;
        }

        if (count >= MAX_MENU_SIZE) break; //limite massimo

        Dish *dish = &menu_array[count]; //menu_array= array creato in main
        dish->req_count = 0; //ogni piatto parte da 0, importante!

        //estraggo nome
        char *token = strtok(line, ","); //primo token=da 0 a virgola (nome)
        if (!token) { fclose(file); return MALFORMED_CSV; } //codice 3
        strncpy(dish->name, token, MAX_NAME_LEN - 1);

        //estraggo prezzo
        token = strtok(NULL, ","); //secondo token=da dove ero prima a virgola
        if (!token) { fclose(file); return MALFORMED_CSV; } 
        dish->price = atoi(token); //converte stringa in intero
        if (dish->price <= 0 && strcmp(token, "0") != 0) { fclose(file); return MALFORMED_CSV; } 

        //estraggo cooking time
        token = strtok(NULL, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } 
        dish->cooking_time = atoi(token);
        if (dish->cooking_time <= 0) { fclose(file); return MALFORMED_CSV; }

        // estraggo requisiti, NB valutare possibile fallimento primo token
        token = strtok(NULL, ",");  //genera un token con i requisiti tutti uniti
        if (token) {
            char *req_token;
            char *saveptr1;
            //genera token separando parti divise da ;
            req_token = strtok_r(token, ";", &saveptr1);  //uguale a strtok ma thread-safe
            while (req_token && dish->req_count < MAX_REQ_PER_DISH) {
                char *colon = strchr(req_token, ':'); //cerca carattere :, se ce restituisce puntatore a :
                ResourceReq *req = &dish->requirements[dish->req_count]; //scelgo casella in cui salvare requisito
                                 
                if (colon) { //c'è una quantità, es pan:2
                    *colon = '\0'; //prima era : --> prima parte di stringa fino a \0
                    strncpy(req->resource_name, req_token, MAX_NAME_LEN - 1);
                    req->quantity = atoi(colon + 1); //si sposta ai due punti
                    if (req->quantity <= 0) { fclose(file); return MALFORMED_CSV; } 
                } else { //non c'è una quantità, es pan, (=1)
                    strncpy(req->resource_name, req_token, MAX_NAME_LEN - 1);
                    req->quantity = 1; 
                }
                //prerequisito salvato, prossimo
                dish->req_count++;
                req_token = strtok_r(NULL, ";", &saveptr1); //avanzo e cerco prossimo;
            }
        }
        count++;
    }
    *menu_size = count;
    fclose(file);
    return SUCCESS;
}

//gemello di sopra ma per le risorse cucina
int parse_resources(const char *filename, KitchenResource *res_array, int *res_size) {
    FILE *file = fopen(filename, "r");
    if (!file) return FILE_NOT_FOUND; 

    char line[256];
    int count = 0;
    int is_header = 1;

    while (fgets(line, sizeof(line), file)) {
        trim(line);
        if (strlen(line) == 0) continue;

        if (is_header) {
            is_header = 0;
            continue;
        }

        if (count >= MAX_RESOURCES_SIZE) break;

        KitchenResource *res = &res_array[count];

        char *token = strtok(line, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } 
        strncpy(res->name, token, MAX_NAME_LEN - 1);

        token = strtok(NULL, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } 
        res->total_quantity = atoi(token);
        res->available_quantity = res->total_quantity;
        if (res->total_quantity <= 0) { fclose(file); return MALFORMED_CSV; } 

        token = strtok(NULL, ",");
        if (!token) { fclose(file); return MALFORMED_CSV; } 
        res->clean_time = atoi(token);
        if (res->clean_time < 0) { fclose(file); return MALFORMED_CSV; } 

        count++;
    }

    *res_size = count;
    fclose(file);
    return SUCCESS;
}