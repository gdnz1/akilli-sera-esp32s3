"""
kabul_sinamasi.py - Kartin C kodunu PC'de Python ikiziyle karsilastirir.

Kullanim (depo kokunden):
    python testler/kabul_sinamasi.py
(ESP-NN kaynagi yoksa derle.sh onu build/esp-nn altina indirir.)

K1  Sera modeli ve tanilama: C'nin urettigi veri, Python ikizinin verisiyle ayni
K2  PID adimi: C ve Python ayni komutu ve integrali verir
K3  Olcutler: kalici hata, yerlesme suresi ve en buyuk hata ayni
K4  Ters modeller: int8 saf C kodu == egitim.py kodu, ESP-NN (ANSI) == int8 saf C,
    ESP-DSP yolu == float yol; sinamada MLP hatasi dogrusal regresyonun en az 3 kati kucuk
K5  Veri: 40 kayit x 21 satir, egitim (1-32) ve sinama (33-40) kayitlari ortusmez
K6  Deney: her bolumde kalici hata < 0,05 C; bozucu bolumlerinde PID+MLP'nin
    en buyuk hatasi yalniz PID'ninkinin yarisindan kucuk
"""
import os
import re
import subprocess
import sys
from pathlib import Path

import numpy as np

KOK = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(KOK / "egitim"))
import egitim  # noqa: E402

# ------------------------------------------------------------ Python ikizi
TS, TAU, GECIKME = 0.1, 2.0, 5
KG, KV, V0, P, SIGMA = 30.0, 6.0, 0.1, 1.5, 0.01
ALFA = 1 - np.exp(np.float32(-TS / TAU))


def kalici(u, g, td):
    u = min(max(u, 0.0), 1.0)
    return td + KG * g / (1.0 + KV * (V0 + u ** P))


class Gurultu:
    """C'deki xorshift32 + 12 duzgun sayinin toplami - 6 ile ayni dizi."""

    def __init__(self, tohum):
        self.x = tohum or 1

    def __call__(self):
        t = 0.0
        for _ in range(12):
            x = self.x
            x ^= (x << 13) & 0xFFFFFFFF
            x ^= x >> 17
            x ^= (x << 5) & 0xFFFFFFFF
            self.x = x
            t += (x >> 8) / 16777216.0
        return t - 6.0


class Sera:
    def __init__(self, T0, tohum):
        self.T = T0
        self.hat = [T0] * (GECIKME + 1)
        self.bas = 0
        self.g = Gurultu(tohum)

    def olc(self):
        return self.hat[self.bas] + SIGMA * self.g()

    def adim(self, u, g, td):
        self.T += ALFA * (kalici(u, g, td) - self.T)
        self.hat[self.bas] = self.T
        self.bas = (self.bas + 1) % (GECIKME + 1)


def kosullar():
    metin = (KOK / "firmware" / "tanilama.c").read_text(encoding="utf-8")
    govde = metin[metin.index("KOSUL[TANI_N_KAYIT][2] = {"):]
    govde = govde[:govde.index("};")]
    return [(float(a), float(b)) for a, b in re.findall(r"\{([\d.]+)f,\s*([\d.]+)f\}", govde)]


def tanilama_py():
    satirlar = []
    for k, (g, td) in enumerate(kosullar()):
        s = Sera(kalici(0, g, td), 1000 + k)
        y_once = kalici(0, g, td)
        for sv in range(21):
            u = sv / 20
            y = []
            for _ in range(100):
                s.adim(u, g, td)
                y.append(s.olc())
            ort = float(np.mean(y[-20:]))
            satirlar.append((k + 1, g, td, u, ort))
            y_once = ort
    return np.array(satirlar)


def pid_py(Kp, Ki, Ts, dizi):
    S, cikis = 0.0, []
    for r, y, uff in dizi:
        e = y - r
        u_den = uff + Kp * e + Ki * Ts * (S + e)
        if 0 < u_den < 1 or (u_den >= 1 and e < 0) or (u_den <= 0 and e > 0):
            S += e
        cikis.append((min(max(uff + Kp * e + Ki * Ts * S, 0), 1), S))
    return cikis


def olcut_py(r, y, r_once, bant_sabit, Ts):
    e = r - y
    dr = abs(r[0] - r_once)
    bant = 0.02 * dr if dr > 1e-6 else bant_sabit
    disari = np.where(np.abs(e) > bant)[0]
    son = disari[-1] if len(disari) else -1
    yer = -1.0 if son == len(e) - 1 else (son + 1) * Ts
    return e[-50:].mean(), yer, np.abs(e).max()


# ------------------------------------------------------------ yardimcilar
def calistir(*arg):
    return subprocess.run([str(KOK / "testler" / "pc_test"), *arg], check=True,
                          capture_output=True, text=True).stdout


SONUC = []


def kontrol(ad, kosul, ayrinti=""):
    SONUC.append(kosul)
    print("[%s] %s %s" % ("GECTI" if kosul else "KALDI", ad, ayrinti))


def main():
    subprocess.run(["sh", str(KOK / "testler" / "derle.sh")], check=True)

    # K1 ---------------------------------------------------------------
    c_veri = np.array([list(map(float, s.split(","))) for s in calistir("veri").splitlines()
                       if s and not s.startswith("#")])
    py_veri = tanilama_py()
    fark = np.abs(c_veri[:, 4] - py_veri[:, 4]).max()
    kontrol("K1: tanilama C == Python ikizi", fark < 2e-3, "(en buyuk fark %.2e C)" % fark)

    # K2 ---------------------------------------------------------------
    dizi = [(24.0, 27.0 - 0.08 * k, 0.0 if k < 30 else 0.3) for k in range(60)]
    beklenen = pid_py(0.2, 0.1, 0.1, dizi)
    c_pid = [tuple(map(float, s.split(",")[1:])) for s in calistir("pid").splitlines()]
    fark = max(max(abs(a[0] - b[0]), abs(a[1] - b[1])) for a, b in zip(c_pid, beklenen))
    kontrol("K2: pid_adim C == Python", fark < 1e-4, "(en buyuk fark %.2e)" % fark)

    # K3 ---------------------------------------------------------------
    k = np.arange(300)
    y = 27.0 - 5.0 * np.exp(-k / 20.0) + np.where(k == 150, 0.5, 0.0)
    beklenen = olcut_py(np.full(300, 27.0), y, 22.0, 0.2, 0.1)
    c_olc = list(map(float, calistir("olcut").split(",")))
    fark = max(abs(a - b) for a, b in zip(c_olc, beklenen))
    kontrol("K3: olcut C == Python", fark < 1e-3, "(C: %s)" % c_olc)

    # K4 ---------------------------------------------------------------
    m = np.array([list(map(float, s.split(","))) for s in calistir("mlp").splitlines()])
    n = len(m)
    kontrol("K4a: int8 saf C kodu == egitim.py kodu", int((m[:, 5] == m[:, 7]).sum()) == n,
            "(%d/%d)" % ((m[:, 5] == m[:, 7]).sum(), n))
    kontrol("K4b: ESP-NN (ANSI) kodu == int8 saf C kodu", int((m[:, 6] == m[:, 5]).sum()) == n,
            "(%d/%d)" % ((m[:, 6] == m[:, 5]).sum(), n))
    D = egitim.veri_oku(KOK / "egitim" / "veri.csv")
    eg, sn = egitim.ayir(D)
    X = D[:, [4, 1, 2]]
    Z = (X - X[eg].mean(0)) / X[eg].std(0)
    rms = lambda e: float(np.sqrt((e ** 2).mean()))
    hata_lr, hata_mlp = rms(m[:, 1] - m[:, 8]), rms(m[:, 4] - m[:, 8])
    kontrol("K4c: sinamada MLP hatasi LR'nin en az 3 kati kucuk", hata_mlp * 3 < hata_lr,
            "(LR %.4f, MLP int8 %.4f)" % (hata_lr, hata_mlp))
    kontrol("K4d: sinama satir sayisi model.h ile ayni", n == int(sn.sum()), "(%d)" % n)
    fark = float(np.abs(m[:, 9] - m[:, 2]).max())
    kontrol("K4e: ESP-DSP yolu (PC'de duz C) == MLP float", fark < 1e-5, "(en buyuk fark %.1e)" % fark)

    # K5 ---------------------------------------------------------------
    k_eg, k_sn = set(D[eg, 0].astype(int)), set(D[sn, 0].astype(int))
    kontrol("K5: 40 kayit x 21 satir, kayit duzeyinde ayrim",
            len(D) == 840 and k_eg == set(range(1, 33)) and k_sn == set(range(33, 41)),
            "(%d satir, egitim %d kayit, sinama %d kayit)" % (len(D), len(k_eg), len(k_sn)))

    # K6 ---------------------------------------------------------------
    olc = {}
    for satir in calistir("deney").splitlines():
        a = re.match(r"(\S+)\s+bolum (\d): kalici_hata=([-+\d.]+) yerlesme=\s*([-\d.]+) en_buyuk=([\d.]+)", satir)
        if not a:
            continue
        olc[(a.group(1), int(a.group(2)))] = tuple(float(a.group(i)) for i in (3, 4, 5))
    kalici_iyi = all(abs(v[0]) < 0.05 for v in olc.values())
    bozucu_iyi = all(olc[("PID+MLP", b)][2] < 0.5 * olc[("PID", b)][2] for b in (4, 5))
    kontrol("K6a: tum bolumlerde |kalici hata| < 0,05 C", kalici_iyi)
    kontrol("K6b: bozucuda PID+MLP en buyuk hatasi < PID'nin yarisi", bozucu_iyi,
            "(gunes: %.2f vs %.2f, dis: %.2f vs %.2f)" % (
                olc[("PID+MLP", 4)][2], olc[("PID", 4)][2], olc[("PID+MLP", 5)][2], olc[("PID", 5)][2]))

    print("=== KALAN SINAMA: %d ===" % SONUC.count(False))
    return 0 if all(SONUC) else 1


if __name__ == "__main__":
    os.chdir(KOK)
    sys.exit(main())
