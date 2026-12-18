#include "olcum.h"

#include <math.h>
#include <stdio.h>

#include "esp_cpu.h"
#include "esp_dsp.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "mlp.h"

#define TEKRAR 100
#define SAF __attribute__((noinline))   /* saf C islevi ayri bir cagri olarak kalsin */

static volatile int32_t yut_i;   /* derleyici kullanilmayan isi silmesin */
static volatile float yut_f;
static uint32_t s_en_uzun[2];

uint32_t cevrim_oku(void) { return (uint32_t)esp_cpu_get_cycle_count(); }

void cikarim_kaydet(int yol, uint32_t c)
{
    if (c > s_en_uzun[yol]) s_en_uzun[yol] = c;
}

uint32_t cikarim_en_uzun(int yol) { return s_en_uzun[yol]; }

/* ---------------- 1) Ters modeller: dogruluk ve cevrim ---------------- */
void olcum_model_raporu(void)
{
    enum { LR, MF, MD, MQ, MN, YOL };
    int n = mlp_sinama_sayisi();
    double hk[YOL] = {0}, hm[YOL] = {0};
    uint64_t ct[YOL] = {0};
    uint32_t cm[YOL] = {0};
    int ayni_c = 0, ayni_nn = 0;
    float en_fark_dsp = 0.0f;

    for (int i = 0; i < n; i++) {
        float x[3], u, y[YOL];
        int8_t beklenen, kod_c, kod_nn;
        uint32_t c[YOL];
        mlp_sinama_satiri(i, x, &u, &beklenen);

        uint32_t c0 = cevrim_oku(); y[LR] = lr_f32(x);
        uint32_t c1 = cevrim_oku(); y[MF] = mlp_f32(x);
        uint32_t c2 = cevrim_oku(); y[MD] = mlp_f32_dsp(x);
        uint32_t c3 = cevrim_oku(); y[MQ] = mlp_s8_c(x, &kod_c);
        uint32_t c4 = cevrim_oku(); y[MN] = mlp_s8_espnn(x, &kod_nn);
        uint32_t c5 = cevrim_oku();
        c[LR] = c1 - c0; c[MF] = c2 - c1; c[MD] = c3 - c2; c[MQ] = c4 - c3; c[MN] = c5 - c4;

        for (int k = 0; k < YOL; k++) {
            double e = (double)y[k] - (double)u;
            hk[k] += e * e;
            if (fabs(e) > hm[k]) hm[k] = fabs(e);
            ct[k] += c[k];
            if (c[k] > cm[k]) cm[k] = c[k];
        }
        if (fabsf(y[MD] - y[MF]) > en_fark_dsp) en_fark_dsp = fabsf(y[MD] - y[MF]);
        cikarim_kaydet(0, c[LR]);
        cikarim_kaydet(1, c[MD]);
        ayni_c += (kod_c == beklenen);
        ayni_nn += (kod_nn == kod_c);
    }

    static const char *ad[YOL] = {
        "Dogrusal regresyon (Hafta 1, saf C)",
        "MLP float (saf C)",
        "MLP float (ESP-DSP, PIE) *denetimde",
        "MLP int8 (saf C, Hafta 6)",
        "MLP int8 (ESP-NN)",
    };
    printf("\n== TERS MODELLER: sinama kumesi (%d satir, egitimde kullanilmayan kayitlar) ==\n", n);
    printf("%-38s %8s %8s %10s %10s\n", "model", "RMS", "en_buyuk", "ort_cevrim", "en_cok");
    for (int k = 0; k < YOL; k++) {
        printf("%-38s %8.4f %8.4f %10lu %10lu\n", ad[k], sqrt(hk[k] / n), hm[k],
               (unsigned long)(ct[k] / (uint64_t)n), (unsigned long)cm[k]);
    }
    printf("Hizlanma: MLP float saf C / ESP-DSP = %.2f | MLP int8 saf C / ESP-NN = %.2f\n",
           (double)ct[MF] / (double)ct[MD], (double)ct[MQ] / (double)ct[MN]);
    printf("ESP-DSP ile saf C float arasindaki en buyuk fark: %.2e\n", (double)en_fark_dsp);
    printf("int8 saf C kodu == egitim.py beklenen kodu : %d / %d\n", ayni_c, n);
    printf("ESP-NN (%s) kodu == int8 saf C kodu  : %d / %d%s\n", espnn_surum(), ayni_nn, n,
           ayni_nn == n ? "" : "  (Wokwi'de farkli: denetimde ESP-DSP yolu kullanilir)");
}

/* ---------------- 2) Ic carpim: saf C <-> ESP-DSP ---------------- */
#define N_EN_COK 256
static int16_t a16[N_EN_COK + 16] __attribute__((aligned(16)));
static int16_t b16[N_EN_COK + 16] __attribute__((aligned(16)));
static float af[N_EN_COK + 16] __attribute__((aligned(16)));
static float bf[N_EN_COK + 16] __attribute__((aligned(16)));

SAF static int32_t ic_carpim_s16_c(const int16_t *a, const int16_t *b, int n)
{
    int32_t t = 0;
    for (int i = 0; i < n; i++) t += (int32_t)a[i] * b[i];   /* t <- t + a_i b_i */
    return t;
}

SAF static float ic_carpim_f32_c(const float *a, const float *b, int n)
{
    float t = 0.0f;
    for (int i = 0; i < n; i++) t += a[i] * b[i];
    return t;
}

#define OLC(ifade) ({ uint32_t _c0 = cevrim_oku();                \
    for (int _r = 0; _r < TEKRAR; _r++) { ifade; }                \
    (cevrim_oku() - _c0) / TEKRAR; })

void olcum_mac_taramasi(void)
{
    /* Hafta 5 sinama vektorleri: a_i = (i mod 7) - 3, b_i = (i mod 5) - 2 */
    for (int i = 0; i < N_EN_COK; i++) {
        a16[i] = (int16_t)((i % 7) - 3);
        b16[i] = (int16_t)((i % 5) - 2);
        af[i] = a16[i];
        bf[i] = b16[i];
    }
    static const int boylar[] = {4, 8, 16, 32, 64, 128, 256};
    printf("\n== IC CARPIM: saf C <-> ESP-DSP (cevrim, %d tekrar ortalamasi) ==\n", TEKRAR);
    printf("%5s | %8s %8s %6s | %8s %8s %6s | %s\n", "n", "C_s16", "MAC16", "hiz",
           "C_f32", "PIE_f32", "hiz", "sonuc");
    for (unsigned k = 0; k < sizeof(boylar) / sizeof(boylar[0]); k++) {
        int n = boylar[k];
        int16_t r16 = 0;
        float rf = 0.0f;
        uint32_t c1 = OLC(yut_i = ic_carpim_s16_c(a16, b16, n));
        uint32_t c2 = OLC(dsps_dotprod_s16(a16, b16, &r16, n, 15); yut_i = r16);
        uint32_t c3 = OLC(yut_f = ic_carpim_f32_c(af, bf, n));
        uint32_t c4 = OLC(dsps_dotprod_f32(af, bf, &rf, n); yut_f = rf);
        int ayni = (ic_carpim_s16_c(a16, b16, n) == r16) &&
                   (fabsf(ic_carpim_f32_c(af, bf, n) - rf) < 1e-3f);
        printf("%5d | %8lu %8lu %6.2f | %8lu %8lu %6.2f | %s\n", n, (unsigned long)c1,
               (unsigned long)c2, (double)c1 / c2, (unsigned long)c3, (unsigned long)c4,
               (double)c3 / c4, ayni ? "ayni" : "FARKLI");
    }
    printf("(int16: dsps_dotprod_s16 -> _ae32, MAC16 komutlari; float: dsps_dotprod_f32 -> _aes3, PIE)\n");
}

/* ---------------- 3) Bellek ---------------- */
void olcum_bellek_raporu(void)
{
    printf("\n== BELLEK VE SURE ==\n");
    printf("Program (flash) boyutu      : %lu bayt (flash %lu bayt)\n",
           (unsigned long)program_boyutu(), (unsigned long)flash_boyutu());
    printf("Dahili RAM toplam / bos     : %u / %u bayt\n",
           (unsigned)heap_caps_get_total_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    printf("Dahili RAM en dusuk bos     : %u bayt\n",
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    printf("Gorev yigini en az bos      : %u bayt\n",
           (unsigned)uxTaskGetStackHighWaterMark(NULL));
    printf("Model dizileri: LR %u, MLP float %u, MLP int8 %u bayt\n", model_bayt_lr(),
           model_bayt_mlp_f32(), model_bayt_mlp_s8());
    printf("En uzun cikarim: LR %lu cevrim (%.2f us), MLP ESP-DSP %lu cevrim (%.2f us)\n",
           (unsigned long)cikarim_en_uzun(0), (double)cikarim_en_uzun(0) / CPU_MHZ,
           (unsigned long)cikarim_en_uzun(1), (double)cikarim_en_uzun(1) / CPU_MHZ);
}
