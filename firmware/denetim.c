#include "denetim.h"

#include <math.h>

void pid_baslat(pid_durum_t *p, float Kp, float Ki, float Kd, float Ts)
{
    p->Kp = Kp;
    p->Ki = Ki;
    p->Kd = Kd;
    p->Ts = Ts;
    p->S = 0.0f;
    p->e_once = 0.0f;
}

static float sinirla01(float u)
{
    if (u < 0.0f) return 0.0f;
    if (u > 1.0f) return 1.0f;
    return u;
}

float pid_adim(pid_durum_t *p, float r, float y, float uff)
{
    float e = y - r;                                /* ters etkili: sicaksa ac */
    float d = p->Kd * (e - p->e_once) / p->Ts;
    float u_deneme = uff + p->Kp * e + p->Ki * p->Ts * (p->S + e) + d;

    /* Integral yalniz komut sinirda degilse ya da hata komutu sinirdan
     * geri cekecek yondeyse toplanir. */
    if ((u_deneme > 0.0f && u_deneme < 1.0f) ||
        (u_deneme >= 1.0f && e < 0.0f) ||
        (u_deneme <= 0.0f && e > 0.0f)) {
        p->S += e;
    }
    p->e_once = e;
    return sinirla01(uff + p->Kp * e + p->Ki * p->Ts * p->S + d);
}

void olcut(const float *r, const float *y, int n, float r_once, float bant_sabit,
           float Ts, float *kalici_hata, float *yerlesme_s, float *en_buyuk)
{
    float dr = fabsf(r[0] - r_once);
    float bant = (dr > 1e-6f) ? 0.02f * dr : bant_sabit;

    int son = n < 50 ? n : 50;
    float t = 0.0f;
    for (int i = n - son; i < n; i++) t += r[i] - y[i];
    *kalici_hata = t / (float)son;

    int son_disari = -1;
    float m = 0.0f;
    for (int i = 0; i < n; i++) {
        float e = fabsf(r[i] - y[i]);
        if (e > bant) son_disari = i;
        if (e > m) m = e;
    }
    *en_buyuk = m;
    if (son_disari == n - 1) *yerlesme_s = -1.0f;            /* hic yerlesmedi */
    else *yerlesme_s = (float)(son_disari + 1) * Ts;          /* -1 + 1 = 0: hep bantta */
}
