# Akıllı Sera Havalandırması (ESP32-S3)

*Neural-network feedforward + PID control of a simulated greenhouse on an ESP32-S3, with on-device inference accelerated by the ESP32-S3's MAC16 and PIE vector units (Wokwi).*

Güneş alan bir seranın iç sıcaklığını, pencereyi (servo) açıp kapatarak hedefte tutan kapalı çevrim bir akıllı kontrol sistemi. Kartta çalışan küçük bir sinir ağı (MLP 3-16-16-1), **güneşe ve dış havaya bakarak pencerenin ne kadar açılması gerektiğini önceden kestirir** (ters model, ileri besleme). PID ise kalan hatayı kapatır. Sinir ağının çarp-topla işlemleri ESP-DSP ile ESP32-S3'ün vektör birimine (PIE) yaptırılır.

Bolu Abant İzzet Baysal Üniversitesi, Bilgisayar Mühendisliği yüksek lisans dersi *Akıllı Kontrol Sistemleri ve Uygulamaları* dönem projesi. Proje Wokwi'nin ESP32-S3 benzetiminde, yalnız dersin ortak malzeme listesiyle yapılmıştır.

![Bozucu etkiler](sonuclar/deney_bozucu.png)

Güneş birden arttığında (90. saniye) yalnız PID'de sıcaklık **0,91 °C** sapıyor, PID + MLP'de **0,05 °C**. Dış hava 6 °C soğuduğunda (120. saniye) bu fark **1,93 °C'ye karşı 0,15 °C**.

## Nasıl çalışır?

```mermaid
flowchart LR
    POT[Potansiyometre<br/>hedef r] --> MLP
    LDR[LDR<br/>güneş G] --> MLP
    NTC[NTC<br/>dış hava Td] --> MLP
    MLP["MLP 3-16-16-1<br/>(ESP-DSP, PIE)"] -- "uff" --> TOPLA((+))
    POT --> HATA((−))
    SERA -- "ölçülen y" --> HATA
    HATA -- "e = y − r" --> PID[PID]
    PID --> TOPLA
    TOPLA -- "pencere u" --> SERVO[SG90 servo] --> SERA[Benzetilmiş sera]
```

1. **Ölç:** Potansiyometre hedef sıcaklığı (18–32 °C), LDR güneşi (ışınım oranı G), NTC dış havayı verir.
2. **Kestir:** Ters model, "sera r derecede dursun; bu güneşte ve bu dış havada pencere ne kadar açık olmalı?" sorusunu yanıtlar (`uff`).
3. **Düzelt:** PID, ölçülen sıcaklığın hedeften sapmasını kapatır: `u = uff + Kp·e + Ki·Ts·Σe`.
4. **Uygula:** Servo pencereyi açar. Kart bunu her 100 ms'de bir yapar (FreeRTOS `xTaskDelayUntil`).

Wokwi'de pencerenin açılması sıcaklık algılayıcısını fiziksel olarak etkilemediği için sera kartta benzetilir. Hafta 8'deki benzetim tesisiyle aynı biçimdedir:

```
T[k+1] = T[k] + α·(h(u, G, Td) − T[k]),   α = 1 − e^(−Ts/τ)
h(u, G, Td) = Td + 30·G / (1 + 6·(0,1 + u^1,5))      (kalıcı sıcaklık, doğrusal değil)
```

Ölçüm 0,5 s gecikmeli ve küçük bir gürültüyle okunur. Sera zaman sabiti τ = 2 s'dir (demo için hızlandırılmış zaman).

## Ders gereksinimleri ve karşılıkları

| Gereksinim | Bu projede |
|---|---|
| ESP32-S3 ile akıllı kontrol sistemi | Kapalı çevrim sera sıcaklık denetimi, Ts = 100 ms |
| Kartta mini yapay sinir ağı | MLP 3-16-16-1 (ReLU): float, ESP-DSP ve int8 sürümleri |
| MAC (çarp-topla) birimi | ESP-DSP: `dsps_dotprod_f32` → `_aes3` (PIE), `dsps_dotprod_s16` → `_ae32` (MAC16) |
| Veri toplama protokolü, kayıt düzeyinde ayrım | 40 kayıt × 21 pencere basamağı. Kayıt 1–32 eğitim, 33–40 sınama |
| Hafta 1–4 saf C ↔ Hafta 5–8 hızlandırılmış, aynı veride | Doğrusal regresyon (saf C) ↔ MLP (ESP-DSP/PIE), aynı sınama kaydında |
| Kartta ölçülmüş flash, RAM, en uzun çıkarım süresi | Açılış raporu: flash 312 KB, en uzun çıkarım 10,9 µs |
| Kalıcı durum hatası ve yerleşme süresi, yalnız PID ile karşılaştırmalı | Yalnız PID / PID + LR / PID + MLP, 5 bölümlük senaryo |
| Yalnız ortak malzeme listesi | Potansiyometre, LDR, NTC, SG90, 3 LED, 2 buton (Hafta 4 devresi) |

## Sonuçlar (Wokwi ESP32-S3, `cpuFrequency: max`)

### Ters modeller: sınama kayıtlarında (168 satır)

| Model | RMS hata | En büyük hata | Çevrim (ort.) |
|---|---:|---:|---:|
| Doğrusal regresyon (Hafta 1, saf C) | 0,0935 | 0,262 | 153 |
| MLP float (saf C) | 0,0092 | 0,027 | 2369 |
| **MLP float (ESP-DSP, PIE)**, denetimde kullanılan | **0,0092** | **0,027** | **2010** |
| MLP int8 (saf C, Hafta 6) | 0,0117 | 0,036 | 5642 |

Hata, pencere açıklığı biriminde (0–1). MLP, doğrusal regresyondan yaklaşık 10 kat daha doğru, çünkü pencerenin sıcaklığa etkisi doğrusal değil:

![Ters model](sonuclar/ters_model.png)

### Çarp-topla: saf C ↔ ESP-DSP

![İç çarpım hızlanması](sonuclar/ic_carpim_hizlanma.png)

Kısa vektörlerde fonksiyon çağrısının sabit maliyeti kazancı yer: n = 4'te hızlanma 1,2 kat. Vektör uzadıkça kazanç büyür: n = 256'da MAC16 ile 8,7 kat, PIE ile 4,9 kat. MLP'deki iç çarpımlar kısa olduğu için (4 ve 16 eleman) ağın tamamında hızlanma 1,18 kat. Bu, Hafta 5'teki "uzunluğun hıza etkisi" sonucuyla uyumlu.

### Kapalı çevrim deneyi

![Deney](sonuclar/deney_sicaklik.png)

| Bölüm | Yalnız PID | PID + LR | PID + MLP |
|---|---|---|---|
| 1: kapalı sera → 22 °C | 7,0 s | 8,4 s | 7,5 s |
| 2: → 27 °C | 9,3 s | 7,5 s | 5,0 s |
| 3: → 24 °C | 5,9 s | 10,3 s | 10,3 s |
| 4: güneş 0,70 → 0,95 (en büyük sapma / toparlanma) | 0,91 °C / 4,6 s | 0,18 °C / 0 s | **0,05 °C / 0 s** |
| 5: dış hava 16 → 10 °C (en büyük sapma / toparlanma) | 1,93 °C / 8,6 s | 1,37 °C / 6,6 s | **0,15 °C / 0 s** |

Hedef basamaklarında yerleşme süresi verilmiştir (%2 bant). Kalıcı durum hatası her bölümde 0,002 °C'nin altındadır (integral terimi sayesinde). Hedef değiştiğinde üç denetleyici benzer sürede yerleşir: hız, seranın kendi zaman sabitiyle sınırlıdır ve ileri besleme ile PID aynı hatayı birlikte düzelttiği için bazen hafif aşım olur. **Sinir ağının asıl farkı ölçülen bozucu etkilerde görülür:** güneş ya da dış hava değişince MLP pencereyi sıcaklık daha değişmeden doğru konuma getirir.

### Bellek ve süre (kartta ölçüldü)

| | |
|---|---|
| Program (flash) | 312 208 bayt |
| Dahili RAM boş / en düşük boş | 350 376 / 344 992 bayt |
| Görev yığını en az boş | 5 020 bayt |
| Model dizileri | LR 40 B, MLP float 1 412 B, MLP int8 452 B |
| En uzun çıkarım | LR 0,64 µs, MLP (ESP-DSP) 10,9 µs |
| Bir denetim adımı (ADC → PWM), en uzun | 520 µs (100 ms'lik bütçenin %0,5'i) |

Ayrıntılar: [`sonuclar/wokwi_acilis_raporu.txt`](sonuclar/wokwi_acilis_raporu.txt), [`sonuclar/deney.txt`](sonuclar/deney.txt).

### Bulgu: Wokwi'de ESP-NN

Dersin Hafta 6 yöntemi olan ESP-NN (`esp_nn_fully_connected_s8`), Wokwi'de 3 girişli katmanda doğru, **16 girişli katmanlarda ise ANSI sürümünden farklı** sonuç verdi. Fark giriş ofseti 0 iken de sürdü. Aynı int8 kodu bilgisayarda ESP-NN'in ANSI kaynağıyla bit bit aynıdır (168/168, [`testler`](testler)). ESP-DSP'nin PIE ve MAC16 yolları ise Wokwi'de her uzunlukta doğru sonuç verdi. Fark büyük olasılıkla Wokwi'nin PIE benzetiminden kaynaklanıyor. Bu yüzden denetimde ESP-DSP yolu kullanılır. ESP-NN yolu açılış raporunda durur ve her açılışta uyuşmazlığı yeniden sayar.

## Wokwi'de çalıştırma

1. <https://wokwi.com/projects/new/esp32-s3> adresinde yeni bir ESP32-S3 projesi açın.
2. Dosya sekmelerinin yanındaki ▾ menüsünden **Upload file(s)...** seçin ve [`firmware/`](firmware) içindeki bütün `.c` ve `.h` dosyalarını yükleyin.
3. `sketch.ino` ve `diagram.json` içeriğini [`firmware/`](firmware) içindekilerle değiştirin. `diagram.json` içindeki `"cpuFrequency": "max"`, çevrim sayılarının gerçekçi çıkmasını sağlar.
4. Simülasyonu başlatın. Kart açılışta ölçüm raporlarını yazar, sonra canlı denetime geçer.

| Buton | Kısa basış | Uzun basış (≥ 1,5 s) |
|---|---|---|
| Buton 1 (mavi) | Deney: üç denetleyici aynı senaryoda, ölçütler | Veri toplama (tanılama) |
| Buton 2 (sarı) | Denetleyici değiştir: PID → PID+LR → PID+MLP | Raporları yeniden yaz |

Canlı demo: LDR'ye tıklayıp güneşi değiştirin. Yalnız PID'de sıcaklık fırlar, PID+MLP'de neredeyse hiç kıpırdamaz. Potansiyometre hedef sıcaklığı, NTC dış havayı değiştirir. LED'ler: yeşil hedefte (< 0,3 °C), sarı yerleşiyor, kırmızı hata > 1 °C.

## Baştan üretmek (dersin A → B → C düzeni)

```bash
# A (kart): model.h yer tutucuyken Buton 1'e uzun basın, seri çıktıyı egitim/veri.csv'ye kaydedin
# B (PC): modelleri eğit, nicemle, PID kazançlarını bul, firmware/model.h yaz
cd egitim && python egitim.py veri.csv ../firmware/model.h && cd ..
# C (kart): yeni model.h ile derleyin; açılış raporu ve Buton 1 deneyi
# PC'de kabul sınamaları (kartın C kodu, ESP-NN ANSI kaynağıyla derlenir)
python testler/kabul_sinamasi.py
# Grafikler
python sonuclar/grafik.py
```

Gerekenler: Python 3, `numpy`, `matplotlib`, `gcc`. Kabul sınaması ESP-NN kaynağını `build/esp-nn` altına kendisi indirir. Kartın verisi, aynı kodun bilgisayardaki derlemesiyle bayt bayt aynıdır (SHA-256 eşleşir). Deney çıktısı da satır satır aynıdır.

Kabul sınamaları (`testler/kabul_sinamasi.py`):

| | Ne denetlenir |
|---|---|
| K1 | Tanılama verisi: C ile Python ikizi aynı |
| K2, K3 | PID adımı ve ölçütler: C ile Python aynı |
| K4 | int8 saf C ↔ `egitim.py` ↔ ESP-NN ANSI bit bit aynı; ESP-DSP yolu ↔ float; MLP hatası LR'nin en az 3 kat altında |
| K5 | 840 satır, eğitim ve sınama kayıtları örtüşmez |
| K6 | Kalıcı hata < 0,05 °C; bozucuda PID+MLP sapması yalnız PID'nin yarısından küçük |

## Dosyalar

```
firmware/            Wokwi projesine yüklenen dosyalar (düz yapı)
  sketch.ino         Arduino giriş noktası
  diagram.json       Devre (Hafta 4 devresi, ortak pin haritası)
  uygulama.c         Canlı denetim, deney ve veri toplama modları
  sera.c             Benzetilmiş sera (tesis)
  denetim.c          PID adımı ve Hafta 8 ölçütleri
  tanilama.c         Veri toplama protokolü (A)
  mlp.c              LR ve MLP: saf C, ESP-DSP, int8 saf C, ESP-NN
  olcum.c            Doğruluk, çevrim, ESP-DSP taraması, bellek raporu
  donanim.c          ADC, servo, LED, buton (Hafta 4'ten)
  model.h            egitim.py tarafından yazılır
egitim/egitim.py     B: eğitim, int8 nicemleme, PID kazançları, model.h
egitim/veri.csv      Wokwi'de toplanan tanılama verisi
testler/             PC'de kabul sınamaları
sonuclar/            Kart çıktıları ve grafikler
```

## Sınırlılıklar

- Sera bir benzetimdir. Wokwi'de eyleyici algılayıcıyı etkilemediği için tesis kartta hesaplanır. Algılayıcılar (potansiyometre, LDR, NTC) gerçek ADC okumalarıdır.
- Çevrim sayıları Wokwi'nin benzetiminden gelir. Gerçek kartta değerler farklı olabilir.
- Zaman ölçeği demo için hızlandırılmıştır (τ = 2 s). Gerçek bir serada zaman sabiti dakikalar mertebesindedir.

## Lisans

[MIT](LICENSE)
