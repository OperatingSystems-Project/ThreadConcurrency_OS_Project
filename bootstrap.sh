#!/bin/bash

verify_value() {
    local val="$1"
    if [[ "$val" -gt 0 ]]; then
        return 0
    else
        return 1
    fi
}

verify_number() {
    local val="$1"
    if [[ "$val" =~ ^[+]?[0-9]+$ || "$val" =~ ^[-]?[0-9]+$ ]]; then
        return 0
    else
        return 1
    fi  
}

verify_unsigned(){
    local val="$1"
    if [[ "$val" =~ ^[+]?[0-9]+$ ]]; then
        return 0
    else
        return 1
    fi
}

verify_double() {
    local val="$1"
    if [[ "$val" =~ ^[+]?[0-9]*\.?[0-9]+$ ]]; then
        if awk "BEGIN {exit !($val > 0)}"; then
            return 0
        fi
    fi
    return 1
}

subsistute_env() {
    local file=$1
    local var=$2
    if [[ ! -f "$file" ]]; then
        echo "Error: $file file not found. Please create a .env file with the necessary environment variables."   
        return 2
    else 
        case $var in
            "MENU_FILE") 
                if ! awk -F',' '{if (NF != 4) exit 1}' "$file"; then
                    echo "Error: Invalid format in $file. Please ensure the CSV file has the correct number of comma-separated values."
                    return 3
                else
                    return 0
                fi
                ;;
            "RESOURCES_FILE")
                if ! awk -F',' '{if (NF != 3) exit 1}' "$file"; then
                    echo "Error: Invalid format in $file. Please ensure the CSV file has the correct number of comma-separated values."
                    return 3
                else
                    return 0
                fi
                ;;
        esac
    fi
}

verify_env() {
    local file=$1
    if [[ ! -f "$file" ]]; then
        echo "Error: $file file not found. Please create a .env file with the necessary environment variables."
        return 2
    else 
        echo "Loading environment variables from .env file..."
        while IFS='=' read -r key value; do
            if [[ -z "$key" ]]; then        
                continue  #se riga vuota, passo alla prossima iterazione del ciclo
            fi

            if [[ "$key" == "GAME_SPEED" ]]; then
                if verify_double "$value"; then
                    export "$key=$value"
                else
                    echo "Error: Invalid value for $key in $file file ($value). Please ensure it is a positive number."
                    return 1
                fi
        #CONTROLLO NUMERO
            elif verify_number "$value"; then
                if verify_value "$value"; then
                    export "$key=$value"         
                else
                    echo "Error: Invalid value for $key in $file file ($value). Please ensure all values are positive integers."
                    return 1
                fi

        #CONTROLLO FILE CSV
            else
                subsistute_env "$value" "$key"
                case $? in
                    0)
                        export "$key=$value"
                        echo "CSV corretto"
                        ;;
                    2)
                        return 2
                        ;;
                    3)
                        return 3
                        ;;
                esac
            fi
        done < $1
        return 0
    fi
}

if [[ $# -eq 0 ]]; then
    verify_env .env
    case $? in
        0)
            echo "Environment variables loaded successfully."
            if [[ ! -f ristorante ]]; then
                echo "Error: Executable not found. Build the project first."
                exit 2
            fi
            exec ./ristorante
            ;;
        1)
            exit 1
            ;;
        2) 
            exit 2
            ;;
        3) 
            exit 3
            ;; 
    esac

elif [[ $# -eq 1 ]]; then             
    env_argument="$1"
    if [[ "$env_argument" == --env-file=* ]]; then
        env_file="${env_argument#*=}"
            verify_env $env_file
            case $? in
                0)
                    echo "Environment variables loaded successfully."
                    ;;
                1)
                    exit 1
                    ;;
                2) 
                    exit 2
                    ;;
                3) 
                    exit 3
                    ;; 
            esac
    else
        verify_env .env
        case "$env_argument" in
            --num-cooks=*)
                num_cooks="${env_argument#*=}"
                if verify_number $num_cooks; then
                    export NUM_COOKS="$num_cooks"
                    echo "Number of cooks set to $NUM_COOKS."
                else
                    echo "Error: Invalid number of cooks specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --num-waiters=*)  
                num_waiters="${env_argument#*=}"     #estraggo il numero di camerieri dall'argomento passato
                if verify_number $num_waiters; then
                    export NUM_WAITERS="$num_waiters"
                    echo "Number of waiters set to $NUM_WAITERS."
                else
                    echo "Error: Invalid number of waiters specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --max-customers=*)
                max_customers="${env_argument#*=}"   #estraggo il numero massimo di clienti
                if verify_number $max_customers; then
                    export MAX_CUSTOMERS="$max_customers"
                    echo "Maximum number of customers set to $MAX_CUSTOMERS."
                else
                    echo "Error: Invalid maximum number of customers specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --total-customers=*)
                total_customers="${env_argument#*=}" #estraggo il numero totale di clienti
                if verify_number $total_customers; then
                    export TOTAL_CUSTOMERS="$total_customers"
                    echo "Total number of customers set to $TOTAL_CUSTOMERS."
                else
                    echo "Error: Invalid total number of customers specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --menu-file=*)
                subsistute_env "${env_argument#*=}" "MENU_FILE"
                case $? in
                    0)
                        export MENU_FILE="${env_argument#*=}"
                        ;;
                    2)
                        exit 2
                        ;;
                    3)
                        exit 3
                        ;;
                esac
                ;;
            --resources-file=*)
                subsistute_env "${env_argument#*=}" "RESOURCES_FILE"
                case $? in
                    0)
                        export RESOURCES_FILE="${env_argument#*=}"
                        ;;
                    2)
                        exit 2
                        ;;
                    3)
                        exit 3
                        ;;
                esac
                ;;
            --game-speed=*)
                game_speed="${env_argument#*=}"      #estraggo la velocità del gioco
                if verify_double $game_speed; then
                    export GAME_SPEED="$game_speed"
                    echo "Game speed set to $GAME_SPEED."
                else
                    echo "Error: Invalid game speed specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --random-seed=*)
                random_seed="${env_argument#*=}"     #estraggo il seme casuale
                if verify_unsigned $random_seed; then
                    export RANDOM_SEED="$random_seed"
                    echo "Random seed set to $RANDOM_SEED."
                else
                    echo "Error: Invalid random seed specified. Please provide an unsigned integer."
                    exit 1
                fi
                ;;
            *)
                echo "Error: Invalid argument. Please use --parameter-name=<positive_integer> or --env-file=<file_path>."
                exit 1
                ;;
        esac
    fi
    if [[ ! -f ristorante ]]; then
        echo "Error: Executable not found. Build the project first."
        exit 2
    fi
    exec ./ristorante
else 
    echo "Error: Too many arguments provided"
    exit 1
fi


