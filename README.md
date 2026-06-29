# FFT + OLED Spektrum (Mac → Heltec ESP)

🇹🇷 Türkçe · [🇬🇧 English](README.en.md)

Mac'te çalan **sistem sesini** gerçek zamanlı spektrum (FFT) olarak Heltec ESP'nin
dahili OLED ekranında **~60 fps** gösterir.

<!-- Demo: kendi kaydını docs/demo.gif olarak ekleyip aşağıdaki satırı yorumdan çıkar -->
<!-- ![Demo](docs/demo.gif) -->
*Demo videosu yakında — Reels kaydı `docs/demo.gif` olarak eklenecek.*

> **İki mod var:** (1) müzik spektrumu / VU metre, (2) **Claude durum ekranı** —
> Claude Code'un anlık durumunu (thinking / needs-you / 5 saatlik limit sayacı)
> aynı OLED'de gösterir. Bkz. [Claude durum modu](#claude-durum-modu-bonus).
> İkisi aynı USB portunu paylaşır, aynı anda yalnızca biri çalışır.

## Mimari

FFT yükünü Mac taşır, ESP sadece çizer (bu kartta WiFi donanımsal arızalı, o yüzden USB):

```
Mac sistem sesi → BlackHole (sanal cihaz) → Python (sounddevice + numpy FFT)
   → 32 bant, normalize + smooth → USB Serial 115200
   → ESP32 (U8g2) → OLED'de 32 bar @ ~57 fps
```

**Protokol:** her frame `0xAA 0x55` + 32 byte (her biri `0..63` = bar yüksekliği px).
Veri 0–63 ile sınırlı olduğu için sync byte'larıyla (0xAA/0x55) çakışmaz.

## Donanım

- Heltec WiFi Kit 32 (V2 / classic ESP32), dahili SSD1306 128×64 OLED
- OLED: SDA=GPIO4, SCL=GPIO15, RST=GPIO16, I2C @1MHz (~57 fps)
- Seri: `/dev/cu.usbserial-0001` @ 115200

## 1) ESP firmware yükle

```bash
arduino-cli lib install "U8g2"
cd "FFT + OLED spektrum"
arduino-cli compile --fqbn esp32:esp32:heltec_wifi_kit_32 esp_spectrum
arduino-cli upload  -p /dev/cu.usbserial-0001 --fqbn esp32:esp32:heltec_wifi_kit_32 esp_spectrum
```

> FQBN **mutlaka** `esp32:esp32:heltec_wifi_kit_32` olmalı; yanlış kart 26MHz/40MHz
> kristal karışıklığı yüzünden baud'u kaydırır. macOS'ta derleme için Rosetta gerekir.

## 2) Mac tarafı kurulum (BlackHole)

```bash
brew install blackhole-2ch          # veya https://existential.audio/blackhole/
pip3 install sounddevice numpy pyserial
```

Sesi hem **duymak** hem **yakalamak** için:
1. **Audio MIDI Setup** uygulamasını aç.
2. Sol altta **+ → Create Multi-Output Device**.
3. İçinde **hoparlörünü** (Built-in Output) ve **BlackHole 2ch**'i işaretle.
4. macOS **Ses çıkışını** bu Multi-Output Device yap.

Artık ses normal çalar, kopyası BlackHole'a gider. Python BlackHole'dan okur.

## 3) Çalıştır

```bash
cd "FFT + OLED spektrum/mac"
python3 spectrum_sender.py
```

Cihaz/portu otomatik bulur. Elle seçmek için:

```bash
python3 spectrum_sender.py --list                     # cihazları listele
python3 spectrum_sender.py --device "BlackHole" --port /dev/cu.usbserial-0001
```

Bir şarkı çal → OLED'de barlar oynamalı. `Ctrl+C` ile durunca ekran sıfırlanır.

## Ayar yerleri

| İstek | Dosya / değişken |
|---|---|
| Bar sayısı | `NUM_BARS` (her iki dosyada eşit olmalı) |
| Frekans aralığı | `spectrum_sender.py` → `F_MIN`, `F_MAX` |
| Tepkime hızı | `ATTACK`, `DECAY` |
| Otomatik kazanç | `AGC_DECAY` |
| Tepe çizgisi düşüş hızı | `esp_spectrum.ino` → `decayPeaks()` 30ms |
| FPS | `BLOCK` (48000/BLOCK = fps); OLED tavanı ~57 |

## Claude durum modu (bonus)

Aynı OLED'i, müzik yerine **Claude Code'un anlık durumunu** gösteren bir panele
çevirir. Mac yalnızca "hangi durumdayız" der; animasyon/blink ESP'de üretilir.

```
Claude Code hook'ları → ~/.claude/claude_oled_state + claude_5h_window
   → claude_status.py (dosyaları izler) → USB Serial 115200
   → esp_status.ino → OLED
```

**Durumlar**

| Durum | Ekran | Tetikleyen hook |
|---|---|---|
| `thinking` | dönen spinner | `UserPromptSubmit` |
| `question` / needs-you | ekran ters döner, "?" yanıp söner | `Stop` (iş bitti, senin sıran) |
| `idle` | duraklatma ikonu | açılış / oturum yok |

Alt satırda **`5h: Xh YYm`** → 5 saatlik kayan limitte kalan süre. Pencere ilk
mesajla başlar (`claude_5h.sh`), 5 saat sonra sıfırlanır. *Tüketim yüzdesi (%)
gösterilmez:* o değer sunucu tarafında hesaplanır, dokümante yerel kaynağı yoktur.

**Protokol:** `0xAA 0x56 + [state, kalanSaat, kalanDakika]` (state 0=idle 1=thinking
2=question; kalanSaat 255 → aktif pencere yok). Spektrumun `0xAA 0x55`'i ile çakışmaz.

### 1) Firmware yükle

```bash
arduino-cli compile --fqbn esp32:esp32:heltec_wifi_kit_32 esp_status
arduino-cli upload  -p /dev/cu.usbserial-0001 --fqbn esp32:esp32:heltec_wifi_kit_32 esp_status
```

### 2) Hook'ları kur

`mac/claude_5h.sh`'i `~/.claude/` altına kopyala, `~/.claude/settings.json` içine ekle:

```json
{
  "hooks": {
    "UserPromptSubmit": [
      { "hooks": [
        { "type": "command", "command": "echo thinking > ~/.claude/claude_oled_state" },
        { "type": "command", "command": "sh ~/.claude/claude_5h.sh" }
      ] }
    ],
    "Notification": [
      { "hooks": [ { "type": "command", "command": "echo question > ~/.claude/claude_oled_state" } ] }
    ],
    "Stop": [
      { "hooks": [ { "type": "command", "command": "echo question > ~/.claude/claude_oled_state" } ] }
    ]
  }
}
```

### 3) Daemon'ı çalıştır

```bash
pip3 install pyserial
python3 mac/claude_status.py --port /dev/cu.usbserial-0001
```

**Mac açılışında otomatik** için `mac/com.claude-oled.plist` şablonundaki yolları
düzenle, `~/Library/LaunchAgents/` altına kopyala ve yükle:

```bash
launchctl load   ~/Library/LaunchAgents/com.claude-oled.plist   # başlat
launchctl unload ~/Library/LaunchAgents/com.claude-oled.plist   # durdur (spektrum için)
tail -f ~/.claude/claude-oled.log                                # canlı log
```

> launchd `KeepAlive` ile çökme/USB kopmasında kendini toparlar. Spektrum modunu
> çalıştırmadan önce daemon'ı mutlaka `unload` et (aynı portu paylaşırlar).

## Sorun giderme

- **OLED boş / "USB bekleniyor":** Python çalışıyor mu, port doğru mu? `--list` ile kontrol et.
- **Barlar oynamıyor ama port doğru:** BlackHole'a ses gitmiyor → Multi-Output Device çıkışta seçili mi?
- **Barlar hep tavanda/çok zayıf:** `AGC_DECAY` ve `F_MAX` ile oyna; `bands *= np.linspace(...)` eğimini değiştir.
- **Takılma/gecikme:** `BLOCK` değerini artır (örn 1024 → ~47 fps, daha stabil).
