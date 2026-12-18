/*
 * mlp.h - Ters modeller: dogrusal regresyon ve kucuk sinir agi (MLP)
 *
 * Ters model su soruyu yanitlar: "Sera r derecede dursun istiyorum; gunes G ve
 * dis sicaklik Td iken pencere ne kadar acik olmali?"  x = (r, G, Td) -> u
 *
 *  - lr_f32        : Hafta 1 dogrusal regresyon, saf C (3 carp-topla)
 *  - mlp_f32       : MLP 3-16-16-1, ReLU, saf C float
 *  - mlp_s8_c      : ayni ag int8 nicemlenmis, saf C (ESP-NN ile bit bit ayni)
 *  - mlp_s8_espnn  : ayni int8 ag, ESP-NN esp_nn_fully_connected_s8 ile
 *                    (ESP32-S3'te _esp32s3 surumu: vektor birimi PIE)
 *
 * Nicemleme Hafta 6'daki gibidir: r = S (q - Z).
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* model.h'nin hazir olup olmadigi (egitim.py yazana kadar 0). */
int model_hazir(void);

float lr_f32(const float x[3]);
float mlp_f32(const float x[3]);
/* kod: cikis katmaninin int8 kodu (iki yolun ayni oldugunu denetlemek icin) */
float mlp_s8_c(const float x[3], int8_t *kod);
float mlp_s8_espnn(const float x[3], int8_t *kod);

/* Sinama kumesi (model.h icinde, egitimde kullanilmayan kayitlar) */
int mlp_sinama_sayisi(void);
void mlp_sinama_satiri(int i, float x[3], float *u, int8_t *beklenen_kod);

/* model.h'den gelen sabitler */
float model_kp(void);
float model_ki(void);
float model_kd(void);

/* Bellek: model dizilerinin bayt sayilari */
unsigned model_bayt_lr(void);
unsigned model_bayt_mlp_f32(void);
unsigned model_bayt_mlp_s8(void);

/* Hangi ESP-NN surumunun derlendigi ("esp32s3" ya da "ansi") */
const char *espnn_surum(void);

#ifdef __cplusplus
}
#endif
