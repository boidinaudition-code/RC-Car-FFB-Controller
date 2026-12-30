#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
g++ -std=c++17 -O1 -Wall -Wextra -Werror -pedantic -UNDEBUG -fsanitize=undefined \
    -fno-sanitize-recover=all -I station/components/contracts/include \
    -I station/firmware/station-s3/main tests/test_tuning_store.cpp -o "$temp/check"
"$temp/check"
