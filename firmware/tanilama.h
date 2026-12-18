/*
 * tanilama.h - A parcasi: tanilama deneyi (veri toplama protokolu)
 *
 * Her kayit bir (gunes, dis sicaklik) kosuludur. Pencere %0'dan %100'e 21
 * basamakta acilir; her basamak 100 ornek (10 s) tutulur. Basamagin son 20
 * olcumunun ortalamasi, o aciklikta seranin yerlestigi sicakliktir. t63, olcumun
 * onceki basamaktan yeni degere giden yolun %63,2'sini ilk gectigi suredir
 * (Hafta 8). Kayit 1-32 egitim, 33-40 sinama icin ayrilir (kayit duzeyinde ayrim).
 *
 * Bu dosya donanim kullanmaz: PC'de ayni veri uretilip sinanabilir.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define TANI_N_KAYIT        40
#define TANI_N_EGITIM_KAYIT 32
#define TANI_N_SEVIYE       21
#define TANI_TUT            100
#define TANI_SON            20

typedef struct {
    int kayit;
    float gunes, dis, pencere, ic, t63;
} tani_satiri_t;

/* k: 0..TANI_N_KAYIT-1. Bir kaydin 21 satirini doldurur. */
void tanilama_kaydi(int k, tani_satiri_t satir[TANI_N_SEVIYE]);

#ifdef __cplusplus
}
#endif
