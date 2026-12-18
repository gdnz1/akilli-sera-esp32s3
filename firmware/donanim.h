/*
 * donanim.h - Ortak donanim islevleri
 *
 * Hafta 4 odevindeki donanim.c'nin uzerine kurulmustur. Pin haritasi dersin
 * ortak pin haritasiyla aynidir; yalniz ortak malzeme listesi kullanilir.
 *
 *   Potansiyometre (ADC1_CH0)  GPIO1   hedef ic sicaklik (18-32 C)
 *   LDR modulu     (ADC1_CH1)  GPIO2   gunes (isinim orani G, 0-1)
 *   NTC modulu     (ADC1_CH3)  GPIO4   dis hava sicakligi (C)
 *   LED kirmizi/sari/yesil     GPIO10/11/12
 *   Buton 1 / Buton 2          GPIO13/14 (oteki uc GND, dahili pull-up)
 *   SG90 servo (pencere)       GPIO17  (50 Hz, 14 bit LEDC)
 */
#pragma once

#include "driver/gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PIN_POT_HEDEF    GPIO_NUM_1
#define PIN_LDR_GUNES    GPIO_NUM_2
#define PIN_NTC_DIS      GPIO_NUM_4
#define PIN_LED_KIRMIZI  GPIO_NUM_10
#define PIN_LED_SARI     GPIO_NUM_11
#define PIN_LED_YESIL    GPIO_NUM_12
#define PIN_BUTON_1      GPIO_NUM_13
#define PIN_BUTON_2      GPIO_NUM_14
#define PIN_SERVO        GPIO_NUM_17

#define SERVO_HZ         50
#define SERVO_BIT        14
/* Hafta 4'te Wokwi'de bulunan konumlar: 1000 us acik, 2000 us kapali */
#define PENCERE_ACIK_US   1000u
#define PENCERE_KAPALI_US 2000u

#define HEDEF_MIN_C      18.0f
#define HEDEF_MAX_C      32.0f

typedef struct {
    int ham_pot, ham_ldr, ham_ntc;  /* ham ADC sayilari (0-4095) */
    float lux;                      /* LDR'den hesaplanan aydinlik */
    float hedef;                    /* r: hedef ic sicaklik (C) */
    float gunes;                    /* G: isinim orani (0-1) */
    float dis;                      /* Td: dis hava sicakligi (C) */
} algilayici_t;

typedef enum { BUTON_YOK = 0, BUTON_KISA = 1, BUTON_UZUN = 2 } buton_olay_t;

void donanim_baslat(void);

/* Uc algilayiciyi okur ve fiziksel birimlere cevirir. */
void algilayici_oku(algilayici_t *a);

/* Ham ADC -> fiziksel birim donusumleri (PC'de de sinanabilir). */
float ham_to_hedef(int ham);
float ham_to_lux(int ham);
float lux_to_gunes(float lux);
float ham_to_dis(int ham);

/* Butonu 20 ms'de bir yoklayin. Birakildiginda KISA (<1,5 s) ya da UZUN doner. */
buton_olay_t buton_yokla(gpio_num_t pin);

/* 0: yesil (hedefte), 1: sari (yerlesiyor), 2: kirmizi (hata buyuk), <0: hepsi sonuk */
void led_durum(int durum);

/* u: 0 (kapali) ... 1 (tam acik) */
void pencere_yaz(float u);

#ifdef __cplusplus
}
#endif
