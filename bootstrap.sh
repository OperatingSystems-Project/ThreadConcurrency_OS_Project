#!/bin/bash

if [[ $# -eq 0 ]]; then
    if [[ ! -f .env ]]; then
    echo "Error: .env file not found. Please create a .env file with the necessary environment variables."
    exit 2
    else 
        echo "Loading environment variables from .env file..."
        while IFS='=' read -r key value; do
            if [[ -z "$key" ]]; then        
                continue  #se riga vuota, passo alla prossima iterazione del ciclo
            fi

            #CONTROLLO NUMERO
            if [[ $value =~ ^[0-9]+$ ]]; then       #^controlla il primo carattere, [0-9]controlla se è un numero, + consente ripetizioni
                if [[ "$value" -le  0 ]]; then      #$ dice che alla fine della stringa non ci devono essere altri caratteri (diversi da un numero)
                    echo "Error: Invalid value for $key in .env file ($value). Please ensure all values are positive integers."
                    exit 1
                fi
                export "$key=$value"         

            #CONTROLLO CSV FORMATO                            
#           elif [[ $value == *.csv ]]; then  #controllo che il file finisca con .csv
#                if [[ ! -f "$value" ]]; then    #controllo che il file esista
#                    echo "Error: File $value specified for $key in .env file does not exist."
#                    exit 2
#                fi
            elif [[ "$value" == "menu.csv" ]]; then
                if ! awk -F',' '{if (NF != 4) exit 1}' "$value"; then
                    echo "Error: Invalid format in $value. Each line must have exactly 4 comma-separated values."
                    exit 3
                fi
            elif [[ "$value" == "resources.csv" ]]; then
                if ! awk -F',' '{if (NF != 3) exit 1}' "$value"; then
                    echo "Error: Invalid format in $value. Each line must have exactly 3 comma-separated values."
                    exit 3
                fi
            else 
                echo "Error: Invalid file specified for $key in .env file ($value). Please ensure it is either menu.csv or resources.csv."
                exit 2
            fi


        done < .env
        echo "Environment variables loaded successfully."

        chmod +x build.sh
        ./build.sh run
    fi

elif [[ $# -eq 1 ]]; then             
    command="$1"

    case "$command" in
        --num-cooks=*)
            num_cooks="${command#*=}"       #estraggo il numero di cuochi dall'argomento passato
            if [[ ! "$num_cooks" =~ ^[0-9]+$ || "$num_cooks" -le 0 ]]; then
                echo "Error: Invalid number of cooks specified. Please provide a positive integer."
                exit 1
            fi
            export NUM_COOKS="$num_cooks"
            echo "Number of cooks set to $NUM_COOKS."
            ;;
        --num-waiters=*)  
            num_waiters="${command#*=}"     #estraggo il numero di camerieri dall'argomento passato
            if [[ ! "$num_waiters" =~ ^[0-9]+$ || "$num_waiters" -le 0 ]]; then
                echo "Error: Invalid number of waiters specified. Please provide a positive integer."
                exit 1
            fi
            export NUM_WAITERS="$num_waiters"
            echo "Number of waiters set to $NUM_WAITERS."
            ;;
        --max-customers=*)
            max_customers="${command#*=}"   #estraggo il numero massimo di clienti
            if [[ ! "$max_customers" =~ ^[0-9]+$ || "$max_customers" -le 0 ]]; then
                echo "Error: Invalid maximum number of customers specified. Please provide a positive integer."
                exit 1
            fi
            export MAX_CUSTOMERS="$max_customers"
            echo "Maximum number of customers set to $MAX_CUSTOMERS."
            ;;
        --total-customers=*)
            total_customers="${command#*=}" #estraggo il numero totale di clienti
            if [[ ! "$total_customers" =~ ^[0-9]+$ || "$total_customers" -le 0 ]]; then
                echo "Error: Invalid total number of customers specified. Please provide a positive integer."
                exit 1
            fi
            export TOTAL_CUSTOMERS="$total_customers"
            echo "Total number of customers set to $TOTAL_CUSTOMERS."
            ;;
        --menu-file=*)
            
            ;;
        --resources-file=*)
            
            ;;
        --game-speed=*)
            game_speed="${command#*=}"      #estraggo la velocità del gioco
            if [[ ! "$game_speed" =~ ^[0-9]+$ || "$game_speed" -le 0 ]]; then
                echo "Error: Invalid game speed specified. Please provide a positive integer."
                exit 1
            fi
            export GAME_SPEED="$game_speed"
            echo "Game speed set to $GAME_SPEED."
            ;;
        --random-seed=*)
            random_seed="${command#*=}"     #estraggo il seme casuale
            if [[ ! "$random_seed" =~ ^[0-9]+$ || "$random_seed" -le 0 ]]; then
                echo "Error: Invalid random seed specified. Please provide a positive integer."
                exit 1
            fi
            export RANDOM_SEED="$random_seed"
            echo "Random seed set to $RANDOM_SEED."
            ;;
        --env-file=*)      
            
            ;;
        *)
            echo "Error: Invalid argument. Please use --parameter-name=<positive_integer> or --env-file=<file_path>."
            exit 1
            ;;
    esac

else 
    echo "Error: Too many arguments provided"
    exit 1
fi


#da implementare funzoine verifica menu e resource, env

