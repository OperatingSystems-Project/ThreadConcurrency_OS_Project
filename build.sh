#!/bin/bash

if [[ $# -ne 1 ]]; then             #se non passo argomenti o se ne passo più di uno, stampo messaggio di errore e esco
    echo "Usage: $0 <command>"
    exit 1
fi

command="$1"

case "$command" in
    "build")
        echo "Building the project..."
        if  [[ ! -f code/src/parser.c || ! -f code/src/main.c || ! -f code/src/restaurant.c ]]; then
            echo "Source files not found. Please ensure parser.c and main.c exist in code/src/."
            exit 2
        fi
        gcc -Wall -Wextra code/src/parser.c code/src/main.c code/src/restaurant.c -lpthread -lm -o ristorante       #compila i file e unisce tutto nell'eseguibile ristorante (linker)
        if [ $? -ne 0 ]; then
            echo "Compilation failed!"
            exit 6
        fi
        ;;
    "clean")
        echo "Cleaning the project..."
        if [[ -f ristorante ]]; then
            rm -f ristorante
            echo "Executable removed."
        else
            echo "No executable found to remove."
            exit 2
        fi
        ;;
    "run")
        echo "Running the project via bootstrap..."
        if  [[ ! -f bootstrap.sh ]]; then
            echo "Bootstrap file not found."
            exit 2
        fi        
        chmod +x bootstrap.sh
        ./bootstrap.sh
        ;;
    *)
        echo "Invalid command. Use 'build', 'clean', or 'run'."
        exit 1
        ;;
esac

