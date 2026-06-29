// Yatay VU Metre (20-80 Hz) - Heltec WiFi Kit 32 (V2 / classic ESP32)
// Soldan saga dolan, 20-80 Hz RMS enerjisiyle orantili tek bar.
// Mac tarafi enerjiyi hesaplar, bu firmware sadece bar genisligini cizer.
//
// Protokol (USB Serial, 115200):
//   Her frame:  0xAA 0x55  +  1 byte (genislik 0..128 px)
//
// Derleme:
//   arduino-cli compile --fqbn esp32:esp32:heltec_wifi_kit_32 esp_vu
//   arduino-cli upload  -p /dev/cu.usbserial-0001 --fqbn esp32:esp32:heltec_wifi_kit_32 esp_vu

#include <U8g2lib.h>
#include <Wire.h>

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, /*reset=*/16, /*scl=*/15, /*sda=*/4);

static const int W     = 128;    // ekran genisligi
static const int H     = 64;     // ekran yuksekligi
static const int MAX_W = 128;    // bar maksimum genisligi

uint8_t level  = 0;              // anlik genislik (serial'den)
uint8_t peakX  = 0;              // tepe tutma cizgisi (yavas geri kayar)
uint32_t lastPeakDecay = 0;

enum RxState { WAIT_AA, WAIT_55, READ_DATA };
RxState rxState = WAIT_AA;

void setup() {
  Serial.begin(115200);
  u8g2.begin();
  u8g2.setBusClock(800000);          // kararli, yirtilma yok
  u8g2.setContrast(255);

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tr);
  u8g2.drawStr(10, 28, "VU 20-80 Hz");
  u8g2.drawStr(8, 44, "USB bekleniyor...");
  u8g2.sendBuffer();
}

void pumpSerial() {
  while (Serial.available() > 0) {
    uint8_t b = (uint8_t)Serial.read();
    switch (rxState) {
      case WAIT_AA: if (b == 0xAA) rxState = WAIT_55; break;
      case WAIT_55: rxState = (b == 0x55) ? READ_DATA : WAIT_AA; break;
      case READ_DATA:
        level = (b > MAX_W) ? MAX_W : b;
        if (level > peakX) peakX = level;
        rxState = WAIT_AA;
        break;
    }
  }
}

void decayPeak() {
  uint32_t now = millis();
  if (now - lastPeakDecay >= 30) {       // tepe cizgisi geri kayma hizi
    lastPeakDecay = now;
    if (peakX > level && peakX > 0) peakX--;
  }
}

void draw() {
  u8g2.clearBuffer();
  if (level > 0)
    u8g2.drawBox(0, 0, level, H);         // soldan saga dolu bar
  if (peakX > 1)
    u8g2.drawVLine(peakX - 1, 0, H);      // tepe tutma cizgisi
  u8g2.sendBuffer();
}

uint32_t lastFrame = 0;
void loop() {
  pumpSerial();                           // gelen frame'leri surekli boşalt
  decayPeak();
  uint32_t now = millis();
  if (now - lastFrame >= 20) {            // sabit 50 fps
    lastFrame = now;
    draw();
  }
}
