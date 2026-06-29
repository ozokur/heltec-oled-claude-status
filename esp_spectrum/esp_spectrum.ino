// FFT + OLED Spektrum - Heltec WiFi Kit 32 (V2 / classic ESP32)
// Mac tarafi FFT'yi yapar, bu firmware sadece bar yuksekliklerini cizer.
//
// Protokol (USB Serial, 115200):
//   Her frame:  0xAA 0x55  +  NUM_BARS adet byte (her biri 0..63 = bar yuksekligi px)
//   Sync byte'lari (0xAA/0x55) veride asla gecmez cunku veri 0..63 ile sinirli.
//
// Derleme:
//   FQBN = esp32:esp32:heltec_wifi_kit_32   (BASKA FQBN KULLANMA)
//   arduino-cli compile --fqbn esp32:esp32:heltec_wifi_kit_32 esp_spectrum
//   arduino-cli upload  -p /dev/cu.usbserial-0001 --fqbn esp32:esp32:heltec_wifi_kit_32 esp_spectrum
//
// Kutuphane: arduino-cli lib install "U8g2"

#include <U8g2lib.h>
#include <Wire.h>

// Dahili OLED: SDA=4, SCL=15, RST=16 (RST reset'lenmeden ACK vermez)
U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, /*reset=*/16, /*scl=*/15, /*sda=*/4);

static const int NUM_BARS   = 16;          // 128 / 16 = 8 px genislik
static const int BAR_W      = 128 / NUM_BARS;
static const int SCREEN_H   = 64;
static const int MAX_H      = 63;          // bar maksimum yuksekligi (px)

uint8_t barH[NUM_BARS];                     // anlik yukseklik (serial'den)
uint8_t peakH[NUM_BARS];                    // tepe noktasi (yavas duser)
uint32_t lastPeakDecay = 0;

// --- Serial frame okuma durum makinesi ---
enum RxState { WAIT_AA, WAIT_55, READ_DATA };
RxState rxState = WAIT_AA;
int dataIdx = 0;
uint8_t rxBuf[NUM_BARS];

void setup() {
  Serial.begin(115200);
  u8g2.begin();
  u8g2.setBusClock(800000);                 // 800kHz: kararli, yirtilma yok
  u8g2.setContrast(255);

  for (int i = 0; i < NUM_BARS; i++) { barH[i] = 0; peakH[i] = 0; }

  // Acilis ekrani
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tr);
  u8g2.drawStr(8, 28, "FFT Spektrum");
  u8g2.drawStr(8, 44, "USB bekleniyor...");
  u8g2.sendBuffer();
}

// Serial'den gelen tum byte'lari isle, tam bir frame gelince barH[] guncellenir.
void pumpSerial() {
  while (Serial.available() > 0) {
    uint8_t b = (uint8_t)Serial.read();
    switch (rxState) {
      case WAIT_AA:
        if (b == 0xAA) rxState = WAIT_55;
        break;
      case WAIT_55:
        rxState = (b == 0x55) ? READ_DATA : WAIT_AA;
        dataIdx = 0;
        break;
      case READ_DATA:
        rxBuf[dataIdx++] = (b > MAX_H) ? MAX_H : b;
        if (dataIdx >= NUM_BARS) {
          memcpy(barH, rxBuf, NUM_BARS);
          // tepe noktalarini guncelle
          for (int i = 0; i < NUM_BARS; i++)
            if (barH[i] > peakH[i]) peakH[i] = barH[i];
          rxState = WAIT_AA;
        }
        break;
    }
  }
}

void decayPeaks() {
  uint32_t now = millis();
  if (now - lastPeakDecay >= 30) {          // ~33 Hz tepe dusus hizi
    lastPeakDecay = now;
    for (int i = 0; i < NUM_BARS; i++)
      if (peakH[i] > 0) peakH[i]--;
  }
}

void draw() {
  u8g2.clearBuffer();
  for (int i = 0; i < NUM_BARS; i++) {
    int x = i * BAR_W;
    int h = barH[i];
    if (h > 0)
      u8g2.drawBox(x, SCREEN_H - h, BAR_W - 1, h);
    // tepe cizgisi
    int py = SCREEN_H - 1 - peakH[i];
    u8g2.drawHLine(x, py, BAR_W - 1);
  }
  u8g2.sendBuffer();
}

uint32_t lastFrame = 0;
void loop() {
  pumpSerial();                       // gelen frame'leri surekli boşalt (en taze)
  decayPeaks();
  uint32_t now = millis();
  if (now - lastFrame >= 20) {        // sabit 50 fps -> her cizim tam biter, yirtilma yok
    lastFrame = now;
    draw();
  }
}
