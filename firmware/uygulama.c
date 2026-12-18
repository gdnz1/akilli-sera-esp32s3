/*
 * uygulama.c - Akilli sera: veri toplama, deney ve canli denetim
 *
 * Butonlar:
 *   Buton 1 kisa  : DENEY  - uc denetleyici ayni senaryoda art arda, olcutler
 *   Buton 1 uzun  : VERI   - tanilama deneyi, veri.csv (A parcasi)
 *   Buton 2 kisa  : canli modda denetleyiciyi degistir (PID -> PID+LR -> PID+MLP)
 *   Buton 2 uzun  : olcum raporlarini yeniden yaz
 *
 * Canli mod Ts = 100 ms'lik FreeRTOS periyodik dongusunde calisir (xTaskDelayUntil).
 * Butonlar 20 ms'de bir yoklanir, denetim her 5. turda calisir.
 */
#include "uygulama.h"

#include <math.h>
#include <stdio.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "denetim.h"
#include "donanim.h"
#include "mlp.h"
#include "olcum.h"
#include "sera.h"
#include "tanilama.h"

#define TUR_MS        20
#define DENETIM_BOLEN 5           /* 5 * 20 ms = 100 ms = SERA_TS */

/* ---------------- Ileri besleme (ters model) secimi ---------------- */
enum { DEN_PID = 0, DEN_PID_LR = 1, DEN_PID_MLP = 2, DEN_SAYI = 3 };
static const char *DEN_AD[DEN_SAYI] = {"PID", "PID+LR", "PID+MLP"};

static float ileri_besleme(int den, float r, float g, float td)
{
    if (den == DEN_PID) return 0.0f;
    float x[3] = {r, g, td};
    uint32_t c0 = cevrim_oku();
    float u = (den == DEN_PID_LR) ? lr_f32(x) : mlp_s8_espnn(x, NULL);
    cikarim_kaydet(den == DEN_PID_LR ? 0 : 1, cevrim_oku() - c0);
    if (u < 0.0f) u = 0.0f;
    if (u > 1.0f) u = 1.0f;
    return u;
}

/* ---------------- A: veri toplama (tanilama.c) ---------------- */
static void veri_topla(void)
{
    tani_satiri_t satir[TANI_N_SEVIYE];
    led_durum(1);
    printf("\n== VERI BASLADI ==\n");
    printf("# kayit,gunes,dis,pencere,ic,t63\n");
    for (int k = 0; k < TANI_N_KAYIT; k++) {
        tanilama_kaydi(k, satir);
        for (int sv = 0; sv < TANI_N_SEVIYE; sv++) {
            pencere_yaz(satir[sv].pencere);
            printf("%d,%.2f,%.1f,%.2f,%.3f,%.1f\n", satir[sv].kayit, satir[sv].gunes,
                   satir[sv].dis, satir[sv].pencere, satir[sv].ic, satir[sv].t63);
        }
        vTaskDelay(pdMS_TO_TICKS(20));                /* seri ekran yetissin */
    }
    printf("== VERI BITTI ==\n");
    led_durum(-1);
}

/* ---------------- Deney: uc denetleyici ayni senaryoda ----------------
 * Hafta 8'deki gibi kutu "kapali" baslar: pencere kapali, sera isinmis.
 * Uc hedef basamagi, sonra iki bozucu: gunes artar, dis hava sogur. */
typedef struct { float sure_s, r, g, td; } bolum_t;
#define N_BOLUM 5
static const bolum_t SENARYO[N_BOLUM] = {
    {30.0f, 22.0f, 0.70f, 16.0f},   /* 1: kapali seradan 22 C'ye        */
    {30.0f, 27.0f, 0.70f, 16.0f},   /* 2: hedef 27 C                     */
    {30.0f, 24.0f, 0.70f, 16.0f},   /* 3: hedef 24 C                     */
    {30.0f, 24.0f, 0.95f, 16.0f},   /* 4: bozucu - gunes birden artar    */
    {30.0f, 24.0f, 0.95f, 10.0f},   /* 5: bozucu - dis hava 6 C sogur    */
};
#define BOLUM_ORNEK 300
#define CSV_ARALIK  5               /* her 5. ornek (0,5 s) seri ekrana */

static void deney(void)
{
    static float rb[BOLUM_ORNEK], yb[BOLUM_ORNEK];
    float olc[DEN_SAYI][N_BOLUM][3];

    led_durum(1);
    printf("\n== DENEY BASLADI == Kp=%.4f Ki=%.4f Kd=%.4f Ts=%.1f s\n", model_kp(), model_ki(),
           model_kd(), SERA_TS);
    printf("# denetleyici,t,r,y,u,gunes,dis\n");
    for (int d = 0; d < DEN_SAYI; d++) {
        sera_t s;
        pid_durum_t p;
        sera_baslat(&s, sera_kalici(0.0f, SENARYO[0].g, SENARYO[0].td), 2026u);
        pid_baslat(&p, model_kp(), model_ki(), model_kd(), SERA_TS);
        float r_once = sera_kalici(0.0f, SENARYO[0].g, SENARYO[0].td);
        int k_top = 0;
        for (int b = 0; b < N_BOLUM; b++) {
            const bolum_t *bl = &SENARYO[b];
            for (int k = 0; k < BOLUM_ORNEK; k++, k_top++) {
                float y = sera_olc(&s);
                float uff = ileri_besleme(d, bl->r, bl->g, bl->td);
                float u = pid_adim(&p, bl->r, y, uff);
                pencere_yaz(u);
                sera_adim(&s, u, bl->g, bl->td);
                rb[k] = bl->r;
                yb[k] = y;
                if (k_top % CSV_ARALIK == 0)
                    printf("%d,%.1f,%.1f,%.3f,%.3f,%.2f,%.1f\n", d, k_top * SERA_TS, bl->r, y, u,
                           bl->g, bl->td);
            }
            olcut(rb, yb, BOLUM_ORNEK, r_once, 0.2f, SERA_TS, &olc[d][b][0], &olc[d][b][1],
                  &olc[d][b][2]);
            r_once = bl->r;
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }

    printf("\n== DENEY OLCUTLERI ==\n");
    printf("bolum: 1 kapali->22C | 2 ->27C | 3 ->24C | 4 gunes 0,70->0,95 | 5 dis 16->10C\n");
    printf("kalici_hata: son 50 olcumde r-y ortalamasi (C); yerlesme: %%2 bant (bozucuda +-0,2 C) (s); en_buyuk: |r-y| (C)\n");
    for (int d = 0; d < DEN_SAYI; d++) {
        for (int b = 0; b < N_BOLUM; b++) {
            printf("%-8s bolum %d: kalici_hata=%+.3f yerlesme=%5.1f en_buyuk=%.2f\n", DEN_AD[d],
                   b + 1, olc[d][b][0], olc[d][b][1], olc[d][b][2]);
        }
    }
    printf("== DENEY BITTI ==\n");
    led_durum(-1);
}

/* ---------------- Raporlar ---------------- */
static void raporlar(void)
{
    if (!model_hazir()) {
        printf("\nModel henuz egitilmedi (model.h yer tutucu). Buton 1'e uzun basip veri toplayin.\n");
        return;
    }
    olcum_model_raporu();
    olcum_mac_taramasi();
    olcum_bellek_raporu();
}

/* ---------------- Canli denetim ---------------- */
void sera_uygulama_calistir(void)
{
    donanim_baslat();
    printf("\n=== AKILLI SERA HAVALANDIRMASI (ESP32-S3) ===\n");
    printf("Buton1 kisa: deney | Buton1 uzun: veri toplama | Buton2 kisa: denetleyici | Buton2 uzun: rapor\n");
    raporlar();

    algilayici_t a;
    algilayici_oku(&a);
    sera_t s;
    sera_baslat(&s, sera_kalici(0.5f, a.gunes, a.dis), 7u);
    pid_durum_t p;
    pid_baslat(&p, model_kp(), model_ki(), model_kd(), SERA_TS);
    int den = model_hazir() ? DEN_PID_MLP : DEN_PID;
    float uff_once = 0.0f;
    uint32_t en_uzun_dongu = 0;
    int64_t t_once = 0, per_min = INT64_MAX, per_max = 0;

    TickType_t son_uyanma = xTaskGetTickCount();
    for (unsigned tur = 0;; tur++) {
        xTaskDelayUntil(&son_uyanma, pdMS_TO_TICKS(TUR_MS));

        buton_olay_t b1 = buton_yokla(PIN_BUTON_1);
        buton_olay_t b2 = buton_yokla(PIN_BUTON_2);
        if (b1 == BUTON_UZUN) { veri_topla(); son_uyanma = xTaskGetTickCount(); t_once = 0; continue; }
        if (b1 == BUTON_KISA && model_hazir()) { deney(); son_uyanma = xTaskGetTickCount(); t_once = 0; continue; }
        if (b2 == BUTON_UZUN) { raporlar(); son_uyanma = xTaskGetTickCount(); t_once = 0; continue; }
        if (b2 == BUTON_KISA && model_hazir()) {
            int yeni = (den + 1) % DEN_SAYI;
            /* Kesintisiz gecis: komut ziplamasin diye integrali ileri beslemenin
             * degisimi kadar kaydir. */
            float uff_yeni = ileri_besleme(yeni, a.hedef, a.gunes, a.dis);
            if (p.Ki > 0.0f) p.S += (uff_once - uff_yeni) / (p.Ki * p.Ts);
            den = yeni;
            printf(">> denetleyici: %s\n", DEN_AD[den]);
        }
        if (tur % DENETIM_BOLEN != 0) continue;

        /* --- bir denetim adimi: ADC okumasindan PWM yazimina --- */
        int64_t simdi = esp_timer_get_time();
        if (t_once) {
            int64_t per = simdi - t_once;
            if (per < per_min) per_min = per;
            if (per > per_max) per_max = per;
        }
        t_once = simdi;
        uint32_t c0 = cevrim_oku();
        algilayici_oku(&a);
        float y = sera_olc(&s);
        float uff = model_hazir() ? ileri_besleme(den, a.hedef, a.gunes, a.dis) : 0.0f;
        float u = model_hazir() ? pid_adim(&p, a.hedef, y, uff) : 0.5f;
        pencere_yaz(u);
        uint32_t c = cevrim_oku() - c0;
        if (c > en_uzun_dongu) en_uzun_dongu = c;
        uff_once = uff;
        sera_adim(&s, u, a.gunes, a.dis);

        float e = fabsf(y - a.hedef);
        led_durum(e < 0.3f ? 0 : (e < 1.0f ? 1 : 2));

        if ((tur / DENETIM_BOLEN) % 10 == 0) {   /* saniyede bir satir */
            printf("[%s] hedef=%.1fC ic=%.2fC pencere=%%%.0f | gunes=%.2f (%.0f lux) dis=%.1fC"
                   " | adim en uzun %.0f us, periyot %lld-%lld us\n",
                   DEN_AD[den], a.hedef, y, u * 100.0f, a.gunes, a.lux, a.dis,
                   (double)en_uzun_dongu / CPU_MHZ, per_min == INT64_MAX ? 0 : per_min, per_max);
        }
    }
}
