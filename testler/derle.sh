#!/bin/sh
# Kartin donanimsiz C dosyalarini PC'de derler (ESP-NN ANSI kaynagiyla).
# Kendi dosyalarimiz uyarisiz derlenmeli (-Werror). ESP-NN kaynagi ayri derlenir.
# ESP-NN kaynagi yoksa build/esp-nn altina indirilir.
# Kullanim: sh testler/derle.sh   (ya da ESPNN=/yol/esp-nn sh testler/derle.sh)
set -e
cd "$(dirname "$0")/.."
ESPNN=${ESPNN:-build/esp-nn}
if [ ! -d "$ESPNN" ]; then
    git clone --depth 1 https://github.com/espressif/esp-nn "$ESPNN"
fi
INC="-Ifirmware -I$ESPNN/include -I$ESPNN/src/common -I$ESPNN/src/fully_connected"
mkdir -p build
gcc -std=c11 -O2 $INC -c "$ESPNN/src/fully_connected/esp_nn_fully_connected_ansi.c" -o build/espnn_fc.o
gcc -std=c11 -O2 -Wall -Wextra -Werror $INC \
    firmware/sera.c firmware/denetim.c firmware/tanilama.c firmware/mlp.c \
    testler/pc_test.c build/espnn_fc.o -lm -o testler/pc_test
