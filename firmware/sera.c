#include "sera.h"

#include <math.h>

static float sinirla01(float u)
{
    if (u < 0.0f) return 0.0f;
    if (u > 1.0f) return 1.0f;
    return u;
}

float sera_kalici(float u, float g, float td)
{
    float v = SERA_V0 + powf(sinirla01(u), SERA_P);
    return td + SERA_KG * g / (1.0f + SERA_KV * v);
}

void sera_baslat(sera_t *s, float T0, uint32_t tohum)
{
    s->T = T0;
    for (int i = 0; i <= SERA_GECIKME; i++) s->hat[i] = T0;
    s->bas = 0;
    s->tohum = tohum ? tohum : 1u;
}

float sera_gurultu(uint32_t *tohum)
{
    float t = 0.0f;
    for (int i = 0; i < 12; i++) {
        uint32_t x = *tohum;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        *tohum = x;
        t += (float)(x >> 8) * (1.0f / 16777216.0f);
    }
    return t - 6.0f;
}

float sera_olc(sera_t *s)
{
    return s->hat[s->bas] + SERA_SIGMA * sera_gurultu(&s->tohum);
}

void sera_adim(sera_t *s, float u, float g, float td)
{
    const float alfa = 1.0f - expf(-SERA_TS / SERA_TAU);
    s->T += alfa * (sera_kalici(u, g, td) - s->T);
    /* En eski olcumun yerine yenisini yaz, basi bir ilerlet. */
    s->hat[s->bas] = s->T;
    s->bas = (s->bas + 1) % (SERA_GECIKME + 1);
}
