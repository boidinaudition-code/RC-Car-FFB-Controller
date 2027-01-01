#!/bin/sh
set -eu
dest="${2:-$PWD/apercus-cyd}"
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
refs="$PWD/firmware/dashboard-cyd/tests/reference.sha256"
(cd "$temp" && ./check)
if [ "${1:-}" = "--empreintes" ]; then
    (cd "$temp" && sha256sum -- *.ppm)
elif command -v sha256sum >/dev/null 2>&1; then
    (cd "$temp" && sha256sum --quiet -c "$refs")
    echo "CYD V11 : 47 rendus conformes aux références RGB565"
fi
if [ "${1:-}" = "--apercus" ]; then
    mkdir -p "$dest"
    for page in "$temp"/*.ppm; do
        name="$(basename "$page" .ppm)"
        convert "$page" -strip "$dest/$name.png"
    done
fi
