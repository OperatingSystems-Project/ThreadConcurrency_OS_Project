#!/bin/bash
 
PID_FILE="/tmp/restaurant.pid"
 
if [[ ! -f "$PID_FILE" ]]; then
    echo "Error: $PID_FILE not found."
    exit 2   # FILE_NOT_FOUND
fi
 
PID=$(cat "$PID_FILE")
 
if ! [[ "$PID" =~ ^[0-9]+$ ]]; then
    echo "Error: invalid PID in $PID_FILE."
    exit 1   # INVALID_PARAMETER
fi
 
if ! kill -0 "$PID" 2>/dev/null; then
    echo "Error: no active process with PID $PID."
    exit 2   # FILE_NOT_FOUND
fi
 
kill -SIGUSR1 "$PID"
echo "SIGUSR1 signal sent to process $PID."
 