#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
g++ -std=c++17 -O1 -Wall -Wextra -Werror -pedantic -UNDEBUG -fsanitize=undefined \
    -fno-sanitize-recover=all -DRC_IMU_SPRING_V8=1 -DRC_PEDALS_BENCH=1 \
    -DRC_PROTOTYPE=1 -DRC_FFB_PREFLIGHT=1 -I station/components/contracts/include \
    -I station/components/wire/include -I station/components/radio/include \
    -I station/components/g29_input/include -I station/components/usb_transport/include \
    -I station/components/ffb_model/include -I station/firmware/station-s3/main tests/test_tuning_menu.cpp \
    station/components/wire/codec.cpp -o "$temp/check"
"$temp/check"
