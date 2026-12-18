/*
 * sera.h - Benzetilmis sera (tesis modeli)
 *
 * Wokwi'de pencerenin (servo) acilmasi sicaklik algilayicisini fiziksel olarak
 * etkilemedigi icin seranin kendisi kartta benzetilir. Bicim Hafta 8'deki
 * benzetim tesisiyle aynidir:
 *
 *     T[k+1] = T[k] + alfa * (h(u, G, Td) - T[k]),   alfa = 1 - e^(-Ts/tau)
 *
 * h(u, G, Td): pencere acikligi u, gunes G ve dis sicaklik Td icin seranin
 * yerlesecegi (kalici) sicaklik. Olcum, havanin algilayiciya ulasma suresi
 * kadar gecikmeli ve kucuk bir gurultuyle okunur.
 *
 * Bu dosya donanim kullanmaz: PC'de derlenip Python ile karsilastirilabilir.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SERA_TS       0.1f   /* ornekleme periyodu (s) */
#define SERA_TAU      2.0f   /* zaman sabiti (s); zaman olcegi hizlandirilmistir */
#define SERA_GECIKME  5      /* olcum gecikmesi (ornek): 5 * 0,1 s = 0,5 s */
#define SERA_KG       30.0f  /* tam gunes, kapali pencere: disariya gore isinma (C) */
#define SERA_KV       6.0f   /* havalandirmanin sogutma etkisi */
#define SERA_V0       0.1f   /* pencere kapaliyken bile kalan sizinti */
#define SERA_P        1.5f   /* pencere acikligi -> hava akisi ussu (dogrusal degil) */
#define SERA_SIGMA    0.01f  /* sicaklik olcum gurultusu (C) */

typedef struct {
    float T;                          /* seranin gercek ic sicakligi (C) */
    float hat[SERA_GECIKME + 1];      /* olcum gecikme hatti */
    int bas;                          /* hattin en eski elemani */
    uint32_t tohum;                   /* gurultu ureteci durumu */
} sera_t;

/* Kalici sicaklik: T = Td + KG*G / (1 + KV*(V0 + u^P)) */
float sera_kalici(float u, float g, float td);

/* Tesisi T0 sicakliginda, gecikme hatti dolu olarak baslatir. */
void sera_baslat(sera_t *s, float T0, uint32_t tohum);

/* Gecikmeli ve gurultulu ic sicaklik olcumu (C). */
float sera_olc(sera_t *s);

/* Bir ornekleme adimi ilerletir. u: 0 (kapali) ... 1 (tam acik). */
void sera_adim(sera_t *s, float u, float g, float td);

/* Yaklasik N(0,1) gurultu: 12 duzgun sayinin toplami - 6 (xorshift32). */
float sera_gurultu(uint32_t *tohum);

#ifdef __cplusplus
}
#endif
