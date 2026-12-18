/*
 * olcum.h - Kartta olculen degerler (donem projesi zorunlu ciktilari)
 *
 *  - Ters modellerin sinama kumesinde dogrulugu ve cevrim sayisi
 *    (Hafta 1 saf C dogrusal regresyon <-> MLP: saf C, ESP-DSP/PIE, int8, ESP-NN)
 *  - Ic carpimin uzunluga gore hizlanmasi: saf C <-> ESP-DSP
 *    (int16: MAC16, float: PIE)  (Hafta 5)
 *  - Bellek: program boyutu, RAM, model dizileri, en uzun cikarim suresi
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CPU_MHZ 240u

/* Islemci cevrim sayaci */
uint32_t cevrim_oku(void);

void olcum_model_raporu(void);
void olcum_mac_taramasi(void);
void olcum_bellek_raporu(void);

/* En uzun cikarim suresi (cevrim) kaydi: denetim dongusu de gunceller. */
void cikarim_kaydet(int yol, uint32_t cevrim);   /* yol: 0 LR, 1 MLP (ESP-DSP) */
uint32_t cikarim_en_uzun(int yol);

/* sketch.ino saglar (Arduino ESP.getSketchSize) */
uint32_t program_boyutu(void);
uint32_t flash_boyutu(void);

#ifdef __cplusplus
}
#endif
