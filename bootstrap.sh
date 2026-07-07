#!/bin/bash

verifica_valore() {
    local val="$1"
    if [[ "$val" -gt 0 ]]; then
        return 0
    else
        return 1
    fi
}

verifica_numero() {
    local val="$1"
    if [[ "$val" =~ ^[+]?[0-9]+$ || "$val" =~ ^[-]?[0-9]+$ ]]; then
        return 0
    else
        return 1
    fi  
}

verifica_csv() {
    local file=$1
    if [[ "$file" == "menu.csv" ]]; then
        if ! awk -F',' '{if (NF != 4) exit 1}' "$file"; then
            return 3
        else
            return 0
        fi
    elif [[ "$file" == "resources.csv" ]]; then
        if ! awk -F',' '{if (NF != 3) exit 1}' "$file"; then
            return 3
        else
            return 0
        fi
    else 
        return 2
    fi          
}

sostituisci_csv() {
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



verifica_env() {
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

        #CONTROLLO NUMERO
            if verifica_numero "$value"; then
                if verifica_valore "$value"; then
                    export "$key=$value"         
                else
                    echo "Error: Invalid value for $key in $file file ($value). Please ensure all values are positive integers."
                    return 1
                fi

        #CONTROLLO FILE CSV
            else 
                verifica_csv "$value"
                case $? in
                    0)
                        echo "CSV corretto"
                        ;;
                    2)
                        echo "Error: Invalid file specified for $key in $file file ($value). Please ensure it is either menu.csv or resources.csv."
                        return 2
                        ;;
                    3)
                        echo "Error: Invalid format in $value. Please ensure the CSV file has the correct number of comma-separated values."
                        return 3
                        ;;
                esac
            fi
        done < $1
        return 0
    fi
}


if [[ $# -eq 0 ]]; then
    verifica_env .env
    case $? in
        0)
            echo "Environment variables loaded successfully."
            chmod +x build.sh
            ./build.sh run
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
    command="$1"
    if [[ "$command" == --env-file=* ]]; then
        env_file="${command#*=}"
            verifica_env $env_file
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
        verifica_env .env
        case "$command" in
            --num-cooks=*)
                num_cooks="${command#*=}"
                if verifica_numero $num_cooks; then
                    export NUM_COOKS="$num_cooks"
                    echo "Number of cooks set to $NUM_COOKS."
                else
                    echo "Error: Invalid number of cooks specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --num-waiters=*)  
                num_waiters="${command#*=}"     #estraggo il numero di camerieri dall'argomento passato
                if verifica_numero $num_waiters; then
                    export NUM_WAITERS="$num_waiters"
                    echo "Number of waiters set to $NUM_WAITERS."
                else
                    echo "Error: Invalid number of waiters specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --max-customers=*)
                max_customers="${command#*=}"   #estraggo il numero massimo di clienti
                if verifica_numero $max_customers; then
                    export MAX_CUSTOMERS="$max_customers"
                    echo "Maximum number of customers set to $MAX_CUSTOMERS."
                else
                    echo "Error: Invalid maximum number of customers specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --total-customers=*)
                total_customers="${command#*=}" #estraggo il numero totale di clienti
                if verifica_numero $total_customers; then
                    export TOTAL_CUSTOMERS="$total_customers"
                    echo "Total number of customers set to $TOTAL_CUSTOMERS."
                else
                    echo "Error: Invalid total number of customers specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --menu-file=*)
                sostituisci_csv "${command#*=}" "MENU_FILE"
                case $? in
                    0)
                        export MENU_FILE="${command#*=}"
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
                sostituisci_csv "${command#*=}" "RESOURCES_FILE"
                case $? in
                    0)
                        export RESOURCES_FILE="${command#*=}"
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
                game_speed="${command#*=}"      #estraggo la velocità del gioco
                if verifica_numero $game_speed; then
                    export GAME_SPEED="$game_speed"
                    echo "Game speed set to $GAME_SPEED."
                else
                    echo "Error: Invalid game speed specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            --random-seed=*)
                random_seed="${command#*=}"     #estraggo il seme casuale
                if verifica_numero $random_seed; then
                    export RANDOM_SEED="$random_seed"
                    echo "Random seed set to $RANDOM_SEED."
                else
                    echo "Error: Invalid random seed specified. Please provide a positive integer."
                    exit 1
                fi
                ;;
            *)
                echo "Error: Invalid argument. Please use --parameter-name=<positive_integer> or --env-file=<file_path>."
                exit 1
                ;;
        esac
    fi
    chmod +x build.sh
    ./build.sh run
else 
    echo "Error: Too many arguments provided"
    exit 1
fi


