// Claude Durum Ekrani - Heltec WiFi Kit 32 (V2 / classic ESP32)
// Mac tarafi "hangi durumdayiz" + 5 saatlik limitte kalan sureyi gonderir;
// animasyon/blink ESP'de millis() ile uretilir, serial trafigi minimumdur.
//
// Protokol (USB Serial, 115200):
//   Her frame:  0xAA 0x56  +  3 byte: [state, kalanSaat, kalanDakika]
//     state 0 = idle      (bekliyor  -> duraklatma ikonu)
//     state 1 = thinking  (dusunuyor -> donen spinner)
//     state 2 = question  (soru sordu -> ters donen ekran, yanip soner)
//     kalanSaat = 255 -> aktif 5h penceresi yok ("5h: --")
//   Ikinci sync byte 0x56 -> bar firmware'inin 0x55'i ile cakismaz.
//
// Derleme:
//   FQBN = esp32:esp32:heltec_wifi_kit_32   (BASKA FQBN KULLANMA)
//   arduino-cli compile --fqbn esp32:esp32:heltec_wifi_kit_32 esp_status
//   arduino-cli upload  -p /dev/cu.usbserial-0001 --fqbn esp32:esp32:heltec_wifi_kit_32 esp_status
//
// Kutuphane: arduino-cli lib install "U8g2"

#include <U8g2lib.h>
#include <Wire.h>

// Dahili OLED: SDA=4, SCL=15, RST=16 (RST reset'lenmeden ACK vermez)
U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, /*reset=*/16, /*scl=*/15, /*sda=*/4);

static const int W = 128, H = 64;

enum State { IDLE = 0, THINKING = 1, QUESTION = 2 };
volatile uint8_t state    = IDLE;
volatile uint8_t remHours = 255;       // 255 = aktif pencere yok
volatile uint8_t remMins  = 0;

// --- Serial frame okuma durum makinesi (3 byte payload) ---
enum RxState { WAIT_AA, WAIT_56, READ_DATA };
RxState rxState = WAIT_AA;
int dataIdx = 0;
uint8_t buf[3];
uint32_t lastRx = 0;                    // son frame zamani (heartbeat denetimi)

void setup() {
  Serial.begin(115200);
  u8g2.begin();
  u8g2.setBusClock(800000);
  u8g2.setContrast(255);

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tr);
  u8g2.drawStr(14, 28, "Claude durum");
  u8g2.drawStr(8, 44, "USB bekleniyor...");
  u8g2.sendBuffer();
}

void pumpSerial() {
  while (Serial.available() > 0) {
    uint8_t b = (uint8_t)Serial.read();
    switch (rxState) {
      case WAIT_AA: if (b == 0xAA) rxState = WAIT_56; break;
      case WAIT_56: rxState = (b == 0x56) ? READ_DATA : WAIT_AA; dataIdx = 0; break;
      case READ_DATA:
        buf[dataIdx++] = b;
        if (dataIdx >= 3) {
          if (buf[0] <= QUESTION) state = buf[0];
          remHours = buf[1];
          remMins  = buf[2];
          lastRx = millis();
          dataIdx = 0;
          rxState = WAIT_AA;
        }
        break;
    }
  }
}

// Bir yaziyi yatayda ortalayarak verilen baseline'a cizer.
void drawCentered(const char* s, int y) {
  int w = u8g2.getStrWidth(s);
  u8g2.drawStr((W - w) / 2, y, s);
}

// Alt satir: 5 saatlik limitte kalan sure.
void drawFooter() {
  char b[20];
  if (remHours == 255) snprintf(b, sizeof b, "5h: --");
  else                 snprintf(b, sizeof b, "5h: %dh %02dm", remHours, remMins);
  u8g2.setFont(u8g2_font_6x10_tr);
  drawCentered(b, 63);
}

void drawThinking() {
  uint32_t t = millis();
  int cx = 64, cy = 19, R = 11;
  u8g2.drawCircle(cx, cy, R, U8G2_DRAW_ALL);
  float a = (t % 1000) / 1000.0f * 6.2832f;
  u8g2.drawDisc(cx + (int)(R * cosf(a)), cy + (int)(R * sinf(a)), 3, U8G2_DRAW_ALL);

  u8g2.setFont(u8g2_font_helvB12_tr);
  drawCentered("thinking", 46);
  int dots = (t / 300) % 4;
  char d[4] = {0};
  for (int i = 0; i < dots; i++) d[i] = '.';
  u8g2.drawStr(64 + u8g2.getStrWidth("thinking") / 2 + 2, 46, d);

  drawFooter();
}

void drawIdle() {
  u8g2.drawBox(58, 9, 4, 15);            // duraklatma ikonu (iki dikey cubuk)
  u8g2.drawBox(66, 9, 4, 15);
  u8g2.setFont(u8g2_font_helvB12_tr);
  drawCentered("idle", 46);
  drawFooter();
}

void drawQuestion() {
  bool inv = (millis() / 400) % 2;       // ~2.5 Hz yanip soner
  if (inv) { u8g2.drawBox(0, 0, W, H); u8g2.setDrawColor(0); }
  u8g2.setFont(u8g2_font_logisoso28_tr);
  drawCentered("?", 38);
  u8g2.setFont(u8g2_font_helvB12_tr);
  drawCentered("needs you", 58);
  u8g2.setDrawColor(1);
}

void draw() {
  u8g2.clearBuffer();
  switch (state) {
    case THINKING: drawThinking(); break;
    case QUESTION: drawQuestion(); break;
    default:       drawIdle();     break;
  }
  u8g2.sendBuffer();
}

uint32_t lastFrame = 0;
void loop() {
  pumpSerial();
  if (lastRx != 0 && millis() - lastRx > 5000) { state = IDLE; lastRx = 0; }  // daemon kapali

  uint32_t now = millis();
  if (now - lastFrame >= 33) {            // ~30 fps
    lastFrame = now;
    draw();
  }
}
