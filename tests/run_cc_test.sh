#!/usr/bin/env bash
# run_cc_test.sh — Tests the OS's C compiler on the build machine (make test-cc).
#   1. builds user/cc.c for Linux (tests/host/ulib_host.h + run.c)
#   2. compiles tests/cc_test.c and every example in fs/user/ with it
#   3. runs the compiled programs (tests/host/run.c emulates the system calls)
set -euo pipefail
cd "$(dirname "$0")/.."

OUT=build/cctest
mkdir -p $OUT
gcc -std=c11 -O1 -Wall -Wextra -include tests/host/ulib_host.h -c user/cc.c -o $OUT/cc.o
gcc -std=c11 -O1 -Wall -Wextra -o $OUT/run $OUT/cc.o tests/host/run.c
cp fs/system/libc.c tests/cc_test.c fs/user/*.c $OUT/
cd $OUT

for source in *.c; do
    [ "$source" = libc.c ] && continue
    ./run cc "$source" > /dev/null || { echo "FAILED: $source does not compile"; ./run cc "$source"; exit 1; }
done

output=$(./run exe cc_test) || { echo "$output"; echo "FAILED: cc_test"; exit 1; }
echo "$output" | tail -1
printf '12\n30\n' | ./run exe sum | grep -q "12 + 30 = 42" || { echo "FAILED: sum"; exit 1; }
./run exe primes | grep -q "There are 168 primes" || { echo "FAILED: primes"; exit 1; }
echo "cc tests PASSED"
