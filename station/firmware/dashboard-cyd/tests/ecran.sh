#!/bin/sh
set -eu
cd "$(dirname "$0")/../../.."
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -UNDEBUG -O1 \
    -DRC_IMU_SPRING_V8=1 -DRC_PEDALS_BENCH=1 -DRC_PROTOTYPE=1 -DRC_FFB_PREFLIGHT=1 \
    -I components/contracts/include -I components/cyd_ui/include -I components/wire/include \
    -I components/radio/include -I components/g29_input/include -I components/usb_transport/include \
    -I firmware/station-s3/main -I firmware/dashboard-cyd/main \
    components/cyd_ui/src/*.cpp components/wire/codec.cpp firmware/dashboard-cyd/main/uart_link.cpp \
    firmware/dashboard-cyd/tests/ecran.cpp -o "$temp/check"
(cd "$temp" && ./check)
if [ "${1:-}" = "--apercus" ]; then
    mkdir -p ../docs/visuels
    for page in conduite rapides ffb telemetrie; do
        convert "$temp/$page.ppm" -strip "../docs/visuels/$page.png"
    done
fi
