#define _POSIX_C_SOURCE 200809L //attiva funzioni standard posix (strtok_r...)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <pthread.h>
#include "../included/parser.h"
#include "../included/error_codes.h"

//ripulisci spazi e newline
void trim(char *str) {
    if (!str) return;
    
    //rimuove pazi a fine stringa
    int len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) {
        str[--len] = '\0';
    }
    
    //rimuove spazi a inizio stringa
    char *start = str;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }
    
    if (start != str) {
        memmove(str, start, strlen(start) + 1);     //se ci sono spazi vuoti all inizio, sposta il contenuto all inizio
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

        if (count >= MAX_MENU_SIZE) {
            fclose(file);
            return MALFORMED_CSV;
        }    //limite massimo

        Dish *dish = &menu_array[count]; //menu_array = array creato in main
        memset(dish, 0, sizeof(Dish));   //azzera tutto, incluse le entry di resources[]
        char *saveptr;  //necessario per strok_r
        //estraggo nome
        char *token = strtok_r(line, ",", &saveptr); //primo token = da 0 a virgola (nome)
        if (!token) { fclose(file); return MALFORMED_CSV; } //codice 3
        strncpy(dish->name, token, MAX_NAME_LEN - 1);
        dish->name[MAX_NAME_LEN-1]= '\0';

        //estraggo prezzo
        token = strtok_r(NULL, ",", &saveptr); //secondo token = da dove ero prima a virgola
        if (!token) { fclose(file); return MALFORMED_CSV; }
        dish->price = atoi(token); //converte stringa in intero
        if (dish->price <= 0) { fclose(file); return MALFORMED_CSV; }

        //estraggo cooking time
        token = strtok_r(NULL, ",", &saveptr);
        if (!token) { fclose(file); return MALFORMED_CSV; }
        dish->cooking_time = atoi(token);
        if (dish->cooking_time <= 0) { fclose(file); return MALFORMED_CSV; }
        

        //estraggo requisiti (nome[:quantità] separati da ;) li accumulo prima in un buffer temporaneo (non ancora ordinato), poi li
        //ordino alfabeticamente e infine li copio in dish->required_resources. req_count tiene traccia di quante entry sono state effettivamente scritte
        //(sostituisce il vecchio sentinel name[0]=='\0', non più applicabile perché required_resources è ora un array di char[], non di struct con campo name)
        token = strtok_r(NULL, ",", &saveptr);  //genera un token con i requisiti tutti uniti
        if (token) {
            char temp_reqs[MAX_REQ_PER_DISH][MAX_NAME_LEN];
            int req_idx = 0; //prossimo slot libero nel buffer temporaneo
            char *req_token;
            char *saveptr1;

            req_token = strtok_r(token, ";", &saveptr1); //genera token separando parti divise da ;
            while (req_token && req_idx < MAX_REQ_PER_DISH) {
                char *colon = strchr(req_token, ':');           //strchr inserisce puntatore a posizione in cui si trova ":"
                int quantity = 1;
                char resource_name[MAX_NAME_LEN];

                if (colon) { //c'è una quantità, es burner:2
                    *colon = '\0'; //prima era: prima parte di stringa fino a \0
                    strncpy(resource_name, req_token, MAX_NAME_LEN - 1);
                    resource_name[MAX_NAME_LEN - 1] = '\0';
                    quantity = atoi(colon + 1); //si sposta ai due punti
                    if (quantity <= 0) { fclose(file); return MALFORMED_CSV; }
                } else { //non c'è una quantità, es pan, (=1)
                    strncpy(resource_name, req_token, MAX_NAME_LEN - 1);
                    resource_name[MAX_NAME_LEN - 1] = '\0';
                }

                if (req_idx + quantity > MAX_REQ_PER_DISH) {
                    fclose(file);
                    return MALFORMED_CSV;
                }

                //la quantità richiesta si traduce in altrettante entry ripetute nel buffer temporaneo (es. burner:2 -> "burner" due volte)
                for (int q = 0; q < quantity; q++) {
                    strncpy(temp_reqs[req_idx], resource_name, MAX_NAME_LEN - 1);
                    temp_reqs[req_idx][MAX_NAME_LEN - 1] = '\0';
                    req_idx++;
                }

                req_token = strtok_r(NULL, ";", &saveptr1); //avanzo e cerco prossimo ;
            }

            //ordino alfabeticamente il buffer temporaneo (insertion sort, req_idx <= MAX_REQ_PER_DISH=10)
            for (int i = 1; i < req_idx; i++) {
                char key[MAX_NAME_LEN];
                strncpy(key, temp_reqs[i], MAX_NAME_LEN);
                int j = i - 1;
                while (j >= 0 && strcmp(temp_reqs[j], key) > 0) {
                    strncpy(temp_reqs[j + 1], temp_reqs[j], MAX_NAME_LEN);
                    j--;
                }
                strncpy(temp_reqs[j + 1], key, MAX_NAME_LEN);
            }

            //copio il risultato ordinato nella struct Dish definitiva
            for (int i = 0; i < req_idx; i++) {
                strncpy(dish->required_resources[i], temp_reqs[i], MAX_NAME_LEN - 1);
                dish->required_resources[i][MAX_NAME_LEN - 1] = '\0';
            }
            dish->req_count = req_idx;
        }
        count++;
    }
    *menu_size = count;
    fclose(file);
    return SUCCESS;
}

/*gemello di sopra ma per le risorse cucina.
Ogni riga del csv (resource,quantity,clean_time) diventa UNA ResourceGroup. Dentro quella ResourceGroup, "quantity" istanze di ResourceUnit 
vengono inizializzate, ciascuna con il proprio mutex.*/
int parse_resources(const char *filename, ResourceGroup *res_array, int *res_group_size) {
    FILE *file = fopen(filename, "r");
    if (!file) return FILE_NOT_FOUND; 

    char line[256];
    int count = 0; //numero di ResourceGroup (tipi di risorsa) lette finora
    int is_header = 1;

    while (fgets(line, sizeof(line), file)) {
        trim(line);
        if (strlen(line) == 0) continue;

        if (is_header) {
            is_header = 0;
            continue;
        }

        char resource_name[MAX_NAME_LEN];
        char *saveptr;

        char *token = strtok_r(line, ",", &saveptr);
        if (!token) { fclose(file); return MALFORMED_CSV; }
        strncpy(resource_name, token, MAX_NAME_LEN - 1);
        resource_name[MAX_NAME_LEN - 1] = '\0';

        token = strtok_r(NULL, ",", &saveptr);
        if (!token) { fclose(file); return MALFORMED_CSV; }
        int quantity = atoi(token);
        if (quantity <= 0) { fclose(file); return MALFORMED_CSV; }

        token = strtok_r(NULL, ",", &saveptr);
        if (!token) { fclose(file); return MALFORMED_CSV; }
        int clean_time = atoi(token);
        if (clean_time < 0) { fclose(file); return MALFORMED_CSV; }

        if (count >= MAX_RESOURCE_GROUPS) { fclose(file); return MALFORMED_CSV; }
        if (quantity > MAX_RESOURCES_SIZE) { fclose(file); return MALFORMED_CSV; }

        ResourceGroup *group = &res_array[count];
        memset(group, 0, sizeof(ResourceGroup));
        strncpy(group->name, resource_name, MAX_NAME_LEN - 1);
        group->clean_time = clean_time;
        group->total_quantity = quantity;

        for (int q = 0; q < quantity; q++) {
            group->units[q].consecutive_dirty_uses = 0;
            pthread_mutex_init(&group->units[q].mutex_res, NULL);
        }
        count++;
    }

    *res_group_size = count;
    fclose(file);
    return SUCCESS;
}