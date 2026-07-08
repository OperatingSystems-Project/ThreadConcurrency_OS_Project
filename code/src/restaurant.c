#include <stdio.h>
#include <stdlib.h>
#include "../included/parser.h"
#include "../included/error_codes.h"
#include "../included/restaurant.h"



void converti_env(int *var, char *env_var) {
    if (env_var != NULL){
        *var = atoi(env_var);
    } else {
        fprintf(stderr, "ERRORE: variabile %d non impostata!\n", var);
        exit (EXIT_FAILURE);       
    }
}

//creare array per ogni tipo di risorsa, 
void init_resources()





