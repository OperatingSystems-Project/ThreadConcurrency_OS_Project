#!/bin/bash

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




