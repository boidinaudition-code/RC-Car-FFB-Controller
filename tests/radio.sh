#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
g++ -std=c++17 -O1 -Wall -Wextra -Werror -UNDEBUG -fsanitize=undefined -fno-sanitize-recover=all -I tests/host -I station/components/contracts/include -I d1/include tests/roll_test.cpp -o "$temp/roll"
"$temp/roll"
g++ -std=c++17 -DRC_D1_G29_TEST=1 -DARDUINO_ESP8266_WEMOS_D1MINIPRO=1 -DRC_D1_RADIO=1 \
    -DRC_IMU_SPRING_V8=1 -DRC_PEDALS_BENCH=1 -DRC_PROTOTYPE=1 -DRC_FFB_PREFLIGHT=1 -O1 -Wall -Wextra -Werror -UNDEBUG \
    -fsanitize=undefined -fno-sanitize-recover=all -I tests/host -I station/components/contracts/include -I d1/include \
    -I station/firmware/station-s3/main -I station/components/g29_input/include \
    -I station/components/usb_transport/include -I station/components/ffb_model/include \
    station/components/ffb_model/model.cpp d1/src/main.cpp d1/src/session.cpp station/components/wire/codec.cpp tests/test_radio.cpp -o "$temp/check"
# Compiler une seule fois, y compris pour la suite complète.
case "${1:-normal}" in
    normal|slow) modes="${1:-normal}" ;;
    latence) modes="" ;;
    all) modes="normal slow" ;;
    *) echo "Usage : sh tests/radio.sh [normal|slow|latence|all]" >&2 ; exit 2 ;;
esac
for mode in $modes; do
    echo "Essais des commandes et du FFB ($mode)"
    for cas in \
        imu_dashboard imu_dashboard_wrap imu_progress imu_progress_wrap empty corrupt \
        mac d5boot d7 d6 missing late \
        wrap sport sport_wrap sport_s3 sport_d1 imu_idle \
        imu_cadence imu_menu imu_before_arm imu_pause_center imu_pause_turn imu_pause_limit \
        imu_pause_share imu_pause_square imu_pause_hid imu_pause_missing imu_pause_age imu_gap \
        imu_missing imu_age15 imu_hid40 imu_hold imu_hold_p3 imu_lacet \
        imu_lacet_inverse imu_bank_left imu_bank_right imu_bank_wall imu_wall imu_wall_hold \
        imu_wall_fault imu_v9_mix imu_mix_p1 imu_mix_p2 imu_demo imu \
        imu_wrap imu_gone imu_square imu_sleep imu_radio imu_off \
        imu_recover imu_fifo imu_estop imu_usb; do
        "$temp/check" "$cas" "$mode"
    done
done
if [ "${1:-}" = latence ] || [ "${1:-}" = all ]; then
    python3 tests/latence.py "$temp/check"
fi
