#!/usr/bin/env bash
# Banc logiciel du dépôt, indépendant du dossier d’appel.
set -euo pipefail
export LC_ALL=C
here=$(cd "$(dirname "$0")" && pwd)
OUT=${OUT:-"$here/../../build-reactivite"}
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
TMP=$(mktemp -d)
trap 'rm -rf -- "$TMP"' EXIT
cd "$here/../.."
# Exposer Driver::consume dans une copie temporaire, sans modifier le D1.
sed 's/^class Driver {/struct Driver {/' d1/include/imu.hpp > "$TMP/imu_test.hpp"
g++ -std=c++17 -DRC_D1_G29_TEST=1 -DARDUINO_ESP8266_WEMOS_D1MINIPRO=1 -DRC_D1_RADIO=1 \
  -DRC_IMU_SPRING_V8=1 -DRC_PEDALS_BENCH=1 -DRC_PROTOTYPE=1 -DRC_FFB_PREFLIGHT=1 -O2 -Wall -Wextra -Werror -UNDEBUG \
  -fsanitize=undefined -fno-sanitize-recover=all -I tests/host -I station/components/contracts/include -I d1/include -I "$TMP" \
  -I station/firmware/station-s3/main -I station/components/g29_input/include \
  -I station/components/usb_transport/include -I station/components/ffb_model/include \
  station/components/ffb_model/model.cpp "$here/bench.cpp" -o "$TMP/bench"
echo "V11, télémétrie toutes les 10 ms, calcul toutes les 5 ms. Résultats dans $OUT"
"$TMP/bench" 10 5 "$OUT/details.csv" | tee "$OUT/summary.txt"
