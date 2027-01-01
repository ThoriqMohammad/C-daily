#!/usr/bin/env bash
# Compile every day-*/ *.c and report failures.
# Does not run anything: some days are interactive
# games or servers and would hang forever.

set -u

pass=0
fail=0
failed_list=""

mkdir -p /tmp/c-daily-verify
: > /tmp/c-daily-verify/failures.log

for dir in day-*/; do
    for src in "$dir"*.c; do
        [ -e "$src" ] || continue
        name=$(basename "$dir")
        out="/tmp/c-daily-verify/$name"

        if gcc -Wall -Wextra -std=gnu11 -o "$out" "$src" -lm -lpthread \
               2>>/tmp/c-daily-verify/failures.log; then
            pass=$((pass + 1))
            printf 'OK    %s\n' "$name"
        else
            fail=$((fail + 1))
            failed_list="$failed_list $name"
            printf 'FAIL  %s\n' "$name"
            echo "===== $src =====" >> /tmp/c-daily-verify/failures.log
        fi
    done
done

echo
echo "compiled: $pass   failed: $fail"
if [ "$fail" -gt 0 ]; then
    echo "failed:$failed_list"
    echo "details: /tmp/c-daily-verify/failures.log"
fi
