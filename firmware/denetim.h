/*
 * denetim.h - PID adimi ve basari olcutleri (Hafta 8)
 *
 * Pencere ters etkilidir: acildikca sera sogur. Bu yuzden hata
 * e = y - r olarak alinir; sera hedeften sicaksa (e > 0) pencere acilir.
 *
 *     u[k] = uff + Kp*e[k] + Ki*Ts*S[k] + Kd*(e[k] - e[k-1])/Ts
 *
 * uff ileri besleme (ters model) komutudur: yalniz PID'de 0'dir.
 * Komut 0 ile 1 arasina sinirlanir; sinirdayken integral, hatayi
 * buyutecek yonde toplanmaz (integral sismesine karsi).
 *
 * Bu dosya donanim kullanmaz: PC'de derlenip Python ile karsilastirilabilir.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float Kp, Ki, Kd, Ts;
    float S;        /* hatalarin toplami (integral) */
    float e_once;   /* bir onceki hata (turev icin) */
} pid_durum_t;

void pid_baslat(pid_durum_t *p, float Kp, float Ki, float Kd, float Ts);

/* Bir denetim adimi: hedef r, olcum y, ileri besleme uff -> pencere komutu u. */
float pid_adim(pid_durum_t *p, float r, float y, float uff);

/*
 * Bir hedef bolumunun olcutleri (Hafta 8 tanimlari):
 *  kalici_hata : son 50 olcumde (r - y)'nin ortalamasi (C)
 *  yerlesme_s  : |r - y| banda girip bir daha cikmadigi an (s); hic yerlesmezse -1
 *  en_buyuk    : bolumdeki en buyuk |r - y| (C)
 * Bant: hedef degistiyse degisimin %2'si, degismediyse (bozucu bolumu) bant_sabit.
 */
void olcut(const float *r, const float *y, int n, float r_once, float bant_sabit,
           float Ts, float *kalici_hata, float *yerlesme_s, float *en_buyuk);

#ifdef __cplusplus
}
#endif
