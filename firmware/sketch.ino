// Akilli Sera Havalandirmasi - ESP32-S3 (Wokwi)
// Kodun tamami C dosyalarindadir; bu dosya yalniz Arduino giris noktasidir.
#include <Arduino.h>

#include "uygulama.h"

extern "C" uint32_t program_boyutu(void) { return ESP.getSketchSize(); }
extern "C" uint32_t flash_boyutu(void) { return ESP.getFlashChipSize(); }

void setup() {
  Serial.begin(115200);
  delay(200);
  sera_uygulama_calistir();  // geri donmez
}

void loop() {}
