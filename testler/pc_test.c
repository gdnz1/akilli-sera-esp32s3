/*
 * pc_test.c - Kartin donanimsiz C dosyalarini PC'de calistirir.
 *
 *   ./pc_test veri    : tanilama verisini kartla ayni bicimde yazar
 *   ./pc_test mlp     : sinama kumesinde dort ters modelin ciktisini yazar
 *   ./pc_test pid     : sabit bir girdi dizisinde pid_adim ciktilarini yazar
 *   ./pc_test olcut   : olcut() islevinin sabit bir ornekteki sonucu
 *   ./pc_test deney   : kartin deney senaryosu (uc denetleyici) ve olcutler
 *
 * ESP-NN'in ANSI C kaynagiyla derlenir; kartta ayni genel ad _esp32s3'e gider.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "denetim.h"
#include "mlp.h"
#include "sera.h"
#include "tanilama.h"

static void veri(void)
{
    tani_satiri_t s[TANI_N_SEVIYE];
    printf("# kayit,gunes,dis,pencere,ic,t63\n");
    for (int k = 0; k < TANI_N_KAYIT; k++) {
        tanilama_kaydi(k, s);
        for (int i = 0; i < TANI_N_SEVIYE; i++)
            printf("%d,%.2f,%.1f,%.2f,%.3f,%.1f\n", s[i].kayit, s[i].gunes, s[i].dis,
                   s[i].pencere, s[i].ic, s[i].t63);
    }
}

static void mlp(void)
{
    for (int i = 0; i < mlp_sinama_sayisi(); i++) {
        float x[3], u;
        int8_t bek, k1, k2;
        mlp_sinama_satiri(i, x, &u, &bek);
        float a = lr_f32(x), b = mlp_f32(x), c = mlp_s8_c(x, &k1), d = mlp_s8_espnn(x, &k2);
        printf("%d,%.6f,%.6f,%.6f,%.6f,%d,%d,%d,%.6f,%.6f\n", i, a, b, c, d, k1, k2, bek, u,
               mlp_f32_dsp(x));
    }
}

static void pid(void)
{
    pid_durum_t p;
    pid_baslat(&p, 0.2f, 0.1f, 0.0f, 0.1f);
    for (int k = 0; k < 60; k++) {
        float r = 24.0f, y = 27.0f - 0.08f * k, uff = (k < 30) ? 0.0f : 0.3f;
        float u = pid_adim(&p, r, y, uff);
        printf("%d,%.6f,%.6f\n", k, u, p.S);
    }
}

static void olcut_test(void)
{
    float r[300], y[300];
    for (int k = 0; k < 300; k++) {
        r[k] = 27.0f;
        y[k] = 27.0f - 5.0f * expf(-k / 20.0f) + ((k == 150) ? 0.5f : 0.0f);
    }
    float a, b, c;
    olcut(r, y, 300, 22.0f, 0.2f, 0.1f, &a, &b, &c);
    printf("%.6f,%.6f,%.6f\n", a, b, c);
}

static void deney(void)
{
    static const float S[5][4] = {
        {30, 22, 0.70f, 16}, {30, 27, 0.70f, 16}, {30, 24, 0.70f, 16},
        {30, 24, 0.95f, 16}, {30, 24, 0.95f, 10},
    };
    static const char *ad[3] = {"PID", "PID+LR", "PID+MLP"};
    float rb[300], yb[300], o[3][5][3];
    for (int d = 0; d < 3; d++) {
        sera_t s;
        pid_durum_t p;
        sera_baslat(&s, sera_kalici(0, S[0][2], S[0][3]), 2026u);
        pid_baslat(&p, model_kp(), model_ki(), model_kd(), SERA_TS);
        float r_once = sera_kalici(0, S[0][2], S[0][3]);
        int k_top = 0;
        for (int b = 0; b < 5; b++) {
            for (int k = 0; k < 300; k++) {
                float y = sera_olc(&s);
                float x[3] = {S[b][1], S[b][2], S[b][3]};
                float uff = d == 0 ? 0.0f : (d == 1 ? lr_f32(x) : mlp_f32_dsp(x));
                uff = uff < 0 ? 0 : (uff > 1 ? 1 : uff);
                float u = pid_adim(&p, S[b][1], y, uff);
                sera_adim(&s, u, S[b][2], S[b][3]);
                rb[k] = S[b][1];
                yb[k] = y;
                if (k_top % 5 == 0)       /* kartla ayni bicim (uygulama.c) */
                    printf("%d,%.1f,%.1f,%.3f,%.3f,%.2f,%.1f\n", d, k_top * SERA_TS, S[b][1], y, u,
                           S[b][2], S[b][3]);
                k_top++;
            }
            olcut(rb, yb, 300, r_once, 0.2f, SERA_TS, &o[d][b][0], &o[d][b][1], &o[d][b][2]);
            r_once = S[b][1];
        }
    }
    for (int d = 0; d < 3; d++)
        for (int b = 0; b < 5; b++)
            printf("%-8s bolum %d: kalici_hata=%+.3f yerlesme=%5.1f en_buyuk=%.2f\n", ad[d], b + 1,
                   o[d][b][0], o[d][b][1], o[d][b][2]);
}

int main(int argc, char **argv)
{
    const char *k = argc > 1 ? argv[1] : "";
    if (!strcmp(k, "veri")) veri();
    else if (!strcmp(k, "mlp")) mlp();
    else if (!strcmp(k, "pid")) pid();
    else if (!strcmp(k, "olcut")) olcut_test();
    else if (!strcmp(k, "deney")) deney();
    else { fprintf(stderr, "kullanim: pc_test veri|mlp|pid|olcut|deney\n"); return 1; }
    return 0;
}
