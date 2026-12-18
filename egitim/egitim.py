"""
egitim.py - B parcasi (PC): ters modelleri egitir, nicemler, PID kazanclarini
bulur ve kartin derleyecegi model.h dosyasini yazar.

Kullanim:
    python egitim.py veri.csv ../firmware/model.h

Adimlar
 1. veri.csv'yi okur. Kayit 1-32 egitim, 33-40 sinama (kayit duzeyinde ayrim).
 2. Ters model girdisi x = (ic sicaklik, gunes, dis sicaklik), cikisi u = pencere.
    Girdiler egitim kumesinin ortalama ve sapmasiyla z-skoruna cevrilir.
 3. Hafta 1: dogrusal regresyon (en kucuk kareler).
 4. Hafta 6: MLP 3-16-16-1, ReLU, numpy ile gradyan inisi (Adam).
 5. Hafta 6: int8 nicemleme, r = S (q - Z). Agirliklar simetrik (Z = 0),
    gizli katmanlar 0 ile en buyuk deger arasi (Z = -128), carpan ve kaydirma
    ESP-NN'in bekledigi bicimde. int8 cikarim ESP-NN ile bit bit ayni yapilir.
 6. Hafta 8: en dik basamaktan K ve t63, kazanc kurali Kp = tau/(K*tau_c), Ki = Kp/tau.
 7. model.h ve egitim_sonuclari.json yazilir.
"""
import json
import math
import sys
from pathlib import Path

import numpy as np

N_EGITIM_KAYIT = 32       # kayit 1-32 egitim, 33-40 sinama
GIZLI = (16, 16)
TAU_C = 0.5               # istenen cevrim hizi (s)
TOHUM = 0


# ------------------------------------------------------------------ veri
def veri_oku(yol):
    satirlar = []
    for satir in Path(yol).read_text(encoding="utf-8").splitlines():
        satir = satir.strip()
        if not satir or satir.startswith("#") or satir.startswith("="):
            continue
        parca = satir.split(",")
        if len(parca) != 6:
            continue
        satirlar.append([float(p) for p in parca])
    D = np.array(satirlar)
    if D.size == 0:
        raise ValueError("veri.csv bos ya da bicimi yanlis")
    return D   # kayit, gunes, dis, pencere, ic, t63


def ayir(D):
    egitim = D[:, 0] <= N_EGITIM_KAYIT
    return egitim, ~egitim


# ------------------------------------------------------------------ modeller
def lr_egit(Z, y):
    A = np.c_[Z, np.ones(len(Z))]
    w, *_ = np.linalg.lstsq(A, y, rcond=None)
    return w[:-1], w[-1]


def mlp_egit(Z, y, gizli=GIZLI, epok=6000, ogrenme=0.01, l2=1e-4, tohum=TOHUM):
    rng = np.random.default_rng(tohum)
    boy = [Z.shape[1], *gizli, 1]
    W = [rng.normal(0, math.sqrt(2 / boy[i]), (boy[i + 1], boy[i])) for i in range(len(boy) - 1)]
    b = [np.zeros(boy[i + 1]) for i in range(len(boy) - 1)]
    mom = [np.zeros_like(p) for p in W + b]
    kare = [np.zeros_like(p) for p in W + b]
    Y = y.reshape(-1, 1)
    for t in range(1, epok + 1):
        a = [Z]
        for i in range(len(W)):
            z = a[-1] @ W[i].T + b[i]
            a.append(np.maximum(z, 0) if i < len(W) - 1 else z)
        d = 2 * (a[-1] - Y) / len(Z)
        grad_W, grad_b = [None] * len(W), [None] * len(W)
        for i in reversed(range(len(W))):
            grad_W[i] = d.T @ a[i] + l2 * W[i]
            grad_b[i] = d.sum(0)
            if i > 0:
                d = (d @ W[i]) * (a[i] > 0)
        for j, (p, g) in enumerate(zip(W + b, grad_W + grad_b)):
            mom[j] = 0.9 * mom[j] + 0.1 * g
            kare[j] = 0.999 * kare[j] + 0.001 * g * g
            p -= ogrenme * (mom[j] / (1 - 0.9 ** t)) / (np.sqrt(kare[j] / (1 - 0.999 ** t)) + 1e-8)
    return W, b


def mlp_ileri(W, b, Z, ara=False):
    a = Z
    aralar = []
    for i in range(len(W)):
        a = a @ W[i].T + b[i]
        if i < len(W) - 1:
            a = np.maximum(a, 0)
            aralar.append(a)
    return (a[:, 0], aralar) if ara else a[:, 0]


# ------------------------------------------------------------------ int8 (ESP-NN ile ayni)
INT32_MIN, INT32_MAX = -(2 ** 31), 2 ** 31 - 1


def carpan_kaydir(M):
    """M = carpan/2^31 * 2^kaydir, carpan [2^30, 2^31) araliginda (ESP-NN/TFLite bicimi)."""
    if M <= 0:
        return 0, 0
    f, e = math.frexp(M)          # M = f * 2^e, f [0.5, 1)
    carpan = int(round(f * (1 << 31)))
    if carpan == (1 << 31):
        carpan //= 2
        e += 1
    return carpan, e


def yuksek_carp(a, b):
    if a == INT32_MIN and b == INT32_MIN:
        return INT32_MAX
    ab = a * b + ((1 - (1 << 30)) if ((a < 0) != (b < 0)) else (1 << 30))
    if ab < 0:
        ab += (1 << 31) - 1
    return ab >> 31


def iki_kuvvetine_bol(v, us):
    maske = (1 << us) - 1
    kalan = v & maske
    sonuc = v >> us
    esik = (maske >> 1) + (1 if sonuc < 0 else 0)
    return sonuc + 1 if kalan > esik else sonuc


def olcekle(x, carpan, kaydir):
    sol = kaydir if kaydir > 0 else 0
    sag = 0 if kaydir > 0 else -kaydir
    return iki_kuvvetine_bol(yuksek_carp(x * (1 << sol), carpan), sag)


def katman_s8(g, g_ofset, Wq, bq, c_ofset, carpan, kaydir, alt):
    cikis = []
    for j in range(Wq.shape[0]):
        t = int(sum(int(Wq[j, i]) * (int(g[i]) + g_ofset) for i in range(Wq.shape[1])))
        t += int(bq[j])
        t = olcekle(t, carpan, kaydir) + c_ofset
        cikis.append(max(alt, min(127, t)))
    return cikis


def nicemle(W, b, Zg, egitim_Z):
    """Hafta 6 nicemlemesi. Zg: z-skorlu egitim girdileri (aralik icin)."""
    q = {}
    # giris: asimetrik, egitim araligindan
    gmin, gmax = float(egitim_Z.min()), float(egitim_Z.max())
    S_g = (gmax - gmin) / 255.0
    Z_g = int(round(-128 - gmin / S_g))
    q["GIRIS_S"], q["GIRIS_Z"] = S_g, Z_g
    # ara katman araliklari float agdan
    y_f, aralar = mlp_ileri(W, b, Zg, ara=True)
    olcek_g = S_g
    katman_ad = ["1", "2", "3"]
    for i in range(len(W)):
        S_w = float(np.abs(W[i]).max()) / 127.0
        Wq = np.clip(np.round(W[i] / S_w), -127, 127).astype(np.int8)
        bq = np.round(b[i] / (olcek_g * S_w)).astype(np.int64)
        if i < len(W) - 1:
            S_c = float(aralar[i].max()) / 255.0
            Z_c = -128
        else:
            cmin, cmax = float(y_f.min()) - 0.05, float(y_f.max()) + 0.05
            S_c = (cmax - cmin) / 255.0
            Z_c = int(round(-128 - cmin / S_c))
        carpan, kaydir = carpan_kaydir(olcek_g * S_w / S_c)
        k = katman_ad[i]
        q["W%sQ" % k], q["B%sQ" % k] = Wq, bq
        q["S_W%s" % k] = S_w
        q["K%s" % k] = (carpan, kaydir)
        q["C%s" % k] = (S_c, Z_c)
        olcek_g = S_c
    return q


def mlp_s8(q, z):
    g = np.clip(np.round(z / q["GIRIS_S"]) + q["GIRIS_Z"], -128, 127).astype(int)
    Zg = q["GIRIS_Z"]
    h1 = katman_s8(g, -Zg, q["W1Q"], q["B1Q"], q["C1"][1], *q["K1"], q["C1"][1])
    h2 = katman_s8(h1, -q["C1"][1], q["W2Q"], q["B2Q"], q["C2"][1], *q["K2"], q["C2"][1])
    y = katman_s8(h2, -q["C2"][1], q["W3Q"], q["B3Q"], q["C3"][1], *q["K3"], -128)
    kod = y[0]
    return q["C3"][0] * (kod - q["C3"][1]), kod


# ------------------------------------------------------------------ Hafta 8: kazanclar
def kazanclar(D, egitim):
    """En dik basamak (|dT/du| en buyuk) ve o basamagin t63'u."""
    en = (0.0, None)
    for k in np.unique(D[egitim, 0]):
        s = D[D[:, 0] == k]
        for i in range(1, len(s)):
            egim = abs((s[i, 4] - s[i - 1, 4]) / (s[i, 3] - s[i - 1, 3]))
            if egim > en[0] and s[i, 5] > 0:
                en = (egim, s[i])
    K, satir = en
    tau = float(satir[5])
    Kp = tau / (K * TAU_C)
    Ki = Kp / tau
    return K, tau, Kp, Ki, satir


# ------------------------------------------------------------------ model.h
def fsay(v, basamak=8):
    """C float sabiti: cok kucuk degerler 0, tam sayilara '.0' eklenir."""
    v = float(v)
    if abs(v) < 1e-30:
        v = 0.0
    s = "%.*g" % (basamak, v)
    if not any(c in s for c in ".en"):
        s += ".0"
    return s + "f"


def c_dizi(ad, tip, dizi, hizali=False, ek=0, bicim="f"):
    dizi = np.asarray(dizi).ravel()
    deger = [fsay(v) if bicim == "f" else ("%d" % v) for v in dizi]
    deger += ["0"] * ek
    hiza = " __attribute__((aligned(16)))" if hizali else ""
    satirlar = [", ".join(deger[i:i + 8]) for i in range(0, len(deger), 8)]
    return "static const %s %s[%d]%s = {\n    %s\n};\n" % (
        tip, ad, len(deger), hiza, ",\n    ".join(satirlar))


def model_h_yaz(yol, mu, sd, lr_w, lr_b, W, b, q, kaz, Xs, Us, kodlar, ozet):
    K, tau, Kp, Ki, _ = kaz
    h = []
    h.append("/*\n * model.h - egitim/egitim.py tarafindan yazildi, elle degistirmeyin.\n *\n")
    for satir in ozet:
        h.append(" * %s\n" % satir)
    h.append(" */\n#pragma once\n\n#include <stdint.h>\n\n#define MODEL_HAZIR 1\n")
    h.append("#define N_GIRIS 3\n#define N_GIZLI1 %d\n#define N_GIZLI2 %d\n\n" % GIZLI)
    h.append("/* Hafta 8: en dik basamak K = %.4f C/birim, t63 = %.2f s, tau_c = %.2f s */\n" % (K, tau, TAU_C))
    h.append("#define PID_KP %.6ff\n#define PID_KI %.6ff\n#define PID_KD 0.0f\n\n" % (Kp, Ki))
    h.append("/* Hafta 6: r = S (q - Z) */\n")
    h.append("#define GIRIS_S %s\n#define GIRIS_Z %d\n" % (fsay(q["GIRIS_S"], 9), q["GIRIS_Z"]))
    h.append("#define GIZLI1_Z %d\n#define GIZLI2_Z %d\n" % (q["C1"][1], q["C2"][1]))
    h.append("#define CIKIS_S %s\n#define CIKIS_Z %d\n" % (fsay(q["C3"][0], 9), q["C3"][1]))
    for k in "123":
        h.append("#define K%s_CARPAN %d\n#define K%s_KAYDIR %d\n" % (k, q["K" + k][0], k, q["K" + k][1]))
    h.append("#define N_SINAMA %d\n\n#ifdef MODEL_VERILERI\n\n" % len(Xs))
    h.append(c_dizi("GIRIS_ORT", "float", mu))
    h.append(c_dizi("GIRIS_SAP", "float", sd))
    h.append("\n/* Hafta 1: dogrusal regresyon u = LR_B + sum LR_W[i] * z[i] */\n")
    h.append(c_dizi("LR_W", "float", lr_w))
    h.append("#define LR_B %s\n\n/* MLP float agirliklari */\n" % fsay(lr_b))
    for i, k in enumerate("123"):
        h.append(c_dizi("W%sF" % k, "float", W[i], hizali=True))
        h.append(c_dizi("B%sF" % k, "float", b[i], hizali=True))
    h.append("/* ESP-DSP hizli yolu icin 1. katman satirlari 4'e doldurulmus (3 agirlik + 0) */\n")
    h.append(c_dizi("W1F4", "float", np.c_[W[0], np.zeros(len(W[0]))], hizali=True))
    h.append("\n/* MLP int8 (+32 bayt dolgu: ESP-NN vektor yuklemeleri sonu gecerek okur) */\n")
    for k in "123":
        h.append(c_dizi("W%sQ" % k, "int8_t", q["W%sQ" % k], hizali=True, ek=32, bicim="%d"))
        h.append(c_dizi("B%sQ" % k, "int32_t", q["B%sQ" % k], hizali=True, bicim="%d"))
    h.append("\n/* Sinama kumesi: x = (ic, gunes, dis), beklenen u ve int8 cikis kodu */\n")
    h.append("static const float SINAMA_X[N_SINAMA][3] = {\n")
    h.append(",\n".join("    {%s, %s, %s}" % tuple(fsay(v, 6) for v in x) for x in Xs) + "\n};\n")
    h.append(c_dizi("SINAMA_U", "float", Us))
    h.append(c_dizi("SINAMA_KOD", "int8_t", kodlar, bicim="%d"))
    h.append("\n#endif /* MODEL_VERILERI */\n")
    Path(yol).write_text("".join(h), encoding="utf-8")


# ------------------------------------------------------------------ ana
def egit(veri_yolu, model_yolu, sonuc_yolu=None, sessiz=False):
    def yaz(*a):
        if not sessiz:
            print(*a)

    D = veri_oku(veri_yolu)
    egitim, sinama = ayir(D)
    k_eg = np.unique(D[egitim, 0]).astype(int)
    k_sn = np.unique(D[sinama, 0]).astype(int)
    assert not set(k_eg) & set(k_sn), "egitim ve sinama kayitlari ortusmemeli"
    yaz("Veri: %d satir | egitim %d satir (kayit %d-%d) | sinama %d satir (kayit %d-%d)" % (
        len(D), egitim.sum(), k_eg.min(), k_eg.max(), sinama.sum(), k_sn.min(), k_sn.max()))

    X = D[:, [4, 1, 2]]          # ic, gunes, dis
    y = D[:, 3]                  # pencere
    mu, sd = X[egitim].mean(0), X[egitim].std(0)
    Z = (X - mu) / sd

    lr_w, lr_b = lr_egit(Z[egitim], y[egitim])
    W, b = mlp_egit(Z[egitim], y[egitim])
    q = nicemle(W, b, Z[egitim], Z[egitim])

    def hata(t, g):
        e = t - g
        return float(np.sqrt((e ** 2).mean())), float(np.abs(e).max())

    sonuc = {}
    for ad, kume in (("egitim", egitim), ("sinama", sinama)):
        Zk, yk = Z[kume], y[kume]
        p_lr = Zk @ lr_w + lr_b
        p_f = mlp_ileri(W, b, Zk)
        p_q = np.array([mlp_s8(q, z)[0] for z in Zk])
        sonuc[ad] = {"lr": hata(p_lr, yk), "mlp_f32": hata(p_f, yk), "mlp_s8": hata(p_q, yk)}

    kaz = kazanclar(D, egitim)
    K, tau, Kp, Ki, satir = kaz
    yaz("\nTers model hatasi (pencere acikligi biriminde, 0-1):")
    yaz("%-26s %10s %10s %10s %10s" % ("model", "egit RMS", "egit max", "sinama RMS", "sinama max"))
    for ad, anahtar in (("Dogrusal regresyon", "lr"), ("MLP float", "mlp_f32"), ("MLP int8", "mlp_s8")):
        e, s = sonuc["egitim"][anahtar], sonuc["sinama"][anahtar]
        yaz("%-26s %10.4f %10.4f %10.4f %10.4f" % (ad, e[0], e[1], s[0], s[1]))
    yaz("\nEn dik basamak: kayit %d, pencere %.2f -> K = %.3f C/birim, t63 = %.2f s" % (
        satir[0], satir[3], K, tau))
    yaz("Kazanclar (tau_c = %.2f s): Kp = %.5f, Ki = %.5f" % (TAU_C, Kp, Ki))

    Xs, Us = X[sinama], y[sinama]
    kodlar = [mlp_s8(q, z)[1] for z in Z[sinama]]
    ozet = [
        "Veri: %d satir, egitim kayit 1-%d, sinama kayit %d-%d" % (len(D), N_EGITIM_KAYIT, k_sn.min(), k_sn.max()),
        "Sinama RMS: LR %.4f | MLP float %.4f | MLP int8 %.4f" % (
            sonuc["sinama"]["lr"][0], sonuc["sinama"]["mlp_f32"][0], sonuc["sinama"]["mlp_s8"][0]),
        "Kp = %.5f, Ki = %.5f (K = %.3f, t63 = %.2f s, tau_c = %.2f s)" % (Kp, Ki, K, tau, TAU_C),
    ]
    model_h_yaz(model_yolu, mu, sd, lr_w, lr_b, W, b, q, kaz, Xs, Us, kodlar, ozet)
    yaz("\nmodel.h yazildi: %s" % model_yolu)

    sonuc["kazanc"] = {"K": K, "t63": tau, "tau_c": TAU_C, "Kp": Kp, "Ki": Ki}
    sonuc["nicemleme"] = {
        "giris": [q["GIRIS_S"], q["GIRIS_Z"]],
        "katman": {k: {"S_w": q["S_W" + k], "carpan": q["K" + k][0], "kaydir": q["K" + k][1],
                       "S_c": q["C" + k][0], "Z_c": q["C" + k][1]} for k in "123"},
    }
    if sonuc_yolu:
        Path(sonuc_yolu).write_text(json.dumps(sonuc, indent=2, ensure_ascii=False), encoding="utf-8")
    return dict(D=D, egitim=egitim, sinama=sinama, mu=mu, sd=sd, lr=(lr_w, lr_b), W=W, b=b, q=q,
                kaz=kaz, sonuc=sonuc)


if __name__ == "__main__":
    veri = sys.argv[1] if len(sys.argv) > 1 else "veri.csv"
    model = sys.argv[2] if len(sys.argv) > 2 else "../firmware/model.h"
    egit(veri, model, sonuc_yolu=str(Path(veri).with_name("egitim_sonuclari.json")))
