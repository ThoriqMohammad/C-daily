#!/usr/bin/env bash
# Compile every day-*/ *.c and report failures.
# Does not run anything: some days are interactive
# games or servers and would hang forever.
#
# Dependencies: day-91 needs libcap-dev (apt install libcap-dev).

set -u

pass=0
fail=0
failed_list=""

mkdir -p /tmp/c-daily-verify
: > /tmp/c-daily-verify/failures.log
: > /tmp/c-daily-verify/warnings.log
errlog=$(mktemp)

for dir in day-*/; do
    for src in "$dir"*.c; do
        [ -e "$src" ] || continue
        name=$(basename "$dir")
        out="/tmp/c-daily-verify/$name"

        extra=""
        case "$name" in
            day-91-*) extra="-lcap" ;;
        esac

        if gcc -Wall -Wextra -std=gnu11 -o "$out" "$src" -lm -lpthread $extra \
               2>"$errlog"; then
            pass=$((pass + 1))
            printf 'OK    %s\n' "$name"
            if [ -s "$errlog" ]; then
                { echo "===== $src ====="; cat "$errlog"; } \
                    >> /tmp/c-daily-verify/warnings.log
            fi
        else
            fail=$((fail + 1))
            failed_list="$failed_list $name"
            printf 'FAIL  %s\n' "$name"
            { echo "===== $src ====="; cat "$errlog"; } \
                >> /tmp/c-daily-verify/failures.log
        fi
    done
done

rm -f "$errlog"

echo
echo "compiled: $pass   failed: $fail"
if [ "$fail" -gt 0 ]; then
    echo "failed:$failed_list"
    echo "details: /tmp/c-daily-verify/failures.log"
fi
echo "warnings: /tmp/c-daily-verify/warnings.log"
