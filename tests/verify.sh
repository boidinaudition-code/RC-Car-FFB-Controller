#!/bin/sh
# Aucune ouverture de port série ni écriture de flash.
set -eu
cd "$(dirname "$0")/.."
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
(cd images && sha256sum --check SHA256SUMS)
python3 -B controle_image.py images/D1.bin
python3 -B -m unittest discover -s tests
cmake -S station/tests -B "$temp/native"
cmake --build "$temp/native" -j 2
ctest --output-on-failure --test-dir "$temp/native"
sh tests/imu.sh
sh tests/tuning_store.sh
sh tests/tuning_menu.sh
sh station/firmware/dashboard-cyd/tests/ecran.sh
sh tests/radio.sh all
OUT="$temp/reactivite" bash tests/reactivite/run.sh
