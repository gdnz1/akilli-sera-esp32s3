"""
grafik.py - Sunum ve README için grafikler.

Kullanim (depo kokunden):  python sonuclar/grafik.py
Girdi: egitim/veri.csv, sonuclar/deney.txt, sonuclar/wokwi_acilis_raporu.txt
"""
import re
import sys
import tempfile
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

KOK = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(KOK / "egitim"))
import egitim  # noqa: E402

# Renkler: veri gorsellestirme referans paletinin ilk uc kategorik yuvasi
RENK = {"PID": "#257de0", "PID+LR": "#f47230", "PID+MLP": "#00b894"}
METIN, IKINCIL, IZGARA = "#191919", "#666666", "#e6e6e6"
AD = {0: "PID", 1: "PID+LR", 2: "PID+MLP"}

plt.rcParams.update({
    "font.size": 11, "axes.edgecolor": IKINCIL, "axes.labelcolor": METIN,
    "xtick.color": IKINCIL, "ytick.color": IKINCIL, "axes.spines.top": False,
    "axes.spines.right": False, "axes.grid": True, "grid.color": IZGARA,
    "grid.linewidth": 0.8, "legend.frameon": False, "figure.dpi": 150,
})


def deney_oku():
    satir = [s for s in (KOK / "sonuclar" / "deney.txt").read_text(encoding="utf-8").splitlines()
             if re.match(r"^\d,", s)]
    D = np.array([list(map(float, s.split(","))) for s in satir])
    return {AD[d]: D[D[:, 0] == d] for d in range(3)}


def kaydet(fig, ad):
    yol = KOK / "sonuclar" / ad
    fig.savefig(yol, bbox_inches="tight", facecolor="white")
    plt.close(fig)
    print("yazildi:", yol.relative_to(KOK))


def bolum_cizgileri(ax):
    for t in (30, 60, 90, 120):
        ax.axvline(t, color=IKINCIL, lw=0.8, ls=":")


def grafik_deney(D):
    fig, ax = plt.subplots(figsize=(10, 4.2))
    r = D["PID"]
    ax.step(r[:, 1], r[:, 2], where="post", color=IKINCIL, lw=1.5, ls="--", label="hedef r")
    for ad, d in D.items():
        ax.plot(d[:, 1], d[:, 3], color=RENK[ad], lw=2, label=ad)
    bolum_cizgileri(ax)
    for t, yazi in ((15, "kapalı sera\n→ 22 °C"), (45, "→ 27 °C"), (75, "→ 24 °C"),
                    (105, "güneş\n0,70 → 0,95"), (135, "dış hava\n16 → 10 °C")):
        ax.text(t, 30.2, yazi, ha="center", va="top", fontsize=9, color=IKINCIL)
    ax.set_xlim(0, 150)
    ax.set_ylim(20, 30.5)
    ax.set_xlabel("zaman (s)")
    ax.set_ylabel("iç sıcaklık y (°C)")
    ax.set_title("Kapalı çevrim deneyi: üç denetleyici aynı senaryoda", loc="left", color=METIN)
    ax.legend(loc="lower right", ncol=4)
    kaydet(fig, "deney_sicaklik.png")


def grafik_bozucu(D):
    fig, (a1, a2) = plt.subplots(2, 1, figsize=(10, 6), sharex=True)
    for ad, d in D.items():
        m = d[:, 1] >= 85
        a1.plot(d[m, 1], d[m, 3] - d[m, 2], color=RENK[ad], lw=2, label=ad)
        a2.plot(d[m, 1], 100 * d[m, 4], color=RENK[ad], lw=2, label=ad)
    for a in (a1, a2):
        a.axvline(90, color=IKINCIL, lw=0.8, ls=":")
        a.axvline(120, color=IKINCIL, lw=0.8, ls=":")
    a1.axhline(0, color=IKINCIL, lw=1)
    a1.set_ylabel("sapma y − r (°C)")
    a1.set_title("Bozucu etkiler: güneş artar (90 s), dış hava soğur (120 s)", loc="left", color=METIN)
    a1.legend(loc="upper right", ncol=3)
    olc = {}
    for satir in (KOK / "sonuclar" / "deney.txt").read_text(encoding="utf-8").splitlines():
        m = re.match(r"(\S+)\s+bolum (\d): .*en_buyuk=([\d.]+)", satir)
        if m:
            olc[(m.group(1), int(m.group(2)))] = float(m.group(3))
    a1.text(149, -1.95, "kartın ölçtüğü en büyük sapma\n(güneş / dış hava):\n" + "\n".join(
        "%s: %.2f / %.2f °C" % (ad, olc[(ad, 4)], olc[(ad, 5)]) for ad in D),
        fontsize=9, color=METIN, va="bottom", ha="right")
    a2.set_ylabel("pencere açıklığı u (%)")
    a2.set_xlabel("zaman (s)")
    a2.set_xlim(85, 150)
    kaydet(fig, "deney_bozucu.png")


def grafik_ters_model():
    with tempfile.TemporaryDirectory() as g:
        s = egitim.egit(KOK / "egitim" / "veri.csv", Path(g) / "model.h", sessiz=True)
    D, mu, sd = s["D"], s["mu"], s["sd"]
    lr_w, lr_b = s["lr"]
    kayitlar = [33, 35, 40]   # sinama kayitlari
    fig, axs = plt.subplots(1, 3, figsize=(12, 3.8), sharey=True)
    for ax, k in zip(axs, kayitlar):
        d = D[D[:, 0] == k]
        g, td = d[0, 1], d[0, 2]
        T = np.linspace(d[:, 4].min(), d[:, 4].max(), 120)
        Z = (np.c_[T, np.full_like(T, g), np.full_like(T, td)] - mu) / sd
        ax.plot(d[:, 4], d[:, 3], "o", ms=5, color=METIN, label="ölçülen (sınama)")
        ax.plot(T, Z @ lr_w + lr_b, color=RENK["PID+LR"], lw=2, label="doğrusal regresyon")
        ax.plot(T, egitim.mlp_ileri(s["W"], s["b"], Z), color=RENK["PID+MLP"], lw=2, label="MLP 3-16-16-1")
        ax.set_title("kayıt %d: G = %.2f, Td = %.0f °C" % (k, g, td), loc="left", fontsize=10, color=METIN)
        ax.set_xlabel("istenen iç sıcaklık (°C)")
        ax.set_ylim(-0.25, 1.15)
    axs[0].set_ylabel("gereken pencere açıklığı u")
    axs[0].legend(loc="upper right", fontsize=9)
    fig.suptitle("Ters model: istenen sıcaklık için pencere ne kadar açık olmalı?", x=0.01, y=1.04, ha="left", color=METIN)
    kaydet(fig, "ters_model.png")


def grafik_hizlanma():
    rapor = (KOK / "sonuclar" / "wokwi_acilis_raporu.txt").read_text(encoding="utf-8")
    satir = re.findall(r"^\s+(\d+) \|\s+(\d+)\s+(\d+)\s+([\d.]+) \|\s+(\d+)\s+(\d+)\s+([\d.]+)", rapor, re.M)
    A = np.array([[float(v) for v in s] for s in satir])
    fig, ax = plt.subplots(figsize=(7.5, 4))
    ax.plot(A[:, 0], A[:, 3], "-o", color="#257de0", lw=2, ms=8, label="int16: MAC16 (dsps_dotprod_s16)")
    ax.plot(A[:, 0], A[:, 6], "-o", color="#f47230", lw=2, ms=8, label="float: PIE (dsps_dotprod_f32)")
    for n, h in ((A[-1, 0], A[-1, 3]), (A[-1, 0], A[-1, 6])):
        ax.annotate("%.1fx" % h, (n, h), xytext=(6, 0), textcoords="offset points", va="center", color=METIN)
    ax.axhline(1, color=IKINCIL, lw=1, ls="--")
    ax.set_xscale("log", base=2)
    ax.set_xticks(A[:, 0])
    ax.set_xticklabels([str(int(n)) for n in A[:, 0]])
    ax.set_xlabel("vektör uzunluğu n")
    ax.set_ylabel("hızlanma (saf C / ESP-DSP)")
    ax.set_title("İç çarpım: Wokwi ESP32-S3'te ölçülen hızlanma", loc="left", color=METIN)
    ax.legend(loc="upper left")
    kaydet(fig, "ic_carpim_hizlanma.png")


if __name__ == "__main__":
    D = deney_oku()
    grafik_deney(D)
    grafik_bozucu(D)
    grafik_ters_model()
    grafik_hizlanma()
