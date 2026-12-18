#include "mlp.h"

#include <math.h>
#include <string.h>

#include "esp_nn.h"
#ifdef ESP_PLATFORM
#include "esp_dsp.h"
#endif

#define MODEL_VERILERI
#include "model.h"

int model_hazir(void) { return MODEL_HAZIR; }

const char *espnn_surum(void)
{
#if defined(CONFIG_NN_OPTIMIZED) && defined(CONFIG_IDF_TARGET_ESP32S3)
    return "esp32s3";
#else
    return "ansi";
#endif
}

#if MODEL_HAZIR

/* ---------------- ortak: z-skoru ---------------- */
static void zskor(const float x[3], float z[3])
{
    for (int i = 0; i < N_GIRIS; i++) z[i] = (x[i] - GIRIS_ORT[i]) / GIRIS_SAP[i];
}

/* ---------------- Hafta 1: dogrusal regresyon ---------------- */
float lr_f32(const float x[3])
{
    float z[3];
    zskor(x, z);
    float t = LR_B;
    for (int i = 0; i < N_GIRIS; i++) t += LR_W[i] * z[i];
    return t;
}

/* ---------------- MLP, saf C float ---------------- */
static void katman_f32(const float *g, int n_g, const float *W, const float *b,
                       float *c, int n_c, int relu)
{
    for (int j = 0; j < n_c; j++) {
        float t = b[j];
        for (int i = 0; i < n_g; i++) t += W[j * n_g + i] * g[i];   /* carp-topla */
        c[j] = (relu && t < 0.0f) ? 0.0f : t;
    }
}

float mlp_f32(const float x[3])
{
    float z[N_GIRIS], h1[N_GIZLI1], h2[N_GIZLI2], y;
    zskor(x, z);
    katman_f32(z, N_GIRIS, W1F, B1F, h1, N_GIZLI1, 1);
    katman_f32(h1, N_GIZLI1, W2F, B2F, h2, N_GIZLI2, 1);
    katman_f32(h2, N_GIZLI2, W3F, B3F, &y, 1, 0);
    return y;
}

/* ---------------- MLP, float, ESP-DSP ile ----------------
 * Her noronun toplami bir ic carpimdir: dsps_dotprod_f32. ESP32-S3'te bu ad
 * _aes3 surumune gider: dizi 16 bayta hizali ve uzunluk 4'un katiysa dort float
 * tek PIE komutuyla yuklenir (Hafta 5). Bu yuzden 1. katman 3'ten 4'e doldurulur. */
static float s_z4[4] __attribute__((aligned(16)));
static float s_g1[N_GIZLI1] __attribute__((aligned(16)));
static float s_g2[N_GIZLI2] __attribute__((aligned(16)));

static void ic_carpim_f32(const float *a, const float *b, float *t, int n)
{
#ifdef ESP_PLATFORM
    dsps_dotprod_f32(a, b, t, n);
#else
    float s = 0.0f;                      /* PC: ayni hesap duz C ile */
    for (int i = 0; i < n; i++) s += a[i] * b[i];
    *t = s;
#endif
}

float mlp_f32_dsp(const float x[3])
{
    float t;
    zskor(x, s_z4);
    s_z4[3] = 0.0f;
    for (int j = 0; j < N_GIZLI1; j++) {
        ic_carpim_f32(&W1F4[j * 4], s_z4, &t, 4);
        t += B1F[j];
        s_g1[j] = t > 0.0f ? t : 0.0f;
    }
    for (int j = 0; j < N_GIZLI2; j++) {
        ic_carpim_f32(&W2F[j * N_GIZLI1], s_g1, &t, N_GIZLI1);
        t += B2F[j];
        s_g2[j] = t > 0.0f ? t : 0.0f;
    }
    ic_carpim_f32(W3F, s_g2, &t, N_GIZLI2);
    return t + B3F[0];
}

/* ---------------- int8 ortak adimlar ---------------- */
/* Tamponlar hizali ve fazladan 32 bayt: ESP-NN'in vektor yuklemeleri sonu
 * gecerek okuyabilir (yalniz okuma). */
static int8_t s_xq[32] __attribute__((aligned(16)));
static int8_t s_h1[N_GIZLI1 + 32] __attribute__((aligned(16)));
static int8_t s_h2[N_GIZLI2 + 32] __attribute__((aligned(16)));
static int8_t s_y[16] __attribute__((aligned(16)));

static void giris_nicemle(const float x[3], int8_t *q)
{
    float z[N_GIRIS];
    zskor(x, z);
    for (int i = 0; i < N_GIRIS; i++) {
        float v = roundf(z[i] / GIRIS_S) + (float)GIRIS_Z;   /* q = yuvarla(r/S) + Z */
        if (v < -128.0f) v = -128.0f;
        if (v > 127.0f) v = 127.0f;
        q[i] = (int8_t)v;
    }
}

static float cikis_geri(int8_t q) { return CIKIS_S * (float)((int32_t)q - CIKIS_Z); }

/* ---------------- MLP, saf C int8 ----------------
 * Yeniden olcekleme adimlari ESP-NN'in common_functions.h'deki islevleriyle
 * ayni yuvarlamayi yapar, bu yuzden sonuc bit bit ayni cikar. */
static int32_t yuksek_carp(int32_t a, int32_t b)
{
    if (a == INT32_MIN && b == INT32_MIN) return INT32_MAX;
    int64_t ab = (int64_t)a * (int64_t)b;
    int64_t itme = ((a < 0) != (b < 0)) ? (1 - (1LL << 30)) : (1LL << 30);
    ab += itme;
    int32_t isaret = (int32_t)(ab >> 63);
    int32_t ekle = isaret & 0x7fffffff;
    return (int32_t)((ab + ekle) >> 31);
}

static int32_t iki_kuvvetine_bol(int32_t v, int32_t us)
{
    int32_t maske = (1 << us) - 1;
    int32_t kalan = v & maske;
    int32_t sonuc = v >> us;
    int32_t esik = (maske >> 1) + (sonuc < 0);
    if (kalan > esik) sonuc += 1;
    return sonuc;
}

static int32_t olcekle(int32_t x, int32_t carpan, int32_t kaydir)
{
    int32_t sol = kaydir > 0 ? kaydir : 0;
    int32_t sag = kaydir > 0 ? 0 : -kaydir;
    return iki_kuvvetine_bol(yuksek_carp(x * (1 << sol), carpan), sag);
}

static void katman_s8(const int8_t *g, int32_t g_ofset, int n_g, const int8_t *W,
                      const int32_t *b, int8_t *c, int n_c, int32_t c_ofset,
                      int32_t carpan, int32_t kaydir, int32_t alt)
{
    for (int j = 0; j < n_c; j++) {
        int32_t t = 0;
        for (int i = 0; i < n_g; i++)
            t += (int32_t)W[j * n_g + i] * ((int32_t)g[i] + g_ofset);   /* int32 toplam */
        t += b[j];
        t = olcekle(t, carpan, kaydir) + c_ofset;
        if (t < alt) t = alt;          /* gizli katmanda ReLU: Z'nin altini kirp */
        if (t > 127) t = 127;
        c[j] = (int8_t)t;
    }
}

float mlp_s8_c(const float x[3], int8_t *kod)
{
    giris_nicemle(x, s_xq);
    katman_s8(s_xq, -GIRIS_Z, N_GIRIS, W1Q, B1Q, s_h1, N_GIZLI1, GIZLI1_Z, K1_CARPAN, K1_KAYDIR, GIZLI1_Z);
    katman_s8(s_h1, -GIZLI1_Z, N_GIZLI1, W2Q, B2Q, s_h2, N_GIZLI2, GIZLI2_Z, K2_CARPAN, K2_KAYDIR, GIZLI2_Z);
    katman_s8(s_h2, -GIZLI2_Z, N_GIZLI2, W3Q, B3Q, s_y, 1, CIKIS_Z, K3_CARPAN, K3_KAYDIR, -128);
    if (kod) *kod = s_y[0];
    return cikis_geri(s_y[0]);
}

/* ---------------- MLP, ESP-NN ----------------
 * Ayni katmanlar, ayni parametreler. Genel ad (esp_nn_fully_connected_s8)
 * ESP32-S3'te CONFIG_NN_OPTIMIZED ile _esp32s3 surumune cevrilir. */
float mlp_s8_espnn(const float x[3], int8_t *kod)
{
    giris_nicemle(x, s_xq);
    esp_nn_fully_connected_s8(s_xq, -GIRIS_Z, N_GIRIS, W1Q, 0, B1Q, s_h1, N_GIZLI1,
                              GIZLI1_Z, K1_KAYDIR, K1_CARPAN, GIZLI1_Z, 127);
    esp_nn_fully_connected_s8(s_h1, -GIZLI1_Z, N_GIZLI1, W2Q, 0, B2Q, s_h2, N_GIZLI2,
                              GIZLI2_Z, K2_KAYDIR, K2_CARPAN, GIZLI2_Z, 127);
    esp_nn_fully_connected_s8(s_h2, -GIZLI2_Z, N_GIZLI2, W3Q, 0, B3Q, s_y, 1,
                              CIKIS_Z, K3_KAYDIR, K3_CARPAN, -128, 127);
    if (kod) *kod = s_y[0];
    return cikis_geri(s_y[0]);
}

int mlp_sinama_sayisi(void) { return N_SINAMA; }

void mlp_sinama_satiri(int i, float x[3], float *u, int8_t *beklenen_kod)
{
    memcpy(x, SINAMA_X[i], sizeof(float) * 3);
    *u = SINAMA_U[i];
    *beklenen_kod = SINAMA_KOD[i];
}

float model_kp(void) { return PID_KP; }
float model_ki(void) { return PID_KI; }
float model_kd(void) { return PID_KD; }

unsigned model_bayt_lr(void) { return sizeof(LR_W) + sizeof(float) + sizeof(GIRIS_ORT) + sizeof(GIRIS_SAP); }
unsigned model_bayt_mlp_f32(void)
{
    return sizeof(float) * (N_GIZLI1 * N_GIRIS + N_GIZLI1 + N_GIZLI2 * N_GIZLI1 + N_GIZLI2 + N_GIZLI2 + 1);
}
unsigned model_bayt_mlp_s8(void)
{
    return (N_GIZLI1 * N_GIRIS + N_GIZLI2 * N_GIZLI1 + N_GIZLI2) +
           sizeof(int32_t) * (N_GIZLI1 + N_GIZLI2 + 1);
}

#else  /* model henuz egitilmedi: yalniz veri toplama calisir */

float lr_f32(const float x[3]) { (void)x; return 0.0f; }
float mlp_f32(const float x[3]) { (void)x; return 0.0f; }
float mlp_f32_dsp(const float x[3]) { (void)x; return 0.0f; }
float mlp_s8_c(const float x[3], int8_t *kod) { (void)x; if (kod) *kod = 0; return 0.0f; }
float mlp_s8_espnn(const float x[3], int8_t *kod) { (void)x; if (kod) *kod = 0; return 0.0f; }
int mlp_sinama_sayisi(void) { return 0; }
void mlp_sinama_satiri(int i, float x[3], float *u, int8_t *k) { (void)i; (void)x; *u = 0; *k = 0; }
float model_kp(void) { return 0.0f; }
float model_ki(void) { return 0.0f; }
float model_kd(void) { return 0.0f; }
unsigned model_bayt_lr(void) { return 0; }
unsigned model_bayt_mlp_f32(void) { return 0; }
unsigned model_bayt_mlp_s8(void) { return 0; }

#endif
