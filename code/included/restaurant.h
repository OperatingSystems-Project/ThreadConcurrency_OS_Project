#ifndef RESTAURANT_H
#define RESTAURANT_H

#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
#include <pthread.h>
#include <semaphore.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include <signal.h>
#include <time.h>

#define MAX_NAME_LEN 64  //massimo reale=19, impostiamo 64 per dare margine futuro
#define MAX_REQ_PER_DISH 10  //stessa cosa che vale per sopra
#define MAX_RESOURCE_GROUPS 20 //ipotetico massimo di tipologie di risorse (righe di resources.csv) 
#define MAX_MENU_SIZE 50
#define ORDER_SIZE 3  //massimo numero di piatti in un ordine di un cliente
#define MAX_COOK_QUEUE 50   //massimo numero di comande PER OGNI CUOCO
#define MAX_CUSTOMER 10      //massimo numero di clienti contemporanei nel ristorante (tavoli)

// MAX_RESOURCES_SIZE non è più "numero di righe di resources.csv" ma "numero massimo
// di UNITA' FISICHE totali" (es. resources.csv con burner,4 genera 4 struct Resource
// distinte, una per bruciatore). Con le quantità attuali del csv la somma è 27,
// quindi 20 non basterebbe più: alziamo il limite lasciando margine futuro.
#define MAX_RESOURCES_SIZE 64

#define ENTER_PROB 60   //probabilità (inverso) per cui un cameriere intrattiene un cliente
#define DIRTY_THRESHOLD 2   //soglia di somme di utilizzi consecutivi per risorse usate nella preparazione dello stesso piatto
#define BACKOFF_TIME 1000000    //tempo di backoff

//costanti solo in fase di testing
#define PRINT_ALL 1

extern int score;  //variabile globale per il punteggio
extern pthread_mutex_t mutex_score;    //evita che cuochi e clienti modifichino lo score insieme

//stato di una risorsa (una unità)
typedef enum {
    RES_FREE = 0,   
    RES_IN_USE,   
} ResourceStatus;

typedef enum {
    SELECTED = 0,
    ORDERED,
    RECEIVED,
} DishesOrderedStatus;

typedef enum {
    CUSTOMER_WAITING = 0,
    CUSTOMER_SEATED,
    ORDER_TAKEN,
    CUSTOMER_LEFT,
    NOT_PRESENT
} CustomerStatus;

typedef struct {
    pthread_mutex_t mutex_res;
    ResourceStatus status;
    int consecutive_dirty_uses;
} ResourceUnit;

typedef struct {
    char name[MAX_NAME_LEN];
    int clean_time;
    int total_quantity;
    ResourceUnit units[MAX_RESOURCES_SIZE];
} ResourceGroup;

typedef struct {
    char name[MAX_NAME_LEN];
    int price;
    int cooking_time;
    char required_resources[MAX_REQ_PER_DISH][MAX_NAME_LEN];
    int req_count; //quante risorse diverse servono
    DishesOrderedStatus dish_status; 
} Dish;

typedef struct {
    Dish dish_ordered;  // indice in menu[]
    int customer_id;     
    int ready;  // 0 = in lavorazione, 1 = pronto, -1 = fallito (risorse non trovate)
    int table_slot; //indice da 0 a 9
    int waiter_id;  //permette la comunicazione tra cuochi e camerieri
    double dirty_penalty; //se il piatto è stato cucinato (e consegnato) con risorse sporche
    int cleaning_time_required; //somma dei tempi di pulizia delle risorse necessarie alla preparazione del piatto
    double epsilon;
    double slack;
    double priority;
} AssignedDish; //comanda, assegnato dinamicamente (qunado cliente ordina) 

//struct per la segnalazione da parte dei cuochi per piatti pronti
typedef struct {
    AssignedDish *items;  //allocato dinamicamente
    int capacity;   //dimensione di items: ORDER_SIZE * max customer
    int count;  //numero di notifiche presenti nella mailbox
    int head;       //Indice di estrazione (cameriere)
    int tail;       //Indice di inserimento (cuoco)
    pthread_mutex_t mutex_notify;   //per proteggere operazioni sulle mailbox e sulla variabile count
    sem_t sem_notify;   //per la logica di "attesa attiva"
} WaiterMailbox;

typedef struct {
    AssignedDish items[MAX_COOK_QUEUE]; //contiene tutte le comande, buffer circloare
    int head;
    int tail;
    int count;
    int total_cooking_time; //algoritmo di assegnazione dei piatti ai cuochi basato sul carico di lavoro in termini di tempo
    pthread_mutex_t mutex_queue;    //controlla che non ci sia cameriere e cuoco che da/prende comanda nello stesso momento
    sem_t sem_empty;              //mi dice se ci sono spazi liberi (serve al cameriere) 
    sem_t sem_full;               //serve al cuoco per sapere se c'è qualcosa da cucinare, qunado cameriere insersice una comanda chiama sem_post(&sem_full) e svelgia un cucoco
} CookQueue;
//NB al moemnto utilizziamo due semafori
//variabile 1: monitor con condition varibaile-->pthread_cond_t cond_not_empty;
//variabile 2: usare una lista concatenata e fare malloc e free ogni volta ceh arriva e sparisce una comanda, invece di un array

typedef struct {
    int id;
    Dish order[ORDER_SIZE]; //array di piatti ordinati
    int total_price;
    int time_to_serve;
    int total_cooking_time;
    int patience_level; //modificato dal customer thread e/o dal waiter thread (intrattenimento)
    pthread_mutex_t mutex_patience; //per gestire caso in cui cliente vuole abbassare pazienza e cameriere prova ad alzare
    int number_of_dishes_served;    //quanti gliene sono arrivati
    CustomerStatus status;
} Customer;

typedef struct {
    Dish menu[MAX_MENU_SIZE]; //solo lettura, come prima
    int menu_size;
} Menu;

typedef struct {
    int customers_in_restaurant;        //numero di clienti nel ristorante in un dato momento (serve per capire se si può far entrare un nuovo cliente)
    int customers_spawned;
    int customers_total;        //target da raggiungere prima di chiudere
    int customers_left_unserved;        //andati via arrabbiati
    sem_t sem_free_spots;  //semaforo che indica quanti posti liberi ci sono nel ristorante (serve al customer thread per capire se può entrare o no)
    int is_closed; 
} RestaurantState;

typedef struct {
    pthread_mutex_t mutex_counters;     //protegge variabili ingressi e uscite fisiche (2 mutex così persone non rimangono bloccate se si sta aggiornando lo score)
    double game_speed;
    Menu *menu;  
    RestaurantState state; 
    sem_t sem_orders; //indica se c'è un cliente che attende di dare l'ordine, serve al cameriere -> da modificare poi per gestire l'intrattenimento
} Restaurant_shared;

typedef struct {
    ResourceGroup *resources;
    int resources_size; //numero di righe di resources.csv, cioè numero di tipologie di risorse
    pthread_mutex_t sink_mutex;   //il lavandino
    CookQueue *cook_queues;   //array di num_cooks elementi, uno per cuoco
    int num_cooks;
    Customer *customers;      //array di max_customers elementi (tavoli)
    int max_customers;
    Restaurant_shared shared;
    int num_waiters;    //per la mailbox
    WaiterMailbox *waiter_mailboxes;    //array (uno per cameriere) di mailbox (una per piatto)
} Kitchen;  

//pthread_create accetta un solo argomento, io devo passarne 2/3-->le impacchetto in una struct e passo il solo puntatore a quella struct
typedef struct {
    int cook_id;
    Kitchen *kitchen;
    ResourceUnit *assigned_resources[MAX_REQ_PER_DISH]; //puntatori alle risorse assegnate al cuoco per cucinare il piatto corrente
    int assigned_resources_count; //numero di risorse assegnate al cuoco per cucinare il piatto corrente
} CookArgs;

typedef struct {
    int waiter_id;
    Kitchen *kitchen;
    unsigned int random_seed;
} WaiterArgs;

typedef struct {
    Customer *customer;   //puntatore allo slot già allocato in kitchen->customers
    unsigned int random_seed;
    Restaurant_shared *shared;
  } CustomerArgs;

void converti_env(int *var, char *env_var);
void converti_seed(unsigned int *seed, char *env_seed);
void converti_speed(double *speed, char *env_speed);
void init_kitchen(Kitchen *k, Menu *menu, ResourceGroup *resources, int resources_size, int num_cooks, int max_customers, int total_customers, double game_speed, int num_waiters);
void assegna_piatto(Kitchen *kitchen, AssignedDish piatto);
int ordinazioni(Kitchen *kitchen, WaiterArgs *waiter_arg);
void servi_piatto(Kitchen *kitchen, int table_slot, AssignedDish comanda);
void priority_update(Kitchen *kitchen, CookQueue *coda);
void periodic_print_status(Kitchen *k);
void cleanup_kitchen(Kitchen *k);

//funzioni dei thread
void *cook_t(void *arg);
void *waiter_t(void *arg);
void *customer_t(void *arg);

#endif
