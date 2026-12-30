#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
g++ -std=c++17 -O1 -Wall -Wextra -Werror -UNDEBUG -fsanitize=undefined \
    -fno-sanitize-recover=all -I tests/host -I d1/include tests/test_imu.cpp -o "$temp/check"
"$temp/check"
