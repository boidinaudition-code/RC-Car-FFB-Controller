#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
g++ -std=c++17 -DRC_D1_G29_TEST=1 -DARDUINO_ESP8266_WEMOS_D1MINIPRO=1 -DRC_D1_RADIO=1 \
    -DRC_IMU_SPRING_V8=1 -DRC_PEDALS_BENCH=1 -DRC_PROTOTYPE=1 -DRC_FFB_PREFLIGHT=1 -O1 -Wall -Wextra -Werror -UNDEBUG \
    -fsanitize=undefined -fno-sanitize-recover=all -I tests/host -I d1/include \
    -I station/firmware/station-s3/main -I station/components/g29_input/include \
    -I station/components/usb_transport/include -I station/components/ffb_model/include \
    station/components/ffb_model/model.cpp d1/src/*.cpp tests/test_radio.cpp -o "$temp/check"
for cas in empty corrupt mac d5boot d7 d6 missing late wrap sport sport_wrap sport_s3 sport_d1 imu_menu imu_demo imu imu_wrap imu_gone imu_square imu_sleep imu_radio imu_off imu_estop imu_usb; do
    "$temp/check" "$cas"
done
