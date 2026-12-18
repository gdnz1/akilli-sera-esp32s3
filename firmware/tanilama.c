#include "tanilama.h"

#include <math.h>

#include "sera.h"

/* Kosullar izgarasi: gunes {0,3 ... 1,0} x dis {6, 10, 14, 18, 22} C.
 * Ilk 32 kayit egitim (karisik sirada), son 8 kayit sinama: izgaranin ic
 * noktalarindan secildi, boylece sinama dis-degerleme (extrapolation) olmaz. */
static const float KOSUL[TANI_N_KAYIT][2] = {
    {0.60f, 6.0f},  {0.30f, 6.0f},  {0.50f, 6.0f},  {0.70f, 22.0f}, {0.30f, 22.0f},
    {0.40f, 10.0f}, {0.50f, 18.0f}, {0.80f, 6.0f},  {1.00f, 14.0f}, {0.70f, 18.0f},
    {1.00f, 22.0f}, {0.40f, 22.0f}, {0.80f, 22.0f}, {0.90f, 6.0f},  {1.00f, 6.0f},
    {0.80f, 14.0f}, {0.30f, 18.0f}, {0.90f, 22.0f}, {0.50f, 10.0f}, {1.00f, 10.0f},
    {0.50f, 22.0f}, {0.70f, 6.0f},  {0.70f, 10.0f}, {0.60f, 22.0f}, {0.30f, 14.0f},
    {0.40f, 6.0f},  {0.40f, 18.0f}, {0.40f, 14.0f}, {0.30f, 10.0f}, {0.90f, 18.0f},
    {1.00f, 18.0f}, {0.60f, 10.0f},
    /* sinama: kayit 33-40 */
    {0.90f, 10.0f}, {0.90f, 14.0f}, {0.50f, 14.0f}, {0.80f, 10.0f}, {0.80f, 18.0f},
    {0.60f, 14.0f}, {0.60f, 18.0f}, {0.70f, 14.0f},
};

void tanilama_kaydi(int k, tani_satiri_t satir[TANI_N_SEVIYE])
{
    static float y[TANI_TUT];
    float g = KOSUL[k][0], td = KOSUL[k][1];
    sera_t s;
    sera_baslat(&s, sera_kalici(0.0f, g, td), 1000u + (unsigned)k);
    float y_once = sera_kalici(0.0f, g, td);

    for (int sv = 0; sv < TANI_N_SEVIYE; sv++) {
        float u = (float)sv / (float)(TANI_N_SEVIYE - 1);
        for (int i = 0; i < TANI_TUT; i++) {
            sera_adim(&s, u, g, td);
            y[i] = sera_olc(&s);
        }
        float ort = 0.0f;
        for (int i = TANI_TUT - TANI_SON; i < TANI_TUT; i++) ort += y[i];
        ort /= (float)TANI_SON;

        float t63 = -1.0f;                      /* basamak cok kucukse -1 */
        float fark = ort - y_once;
        if (fabsf(fark) > 0.05f) {
            float esik = y_once + 0.632f * fark;
            for (int i = 0; i < TANI_TUT; i++) {
                if ((fark > 0.0f && y[i] >= esik) || (fark < 0.0f && y[i] <= esik)) {
                    t63 = (float)(i + 1) * SERA_TS;
                    break;
                }
            }
        }
        satir[sv].kayit = k + 1;
        satir[sv].gunes = g;
        satir[sv].dis = td;
        satir[sv].pencere = u;
        satir[sv].ic = ort;
        satir[sv].t63 = t63;
        y_once = ort;
    }
}
